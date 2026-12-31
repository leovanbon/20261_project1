#include "core/archive.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <getopt.h>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>

using namespace std;

namespace {

using namespace marc;
using Arguments = span<char* const>;
using Clock = chrono::steady_clock;

constexpr string_view usage = R"(Usage: marc -cf ARCHIVE [-C DIR] FILE...
       marc -tf ARCHIVE
       marc -xf ARCHIVE [-C DIR] [NAME...]

  -c, --create          Create a new archive
  -t, --list            List archived names
  -x, --extract         Extract all files or only the named entries
  -f, --file ARCHIVE    Use ARCHIVE as the archive path
  -C, --directory DIR   Read inputs from DIR or extract into DIR (default: .)
  -v, --verbose         Show filenames during creation or extraction, or list details
  -T, --tokens FILE     With --create, write the LZ77 token stream of the single input file to FILE
  -h, --help            Show this help

Use -- before filenames starting with a dash. Existing files are preserved.
)";

struct Options {
    char action = 0;
    const char* archive = nullptr;
    const char* directory = nullptr;
    const char* tokens = nullptr;
    bool verbose = false;
    Arguments files;
};

Options parseOptions(int argc, char* argv[])
{
    if (argc == 1) {
        return {'h', nullptr, nullptr, nullptr, false, {}};
    }

    // Positional commands predate the option syntax. Treat their paths literally.
    const string_view command(argv[1]);
    const Arguments args(argv + 2, static_cast<size_t>(argc - 2));
    if (command == "create" && args.size() >= 2) {
        return {'c', args[0], nullptr, nullptr, false, args.subspan(1)};
    }
    if (command == "list" && args.size() == 1) {
        return {'t', args[0], nullptr, nullptr, true, {}};
    }
    if (command == "extract" && args.size() >= 2) {
        return {'x', args[0], args[1], nullptr, false, args.subspan(2)};
    }
    if (!command.starts_with('-')) {
        throw invalid_argument("invalid command or missing arguments");
    }

    static constexpr option longOptions[] = {
        {"create", no_argument, nullptr, 'c'},
        {"list", no_argument, nullptr, 't'},
        {"extract", no_argument, nullptr, 'x'},
        {"file", required_argument, nullptr, 'f'},
        {"directory", required_argument, nullptr, 'C'},
        {"verbose", no_argument, nullptr, 'v'},
        {"tokens", required_argument, nullptr, 'T'},
        {"help", no_argument, nullptr, 'h'},
        {}
    };
    Options options;
    opterr = 0;
    int flag;
    while ((flag = getopt_long(argc, argv, ":ctxf:C:vT:h", longOptions, nullptr)) != -1) {
        switch (flag) {
        case 'h':
            return {'h', nullptr, nullptr, nullptr, false, {}};
        case 'c':
        case 't':
        case 'x':
            if (options.action) {
                throw invalid_argument("choose exactly one of -c, -t or -x");
            }
            options.action = static_cast<char>(flag);
            break;
        case 'f':
            if (options.archive || !*optarg) {
                throw invalid_argument("provide one archive path with -f");
            }
            options.archive = optarg;
            break;
        case 'C':
            if (options.directory || !*optarg) {
                throw invalid_argument("provide one directory with -C");
            }
            options.directory = optarg;
            break;
        case 'v':
            options.verbose = true;
            break;
        case 'T':
            if (options.tokens || !*optarg) {
                throw invalid_argument("provide one token output path with --tokens");
            }
            options.tokens = optarg;
            break;
        case ':':
            throw invalid_argument(string("missing argument for -") + static_cast<char>(optopt));
        default:
            if (optopt) {
                throw invalid_argument(string("invalid option -") + static_cast<char>(optopt));
            }
            throw invalid_argument("unknown option " + string(argv[optind - 1]));
        }
    }
    options.files = Arguments(argv + optind, static_cast<size_t>(argc - optind));
    if (!options.action) {
        throw invalid_argument("choose one of -c, -t or -x");
    }
    if (!options.archive) {
        throw invalid_argument("specify the archive with -f ARCHIVE");
    }
    if (options.action == 'c' && options.files.empty()) {
        throw invalid_argument("specify at least one file to archive");
    }
    if (options.tokens && options.action != 'c') {
        throw invalid_argument("--tokens requires --create");
    }
    if (options.tokens && options.files.size() != 1) {
        throw invalid_argument("--tokens requires exactly one input file");
    }
    if (options.action == 't' && (options.directory || !options.files.empty())) {
        throw invalid_argument("listing accepts only the archive path and -v");
    }
    return options;
}

void writeTokens(const Source& source, const filesystem::path& output)
{
    const auto sample = readSample(source.path, blockSize);
    const auto tokens = lzEncode(sample);
    ofstream stream(output, ios::binary | ios::trunc);
    if (!stream) {
        throw runtime_error("Could not write LZ77 tokens: " + output.string());
    }
    stream.write(reinterpret_cast<const char*>(tokens.data()),
                 static_cast<streamsize>(tokens.size()));
    if (!stream) {
        throw runtime_error("Could not write LZ77 tokens: " + output.string());
    }
}

void create(const Options& options)
{
    const auto start = Clock::now();
    vector<Source> sources;
    const filesystem::path directory = options.directory ? options.directory : ".";
    for (const char* file : options.files) {
        sources.push_back(describeSource(directory / file));
    }
    filesystem::path tokenPath;
    if (options.tokens) {
        tokenPath = filesystem::absolute(options.tokens);
        if (filesystem::symlink_status(tokenPath).type() != filesystem::file_type::not_found) {
            throw runtime_error("Destination already exists: " + tokenPath.string());
        }
        if (tokenPath.lexically_normal()
            == filesystem::absolute(options.archive).lexically_normal()) {
            throw runtime_error("The LZ77 token output path must differ from the archive path");
        }
    }
    createArchive(options.archive, sources, [&](size_t index, size_t) {
        if (options.verbose) {
            clog << sources[index].name << '\n';
        }
    });
    if (options.tokens) {
        writeTokens(sources.front(), tokenPath);
    }
    const auto elapsed = chrono::duration<double, milli>(Clock::now() - start);
    clog << "Created archive in " << elapsed.count() << " ms\n";
}

void listArchive(const Options& options)
{
    const auto archive = openArchive(options.archive);
    if (!options.verbose) {
        for (const auto& entry : archive.entries) {
            cout << entry.name << '\n';
        }
        return;
    }
    cout << "Name\tOriginal bytes\tPacked bytes\tRatio\tSaved\tMethod\n";
    cout << fixed;
    for (const auto& entry : archive.entries) {
        cout << entry.name << '\t' << entry.originalSize << '\t' << entry.compressedSize
             << '\t';
        if (entry.originalSize == 0) {
            cout << "n/a\t0.0%";
        } else {
            const double ratio = 100.0 * entry.compressedSize / entry.originalSize;
            // Show small increases from block headers instead of rounding to -0.0%.
            cout << setprecision(ratio > 100.0 ? 4 : 1)
                 << ratio << "%\t" << 100.0 - ratio << '%';
        }
        cout << '\t' << methodName(entry.method) << '\n';
    }
}

void extract(const Options& options)
{
    const auto start = Clock::now();
    auto archive = openArchive(options.archive);
    const auto& entries = archive.entries;
    const auto names = options.files;
    vector<size_t> indices;
    if (names.empty()) {
        indices.resize(entries.size());
        iota(indices.begin(), indices.end(), 0);
    } else {
        for (const char* name : names) {
            const auto entry = ranges::find(entries, string_view(name), &Entry::name);
            if (entry == entries.end()) {
                throw runtime_error("No such archive entry: " + string(name));
            }
            indices.push_back(static_cast<size_t>(entry - entries.begin()));
        }
    }
    const auto directory = options.directory ? options.directory : ".";
    extractEntries(archive, indices, directory, [&](size_t index, size_t) {
        if (options.verbose) {
            clog << entries[indices[index]].name << '\n';
        }
    });
    const auto elapsed = chrono::duration<double, milli>(Clock::now() - start);
    clog << "Extracted " << indices.size() << " entries in " << elapsed.count() << " ms\n";
}

} // namespace

int main(int argc, char* argv[])
{
    Options options;
    try {
        options = parseOptions(argc, argv);
    } catch (const invalid_argument& error) {
        cerr << "marc: " << error.what() << "\nTry 'marc --help' for more information.\n";
        return 2;
    }
    try {
        switch (options.action) {
        case 'c': create(options); break;
        case 't': listArchive(options); break;
        case 'x': extract(options); break;
        case 'h': cout << usage; break;
        }
    } catch (const exception& error) {
        cerr << "marc: " << error.what() << '\n';
        return 1;
    }
}
