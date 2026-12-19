#pragma once

#include "core/compression.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace marc {

inline constexpr std::size_t maxEntries = 4096;
inline constexpr std::uint64_t maxTotalSize = 512 * 1024 * 1024;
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

using Progress = std::function<void(std::size_t index, std::size_t total)>;

Source describeSource(const std::filesystem::path& path);
Bytes readSample(const std::filesystem::path& path, std::size_t limit);
void createArchive(const std::filesystem::path& path,
                   std::span<const Source> sources, Method method, Options options = {},
                   const Progress& progress = {});

class Archive {
public:
    explicit Archive(const std::filesystem::path& path);

    std::span<const Entry> entries() const { return entries_; }
    Bytes read(std::size_t index);
    void extract(std::span<const std::size_t> indices, const std::filesystem::path& directory,
                 const Progress& progress = {});

private:
    std::ifstream stream_;
    std::vector<Entry> entries_;
};

} // namespace marc
