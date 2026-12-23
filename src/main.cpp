#include "core/archive.hpp"

#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <stdexcept>

namespace {

using namespace marc;
using Arguments = std::span<char* const>;
using Clock = std::chrono::steady_clock;

constexpr std::string_view usage =
    "Usage\n"
    "  marc create ARCHIVE FILE...\n"
    "  marc list ARCHIVE\n"
    "  marc extract ARCHIVE DIRECTORY [NAME...]\n";

void create(const char* path, Arguments files)
{
    const auto start = Clock::now();
    std::vector<Source> sources;
    for (const char* file : files) {
        sources.push_back(describeSource(file));
    }
    createArchive(path, sources);
    const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start);
    std::clog << "Created archive in " << elapsed.count() << " ms\n";
}

void list(const char* path)
{
    const auto archive = openArchive(path);
    std::cout << "Name\tOriginal bytes\tPacked bytes\tRatio\tSaved\tMethod\n";
    std::cout << std::fixed << std::setprecision(1);
    for (const auto& entry : archive.entries) {
        std::cout << entry.name << '\t' << entry.originalSize << '\t' << entry.compressedSize
                  << '\t';
        if (entry.originalSize == 0) {
            std::cout << "n/a\t0.0%";
        } else {
            const double ratio = 100.0 * entry.compressedSize / entry.originalSize;
            std::cout << ratio << "%\t" << 100.0 - ratio << '%';
        }
        std::cout << '\t' << methodName(entry.method) << '\n';
    }
}

void extract(const char* path, const char* directory, Arguments names)
{
    const auto start = Clock::now();
    auto archive = openArchive(path);
    const auto& entries = archive.entries;
    std::vector<std::size_t> indices;
    if (names.empty()) {
        indices.resize(entries.size());
        std::iota(indices.begin(), indices.end(), 0);
    } else {
        for (const char* name : names) {
            const auto entry = std::ranges::find(entries, std::string_view(name), &Entry::name);
            if (entry == entries.end()) {
                throw std::runtime_error("No such archive entry: " + std::string(name));
            }
            indices.push_back(static_cast<std::size_t>(entry - entries.begin()));
        }
    }
    extractEntries(archive, indices, directory);
    const auto elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start);
    std::clog << "Extracted " << indices.size() << " entries in " << elapsed.count() << " ms\n";
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc <= 1 || (argc == 2 && std::string_view(argv[1]) == "--help")) {
        std::cout << usage;
        return 0;
    }

    const std::string_view command(argv[1]);
    const Arguments args(argv + 2, static_cast<std::size_t>(argc - 2));
    try {
        if (command == "create" && args.size() >= 2) {
            create(args[0], args.subspan(1));
        } else if (command == "list" && args.size() == 1) {
            list(args[0]);
        } else if (command == "extract" && args.size() >= 2) {
            extract(args[0], args[1], args.subspan(2));
        } else {
            std::cerr << usage;
            return 2;
        }
    } catch (const std::exception& error) {
        std::cerr << "marc: " << error.what() << '\n';
        return 1;
    }
}
