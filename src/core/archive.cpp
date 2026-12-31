#include "core/archive.hpp"
#include "core/binary.hpp"

#include <algorithm>
#include <array>
#include <random>
#include <unordered_set>

namespace marc {

using namespace std;

namespace {

namespace fs = filesystem;
constexpr array<Byte, 4> magic{'M', 'A', 'R', 'C'};
constexpr uint16_t formatVersion = 2;

void validateName(string_view name)
{
    if (name.empty() || name.size() > maxNameSize || name == "." || name == ".."
        || ranges::any_of(name, [](unsigned char byte) {
            return byte < 0x20 || byte == 0x7f || byte == '/' || byte == '\\' || byte == ':';
        })) {
        throw runtime_error("Invalid or unsafe archive filename");
    }
}

void addSize(uint64_t& total, uint64_t size, uint64_t limit)
{
    if (size > limit - total) {
        throw runtime_error("Archive exceeds the uncompressed size limit");
    }
    total += size;
}

void validatePayload(Method method, uint64_t original, uint64_t packed)
{
    auto minimumSize = uint64_t{0};
    switch (method) {
    case Method::store: minimumSize = original; break;
    case Method::deflate: minimumSize = 12; break;
    default: throw runtime_error("Unknown archive compression method");
    }
    if (packed < minimumSize || packed > original) {
        throw runtime_error("Invalid archive entry sizes");
    }
}

void validateEntry(const Entry& entry)
{
    if (entry.originalSize <= blockSize) {
        if (entry.method != Method::store && entry.method != Method::deflate) {
            throw runtime_error("Invalid single-block method");
        }
        validatePayload(entry.method, entry.originalSize, entry.compressedSize);
        return;
    }

    // The last block may be short. Check the envelope without scanning its contents.
    const auto count = (entry.originalSize + blockSize - 1) / blockSize;
    const auto headers = count * blockHeaderSize;
    if (entry.method != Method::blocks || entry.compressedSize < headers + count
        || entry.compressedSize > headers + entry.originalSize) {
        throw runtime_error("Invalid block entry");
    }
}

template<unsigned_integral Integer>
void writeField(ostream& out, Integer value)
{
    writeLittle(value, [&](Byte byte) { out.put(static_cast<char>(byte)); });
}

void readBytes(istream& in, char* buffer, size_t size)
{
    if (size != 0 && !in.read(buffer, static_cast<streamsize>(size))) {
        throw runtime_error("Unexpected end of file");
    }
}

template<unsigned_integral Integer>
Integer readField(istream& in)
{
    return readLittle<Integer>([&] {
        const auto value = in.get();
        if (value == char_traits<char>::eof()) {
            throw runtime_error("Truncated archive metadata");
        }
        return static_cast<Byte>(value);
    });
}

Method readMethod(istream& in)
{
    // Earlier MARC v2 writers used 3 and 4 for these same payload formats.
    const auto id = readField<Byte>(in);
    if (id == 3) return Method::deflate;
    if (id == 4) return Method::blocks;
    return static_cast<Method>(id);
}

void writeBytes(ostream& out, ByteView bytes)
{
    if (!bytes.empty()) {
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<streamsize>(bytes.size()));
    }
}

ifstream openRegularFile(const fs::path& path)
{
    if (!fs::is_regular_file(path)) {
        throw runtime_error("Expected a regular file: " + path.string());
    }
    ifstream in(path, ios::binary);
    if (!in) {
        throw runtime_error("Could not open file: " + path.string());
    }
    return in;
}

void requireUnused(const fs::path& path)
{
    // symlink_status also sees dangling links.
    if (fs::symlink_status(path).type() != fs::file_type::not_found) {
        throw runtime_error("Destination already exists: " + path.string());
    }
}

class StagedFile {
public:
    explicit StagedFile(const fs::path& parent)
    {
        random_device random;
        for (int attempt = 0; attempt < 16; ++attempt) {
            auto directory = parent / (".marc-stage-" + to_string(random()));
            if (fs::create_directory(directory)) {
                directory_ = move(directory);
                break;
            }
        }
        if (directory_.empty()) {
            throw runtime_error("Could not reserve a staging directory");
        }
        try {
            fs::permissions(directory_, fs::perms::owner_all);
            out_.exceptions(ios::failbit | ios::badbit);
            out_.open(directory_ / "payload", ios::binary);
        } catch (...) {
            cleanUp();
            throw;
        }
    }

    StagedFile(const StagedFile&) = delete;
    StagedFile& operator=(const StagedFile&) = delete;

    ~StagedFile() { cleanUp(); }

    ostream& stream() { return out_; }

    void publish(const fs::path& destination)
    {
        out_.close();
        // Publishing with a hard link atomically fails when any destination exists.
        fs::create_hard_link(directory_ / "payload", destination);
    }

private:
    void cleanUp() noexcept
    {
        error_code ignored;
        fs::remove(directory_ / "payload", ignored);
        fs::remove(directory_, ignored);
    }

    fs::path directory_;
    ofstream out_;
};

} // namespace

Source describeSource(const fs::path& path)
{
    const auto name = path.filename().string();
    validateName(name);
    if (!fs::is_regular_file(path)) {
        throw runtime_error("Expected a regular file: " + path.string());
    }
    const auto size = fs::file_size(path);
    if (size > maxTotalSize) {
        throw runtime_error("File exceeds the archive size limit: " + path.string());
    }
    return {fs::absolute(path), name, size};
}

void forEachSourceBlock(const Source& source, const function<void(ByteView)>& visit)
{
    auto in = openRegularFile(source.path);
    auto remaining = source.size;
    Bytes buffer(min<uint64_t>(remaining, blockSize));
    do {
        const auto size = min<uint64_t>(remaining, blockSize);
        readBytes(in, reinterpret_cast<char*>(buffer.data()), size);
        visit(ByteView(buffer).first(size));
        remaining -= size;
    } while (remaining != 0);
    if (in.peek() != char_traits<char>::eof() || in.bad()) {
        throw runtime_error("Source file changed size or could not be read: " + source.path.string());
    }
}

Bytes readSample(const fs::path& path, size_t limit)
{
    auto in = openRegularFile(path);
    const auto size = min<uintmax_t>(fs::file_size(path), min(limit, maxFileSize));
    Bytes bytes(static_cast<size_t>(size));
    if (!bytes.empty()) {
        in.read(reinterpret_cast<char*>(bytes.data()), static_cast<streamsize>(bytes.size()));
        if (in.bad() || (in.fail() && !in.eof())) {
            throw runtime_error("Could not read sample: " + path.string());
        }
        bytes.resize(static_cast<size_t>(in.gcount()));
    }
    return bytes;
}

void createArchive(const fs::path& path, span<const Source> sources, const Progress& progress)
{
    if (sources.empty() || sources.size() > maxEntries) {
        throw runtime_error("An archive must contain between 1 and 4096 files");
    }
    const auto target = fs::absolute(path);
    requireUnused(target);
    unordered_set<string> names;
    uint64_t total = 0;
    for (const auto& source : sources) {
        validateName(source.name);
        addSize(total, source.size, maxTotalSize);
        if (!names.insert(source.name).second) {
            throw runtime_error("Duplicate archive filename: " + source.name);
        }
    }

    StagedFile output(target.parent_path());
    auto& out = output.stream();
    writeBytes(out, magic);
    writeField(out, formatVersion);
    writeField(out, static_cast<uint32_t>(sources.size()));
    for (size_t index = 0; index < sources.size(); ++index) {
        if (progress) {
            progress(index, sources.size());
        }
        const auto& source = sources[index];
        writeField(out, static_cast<uint16_t>(source.name.size()));
        out.write(source.name.data(), static_cast<streamsize>(source.name.size()));
        writeField(out, source.size);

        const bool blocked = source.size > blockSize;
        const auto sizeOffset = out.tellp();
        if (blocked) {
            writeField(out, uint64_t{0});
            writeField(out, static_cast<Byte>(Method::blocks));
        }
        uint64_t packedSize = 0;
        forEachSourceBlock(source, [&](ByteView block) {
            const auto compressed = compress(block);
            if (blocked) {
                writeField(out, static_cast<uint32_t>(block.size()));
                writeField(out, static_cast<uint32_t>(compressed.payload.size()));
                packedSize += blockHeaderSize + compressed.payload.size();
            } else {
                writeField(out, static_cast<uint64_t>(compressed.payload.size()));
            }
            writeField(out, static_cast<Byte>(compressed.method));
            writeBytes(out, compressed.payload);
        });
        if (blocked) {
            // Patch the entry length so list and selective extraction can skip it.
            const auto end = out.tellp();
            out.seekp(sizeOffset);
            writeField(out, packedSize);
            out.seekp(end);
        }
    }
    output.publish(target);
}

Archive openArchive(const fs::path& path)
{
    auto in = openRegularFile(path);
    in.seekg(0, ios::end);
    const auto end = in.tellg();
    if (end < 10) {
        throw runtime_error("Invalid archive size");
    }
    const auto size = static_cast<uint64_t>(end);
    in.seekg(0);
    for (auto byte : magic) {
        if (readField<Byte>(in) != byte) {
            throw runtime_error("This file is not a MARC archive");
        }
    }
    const auto version = readField<uint16_t>(in);
    if (version != formatVersion) {
        throw runtime_error("Unsupported MARC format version");
    }
    const auto count = readField<uint32_t>(in);
    if (count == 0 || count > maxEntries) {
        throw runtime_error("Invalid archive file count");
    }
    vector<Entry> entries;
    entries.reserve(count);
    unordered_set<string> names;
    uint64_t total = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const auto nameLength = readField<uint16_t>(in);
        if (nameLength == 0 || nameLength > maxNameSize) {
            throw runtime_error("Invalid archive filename length");
        }
        string name(nameLength, '\0');
        readBytes(in, name.data(), name.size());
        validateName(name);
        if (!names.insert(name).second) {
            throw runtime_error("Duplicate filename in archive");
        }
        Entry entry{move(name), readField<uint64_t>(in), readField<uint64_t>(in),
                    readMethod(in), 0};
        addSize(total, entry.originalSize, maxTotalSize);
        validateEntry(entry);
        entry.payloadOffset = static_cast<uint64_t>(in.tellg());
        if (entry.payloadOffset > size || entry.compressedSize > size - entry.payloadOffset) {
            throw runtime_error("Archive payload extends beyond the end of the file");
        }
        in.seekg(static_cast<streamoff>(entry.payloadOffset + entry.compressedSize));
        if (!in) {
            throw runtime_error("Could not skip archive payload");
        }
        entries.push_back(move(entry));
    }
    if (static_cast<uint64_t>(in.tellg()) != size) {
        throw runtime_error("Unexpected data after the last archive entry");
    }
    return {move(in), move(entries)};
}

namespace {

Bytes readPayload(istream& in, Method method, size_t original, size_t packed)
{
    Bytes payload(packed);
    readBytes(in, reinterpret_cast<char*>(payload.data()), payload.size());
    if (method == Method::store) {
        return payload;
    }
    return decode(method, payload, original);
}

template<class Consumer>
void readBlocks(istream& in, const Entry& entry, Consumer consume)
{
    in.clear();
    if (!in.seekg(static_cast<streamoff>(entry.payloadOffset))) {
        throw runtime_error("Could not seek to archive entry: " + entry.name);
    }
    if (entry.method != Method::blocks) {
        consume(readPayload(in, entry.method, entry.originalSize, entry.compressedSize));
        return;
    }

    auto remaining = entry.originalSize;
    auto available = entry.compressedSize;
    while (remaining != 0) {
        if (available < blockHeaderSize) {
            throw runtime_error("Truncated block header");
        }
        const auto original = readField<uint32_t>(in);
        const auto packed = readField<uint32_t>(in);
        const auto method = readMethod(in);
        available -= blockHeaderSize;
        if (original != min<uint64_t>(remaining, blockSize) || packed > available
            || (method != Method::store && method != Method::deflate)) {
            throw runtime_error("Invalid block header");
        }
        validatePayload(method, original, packed);
        consume(readPayload(in, method, original, packed));
        remaining -= original;
        available -= packed;
    }
    if (available != 0) {
        throw runtime_error("Trailing data after final block");
    }
}

} // namespace

Bytes readEntry(Archive& archive, size_t index)
{
    const auto& entry = archive.entries.at(index);
    if (entry.originalSize > maxFileSize) {
        throw runtime_error("Entry exceeds the in-memory limit, use extractEntries");
    }
    Bytes result;
    if (entry.method == Method::blocks) {
        result.reserve(entry.originalSize);
    }
    readBlocks(archive.input, entry, [&](Bytes block) {
        if (entry.method == Method::blocks) {
            result.insert(result.end(), block.begin(), block.end());
        } else {
            result = move(block);
        }
    });
    return result;
}

void extractEntries(Archive& archive, span<const size_t> indices,
                    const fs::path& directory, const Progress& progress)
{
    const auto destination = fs::canonical(directory);
    if (!fs::is_directory(destination)) {
        throw runtime_error("Extraction destination must be a directory");
    }
    unordered_set<size_t> requested;
    for (const auto index : indices) {
        requireUnused(destination / archive.entries.at(index).name);
        if (!requested.insert(index).second) {
            throw runtime_error("An archive entry can only be extracted once per operation");
        }
    }
    for (size_t i = 0; i < indices.size(); ++i) {
        const auto index = indices[i];
        const auto& entry = archive.entries[index];
        if (progress) {
            progress(i, indices.size());
        }
        try {
            StagedFile file(destination);
            readBlocks(archive.input, entry, [&](ByteView block) {
                writeBytes(file.stream(), block);
            });
            file.publish(destination / entry.name);
        } catch (const exception& error) {
            throw runtime_error("Could not extract " + entry.name + ": " + error.what());
        }
    }
}

} // namespace marc
