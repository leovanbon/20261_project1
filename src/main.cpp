#include "core/archive.hpp"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>
using namespace std;

namespace {

using namespace marc;
using Clock = chrono::steady_clock;
constexpr size_t SAMPLE_LIMIT = 64;

constexpr string_view USAGE =
    "Usage\n"
    "  marc create ARCHIVE FILE...\n"
    "  marc list ARCHIVE\n"
    "  marc extract ARCHIVE DIRECTORY [NAME...]\n"
    "  marc inspect FILE\n"
    "  marc inspect --text TEXT\n";

double elapsedMs(Clock::time_point start)
{
    return chrono::duration<double, milli>(Clock::now() - start).count();
}

void create(const char* path, span<char* const> files)
{
    auto start = Clock::now();
    vector<Source> sources;
    for (const char* file : files) sources.push_back(describeSource(file));
    createArchive(path, sources);
    clog << "Created archive in " << elapsedMs(start) << " ms\n";
}

void list(const char* path)
{
    auto archive = openArchive(path);
    cout << "Name\tOriginal bytes\tPacked bytes\tRatio\tSaved\tMethod\n";
    cout << fixed << setprecision(1);
    for (const auto& e : archive.entries) {
        cout << e.name << '\t' << e.originalSize << '\t' << e.compressedSize << '\t';
        if (e.originalSize == 0) {
            cout << "n/a\t0.0%";
        } else {
            double ratio = 100.0 * e.compressedSize / e.originalSize;
            cout << ratio << "%\t" << 100.0 - ratio << '%';
        }
        cout << '\t' << methodName(e.method) << '\n';
    }
}

void extract(const char* path, const char* dir, span<char* const> names)
{
    auto start = Clock::now();
    auto archive = openArchive(path);
    const auto& entries = archive.entries;
    vector<size_t> indices;
    if (names.empty()) {
        indices.resize(entries.size());
        iota(indices.begin(), indices.end(), 0);
    } else {
        for (const char* name : names) {
            auto e = ranges::find(entries, string_view(name), &Entry::name);
            if (e == entries.end()) throw runtime_error("No such archive entry: " + string(name));
            indices.push_back((size_t)(e - entries.begin()));
        }
    }
    extractEntries(archive, indices, dir);
    clog << "Extracted " << indices.size() << " entries in " << elapsedMs(start) << " ms\n";
}

void printHex(Byte b)
{
    constexpr string_view digits = "0123456789ABCDEF";
    cout << digits[b >> 4] << digits[b & 15];
}

void inspect(ByteView sample)
{
    cout << "LZ77 tokens for " << sample.size() << " input bytes\n";
    auto lzTrace = [](const LzEvent& e) {
        if (e.kind == LzEvent::Kind::token) {
            const auto& t = e.output;
            cout << "  " << e.position << "  ";
            if (t.distance == 0) {
                cout << "literal ";
                printHex(t.literal);
            } else {
                cout << "match distance=" << t.distance << " length=" << t.length;
            }
            cout << '\n';
        } else if (e.kind == LzEvent::Kind::finish) {
            cout << "LZ77 examined " << e.stats.candidates << " candidates and made "
                 << e.stats.comparisons << " byte comparisons\n";
            cout << "Huffman input (" << e.serialized.size() << " bytes)";
            for (auto b : e.serialized) {
                cout << ' ';
                printHex(b);
            }
            cout << '\n';
        }
    };
    auto huffmanTrace = [](const HuffmanEvent& e) {
        if (e.kind != HuffmanEvent::Kind::finish) return;
        cout << "Huffman codes\n";
        for (const auto& node : e.nodes) {
            if (node.symbol < 0) break;
            printHex((Byte)node.symbol);
            cout << "  count=" << node.weight << "  code=";
            for (auto bit : e.codes[node.symbol]) cout << (int)bit;
            cout << '\n';
        }
        cout << "Huffman bitstream (" << e.bitCount << " bits)";
        for (size_t i = 0; i < e.bitCount; ++i) {
            if (i % 8 == 0) cout << ' ';
            cout << ((e.bits[i / 8] >> (7 - i % 8)) & 1);
        }
        cout << '\n';
    };
    auto payload = deflateEncode(sample, lzTrace, huffmanTrace);
    cout << "DEFLATE-style payload including metadata: " << payload.size() << " bytes\n";
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc <= 1 || (argc == 2 && string_view(argv[1]) == "--help")) {
        cout << USAGE;
        return 0;
    }

    string_view command = argv[1];
    span<char* const> args(argv + 2, (size_t)(argc - 2));
    try {
        if (command == "create" && args.size() >= 2) {
            create(args[0], args.subspan(1));
        } else if (command == "list" && args.size() == 1) {
            list(args[0]);
        } else if (command == "extract" && args.size() >= 2) {
            extract(args[0], args[1], args.subspan(2));
        } else if (command == "inspect" && args.size() == 1
                   && string_view(args[0]) != "--text") {
            inspect(readSample(args[0], SAMPLE_LIMIT));
        } else if (command == "inspect" && args.size() == 2
                   && string_view(args[0]) == "--text") {
            auto text = string_view(args[1]).substr(0, SAMPLE_LIMIT);
            inspect({(const Byte*)text.data(), text.size()});
        } else {
            cerr << USAGE;
            return 2;
        }
    } catch (const exception& error) {
        cerr << "marc: " << error.what() << '\n';
        return 1;
    }
}
