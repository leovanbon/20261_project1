#include "core/archive.hpp"
#include "core/binary.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <unordered_set>

namespace marc {
namespace {

namespace fs = std::filesystem;
constexpr std::array<Byte, 4> magic{'M', 'A', 'R', 'C'};
constexpr std::uint16_t version = 1;
constexpr auto maxArchiveSize = maxTotalSize + maxEntries * (maxNameSize + 19) + 10;

void validateName(std::string_view name)
{
    if (name.empty() || name.size() > maxNameSize || name == "." || name == ".."
        || std::ranges::any_of(name, [](unsigned char byte) {
            return byte < 0x20 || byte == 0x7f || byte == '/' || byte == '\\' || byte == ':';
        })) {
        throw std::runtime_error("Invalid or unsafe archive filename");
    }
}

void addSize(std::uint64_t& total, std::uint64_t size)
{
    if (size > maxFileSize || size > maxTotalSize - total) {
        throw std::runtime_error("File or archive exceeds the size limit");
    }
    total += size;
}

void validateSizes(const Entry& entry)
{
    auto minimumSize = std::uint64_t{0};
    switch (entry.method) {
    case Method::store: minimumSize = entry.originalSize; break;
    case Method::huffman: minimumSize = 7 + (entry.originalSize + 7) / 8; break;
    case Method::lz77: minimumSize = (entry.originalSize + maxMatch - 1) / maxMatch; break;
    case Method::hybrid: minimumSize = 12; break;
    default: throw std::runtime_error("Unknown archive compression method");
    }
    if (entry.compressedSize < minimumSize || entry.compressedSize > entry.originalSize) {
        throw std::runtime_error("Invalid archive entry sizes");
    }
}

template<std::unsigned_integral Integer>
void writeField(std::ostream& out, Integer value)
{
    writeLittle(value, [&](Byte byte) { out.put(static_cast<char>(byte)); });
}

void readBytes(std::istream& in, char* buffer, std::size_t size)
{
    if (size != 0 && !in.read(buffer, static_cast<std::streamsize>(size))) {
        throw std::runtime_error("Unexpected end of file");
    }
}

template<std::unsigned_integral Integer>
Integer readField(std::istream& in)
{
    return readLittle<Integer>([&] {
        const auto value = in.get();
        if (value == std::char_traits<char>::eof()) {
            throw std::runtime_error("Truncated archive metadata");
        }
        return static_cast<Byte>(value);
    });
}

void writeBytes(std::ostream& out, ByteView bytes)
{
    if (!bytes.empty()) {
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
}

std::ifstream openRegularFile(const fs::path& path)
{
    if (!fs::is_regular_file(path)) {
        throw std::runtime_error("Expected a regular file: " + path.string());
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Could not open file: " + path.string());
    }
    return in;
}

void requireUnused(const fs::path& path)
{
    // symlink_status also sees dangling links.
    if (fs::symlink_status(path).type() != fs::file_type::not_found) {
        throw std::runtime_error("Destination already exists: " + path.string());
    }
}

class StagedFile {
public:
    explicit StagedFile(const fs::path& parent)
    {
        std::random_device random;
        for (int attempt = 0; attempt < 16; ++attempt) {
            auto directory = parent / (".marc-stage-" + std::to_string(random()));
            if (fs::create_directory(directory)) {
                directory_ = std::move(directory);
                break;
            }
        }
        if (directory_.empty()) {
            throw std::runtime_error("Could not reserve a staging directory");
        }
        try {
            fs::permissions(directory_, fs::perms::owner_all);
            out_.exceptions(std::ios::failbit | std::ios::badbit);
            out_.open(directory_ / "payload", std::ios::binary);
        } catch (...) {
            cleanUp();
            throw;
        }
    }

    StagedFile(const StagedFile&) = delete;
    StagedFile& operator=(const StagedFile&) = delete;

    ~StagedFile() { cleanUp(); }

    std::ostream& stream() { return out_; }

    void publish(const fs::path& destination)
    {
        out_.close();
        // Publishing with a hard link atomically fails when any destination exists.
        fs::create_hard_link(directory_ / "payload", destination);
    }

private:
    void cleanUp() noexcept
    {
        std::error_code ignored;
        fs::remove(directory_ / "payload", ignored);
        fs::remove(directory_, ignored);
    }

    fs::path directory_;
    std::ofstream out_;
};

} // namespace

Source describeSource(const fs::path& path)
{
    const auto name = path.filename().string();
    validateName(name);
    if (!fs::is_regular_file(path)) {
        throw std::runtime_error("Expected a regular file: " + path.string());
    }
    const auto size = fs::file_size(path);
    if (size > maxFileSize) {
        throw std::runtime_error("File exceeds the 64 MiB limit: " + path.string());
    }
    return {fs::absolute(path), name, size};
}

Bytes readSample(const fs::path& path, std::size_t limit)
{
    auto in = openRegularFile(path);
    Bytes bytes(std::min(limit, maxFileSize));
    if (!bytes.empty()) {
        in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (in.bad() || (in.fail() && !in.eof())) {
            throw std::runtime_error("Could not read sample: " + path.string());
        }
        bytes.resize(static_cast<std::size_t>(in.gcount()));
    }
    return bytes;
}

void createArchive(const fs::path& path, std::span<const Source> sources, Method method,
                   Options options, const Progress& progress)
{
    if (sources.empty() || sources.size() > maxEntries) {
        throw std::runtime_error("An archive must contain between 1 and 4096 files");
    }
    (void)methodName(method);
    const auto target = fs::absolute(path);
    requireUnused(target);
    std::unordered_set<std::string> names;
    std::uint64_t total = 0;
    for (const auto& source : sources) {
        validateName(source.name);
        addSize(total, source.size);
        if (!names.insert(source.name).second) {
            throw std::runtime_error("Duplicate archive filename: " + source.name);
        }
    }

    StagedFile output(target.parent_path());
    auto& out = output.stream();
    writeBytes(out, magic);
    writeField(out, version);
    writeField(out, static_cast<std::uint32_t>(sources.size()));
    for (std::size_t index = 0; index < sources.size(); ++index) {
        if (progress) {
            progress(index, sources.size());
        }
        const auto& source = sources[index];
        auto in = openRegularFile(source.path);
        Bytes original(source.size);
        readBytes(in, reinterpret_cast<char*>(original.data()), original.size());
        if (in.peek() != std::char_traits<char>::eof() || in.bad()) {
            throw std::runtime_error("Source file changed size or could not be read: " + source.path.string());
        }

        const auto compressed = compress(method, original, options);
        writeField(out, static_cast<std::uint16_t>(source.name.size()));
        out.write(source.name.data(), static_cast<std::streamsize>(source.name.size()));
        writeField(out, source.size);
        writeField(out, static_cast<std::uint64_t>(compressed.payload.size()));
        writeField(out, static_cast<Byte>(compressed.method));
        writeBytes(out, compressed.payload);
    }
    output.publish(target);
}

Archive::Archive(const fs::path& path) : stream_(openRegularFile(path))
{
    stream_.seekg(0, std::ios::end);
    const auto end = stream_.tellg();
    if (end < 10 || static_cast<std::uint64_t>(end) > maxArchiveSize) {
        throw std::runtime_error("Invalid archive size");
    }
    const auto size = static_cast<std::uint64_t>(end);
    stream_.seekg(0);
    for (auto byte : magic) {
        if (readField<Byte>(stream_) != byte) {
            throw std::runtime_error("This file is not a MARC archive");
        }
    }
    if (readField<std::uint16_t>(stream_) != version) {
        throw std::runtime_error("Unsupported MARC format version");
    }
    const auto count = readField<std::uint32_t>(stream_);
    if (count == 0 || count > maxEntries) {
        throw std::runtime_error("Invalid archive file count");
    }
    entries_.reserve(count);
    std::unordered_set<std::string> names;
    std::uint64_t total = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto nameLength = readField<std::uint16_t>(stream_);
        if (nameLength == 0 || nameLength > maxNameSize) {
            throw std::runtime_error("Invalid archive filename length");
        }
        std::string name(nameLength, '\0');
        readBytes(stream_, name.data(), name.size());
        validateName(name);
        if (!names.insert(name).second) {
            throw std::runtime_error("Duplicate filename in archive");
        }
        Entry entry{std::move(name), readField<std::uint64_t>(stream_), readField<std::uint64_t>(stream_),
                    static_cast<Method>(readField<Byte>(stream_)), 0};
        addSize(total, entry.originalSize);
        validateSizes(entry);
        entry.payloadOffset = static_cast<std::uint64_t>(stream_.tellg());
        if (entry.payloadOffset > size || entry.compressedSize > size - entry.payloadOffset) {
            throw std::runtime_error("Archive payload extends beyond the end of the file");
        }
        stream_.seekg(static_cast<std::streamoff>(entry.payloadOffset + entry.compressedSize));
        if (!stream_) {
            throw std::runtime_error("Could not skip archive payload");
        }
        entries_.push_back(std::move(entry));
    }
    if (static_cast<std::uint64_t>(stream_.tellg()) != size) {
        throw std::runtime_error("Unexpected data after the last archive entry");
    }
}

Bytes Archive::read(std::size_t index)
{
    const auto& entry = entries_.at(index);
    stream_.clear();
    if (!stream_.seekg(static_cast<std::streamoff>(entry.payloadOffset))) {
        throw std::runtime_error("Could not seek to archive entry: " + entry.name);
    }
    Bytes payload(entry.compressedSize);
    readBytes(stream_, reinterpret_cast<char*>(payload.data()), payload.size());
    return decode(entry.method, payload, entry.originalSize);
}

void Archive::extract(std::span<const std::size_t> indices, const fs::path& directory,
                      const Progress& progress)
{
    const auto destination = fs::canonical(directory);
    if (!fs::is_directory(destination)) {
        throw std::runtime_error("Extraction destination must be a directory");
    }
    std::unordered_set<std::size_t> requested;
    for (const auto index : indices) {
        requireUnused(destination / entries_.at(index).name);
        if (!requested.insert(index).second) {
            throw std::runtime_error("An archive entry can only be extracted once per operation");
        }
    }
    for (std::size_t i = 0; i < indices.size(); ++i) {
        const auto index = indices[i];
        const auto& entry = entries_[index];
        if (progress) {
            progress(i, indices.size());
        }
        try {
            const auto bytes = read(index);
            StagedFile file(destination);
            writeBytes(file.stream(), bytes);
            file.publish(destination / entry.name);
        } catch (const std::exception& error) {
            throw std::runtime_error("Could not extract " + entry.name + ": " + error.what());
        }
    }
}

} // namespace marc
