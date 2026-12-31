#pragma once

#include "core/compression.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>

namespace marc {

inline constexpr std::size_t maxEntries = 4096;
inline constexpr std::uint64_t maxTotalSize = 1ULL << 40; // 1 TiB uncompressed
inline constexpr std::size_t blockSize = 1024 * 1024;
inline constexpr std::size_t blockHeaderSize = 2 * sizeof(std::uint32_t) + sizeof(Byte);
inline constexpr std::size_t maxNameSize = 255;

struct Source {
    std::filesystem::path path;
    std::string name;
    std::uint64_t size;
};

struct Entry {
    std::string name;
    std::uint64_t originalSize;
    std::uint64_t compressedSize;
    Method method;
    std::uint64_t payloadOffset;
};

struct Archive {
    std::ifstream input;
    const std::vector<Entry> entries;
};

using Progress = std::function<void(std::size_t index, std::size_t total)>;

Source describeSource(const std::filesystem::path& path);
// Visits a single empty block for an empty file. The view expires after each call.
void forEachSourceBlock(const Source& source, const std::function<void(ByteView)>& visit);
Bytes readSample(const std::filesystem::path& path, std::size_t limit);
void createArchive(const std::filesystem::path& path,
                   std::span<const Source> sources, const Progress& progress = {});

Archive openArchive(const std::filesystem::path& path);
// Materializes the entire entry, up to maxFileSize. Use extractEntries for larger files.
Bytes readEntry(Archive& archive, std::size_t index);
void extractEntries(Archive& archive, std::span<const std::size_t> indices,
                    const std::filesystem::path& directory, const Progress& progress = {});

} // namespace marc
