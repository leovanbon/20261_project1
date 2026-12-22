#include "core/archive.hpp"
#include "core/binary.hpp"

#include <algorithm>
#include <random>
#include <unordered_set>
using namespace std;

namespace marc {
namespace {

namespace fs = filesystem;
constexpr string_view MAGIC = "MARC";
constexpr uint16_t VERSION = 1;
constexpr auto MAX_ARCHIVE_SIZE = maxTotalSize + maxEntries * (maxNameSize + 19) + 10;

void validateName(string_view name)
{
    bool ok = !name.empty() && name.size() <= maxNameSize && name != "." && name != "..";
    for (unsigned char c : name) {
        ok = ok && c >= 32 && c != 127 && c != '/' && c != '\\' && c != ':';
    }
    if (!ok) throw runtime_error("Invalid or unsafe archive filename");
}

void addSize(uint64_t& total, uint64_t size)
{
    if (size > maxFileSize || size > maxTotalSize - total) {
        throw runtime_error("File or archive exceeds the size limit");
    }
    total += size;
}

void validateSizes(const Entry& e)
{
    uint64_t minimum = 0;
    switch (e.method) {
    case Method::store: minimum = e.originalSize; break;
    case Method::huffman: minimum = 7 + (e.originalSize + 7) / 8; break;
    case Method::lz77: minimum = (e.originalSize + maxMatch - 1) / maxMatch; break;
    case Method::deflate: minimum = 12; break;
    default: throw runtime_error("Unknown archive compression method");
    }
    if (e.compressedSize < minimum || e.compressedSize > e.originalSize) {
        throw runtime_error("Invalid archive entry sizes");
    }
}

template<class T>
void put(ostream& out, T value)
{
    writeLittle(value, [&](Byte b) { out.put((char)b); });
}

template<class T>
T get(istream& in)
{
    return readLittle<T>([&] {
        auto c = in.get();
        if (c == char_traits<char>::eof()) throw runtime_error("Truncated archive metadata");
        return (Byte)c;
    });
}

void putBytes(ostream& out, ByteView bytes)
{
    if (!bytes.empty()) {
        out.write((const char*)bytes.data(), (streamsize)bytes.size());
    }
}

void getBytes(istream& in, char* buffer, size_t size)
{
    if (size && !in.read(buffer, (streamsize)size)) throw runtime_error("Unexpected end of file");
}

ifstream openRegularFile(const fs::path& path)
{
    if (!fs::is_regular_file(path)) throw runtime_error("Expected a regular file: " + path.string());
    ifstream in(path, ios::binary);
    if (!in) throw runtime_error("Could not open file: " + path.string());
    return in;
}

void requireUnused(const fs::path& path)
{
    if (fs::symlink_status(path).type() != fs::file_type::not_found) {
        throw runtime_error("Destination already exists: " + path.string());
    }
}

struct Stage {
    fs::path dir;
    ofstream out;

    explicit Stage(const fs::path& parent)
    {
        random_device rng;
        for (int i = 0; i < 16 && dir.empty(); ++i) {
            auto p = parent / (".marc-stage-" + to_string(rng()));
            if (fs::create_directory(p)) dir = p;
        }
        if (dir.empty()) throw runtime_error("Could not reserve a staging directory");
        try {
            fs::permissions(dir, fs::perms::owner_all);
            out.exceptions(ios::failbit | ios::badbit);
            out.open(dir / "payload", ios::binary);
        } catch (...) {
            cleanup();
            throw;
        }
    }

    ~Stage() { cleanup(); }
    Stage(const Stage&) = delete;
    Stage& operator=(const Stage&) = delete;

    ostream& stream() { return out; }

    void publish(const fs::path& dst)
    {
        out.close();
        fs::create_hard_link(dir / "payload", dst);
    }

    void cleanup() noexcept
    {
        error_code ignored;
        fs::remove_all(dir, ignored);
    }
};

} // namespace

Source describeSource(const fs::path& path)
{
    auto name = path.filename().string();
    validateName(name);
    if (!fs::is_regular_file(path)) throw runtime_error("Expected a regular file: " + path.string());
    auto size = fs::file_size(path);
    if (size > maxFileSize) throw runtime_error("File exceeds the 64 MiB limit: " + path.string());
    return {fs::absolute(path), name, size};
}

Bytes readSample(const fs::path& path, size_t limit)
{
    auto in = openRegularFile(path);
    Bytes bytes(min(limit, maxFileSize));
    if (!bytes.empty()) {
        in.read((char*)bytes.data(), (streamsize)bytes.size());
        if (in.bad() || (in.fail() && !in.eof())) {
            throw runtime_error("Could not read sample: " + path.string());
        }
        bytes.resize((size_t)in.gcount());
    }
    return bytes;
}

void createArchive(const fs::path& path, span<const Source> sources, const Progress& progress)
{
    if (sources.empty() || sources.size() > maxEntries) {
        throw runtime_error("An archive must contain between 1 and 4096 files");
    }
    auto target = fs::absolute(path);
    requireUnused(target);
    unordered_set<string> names;
    uint64_t total = 0;
    for (const auto& s : sources) {
        validateName(s.name);
        addSize(total, s.size);
        if (!names.insert(s.name).second) {
            throw runtime_error("Duplicate archive filename: " + s.name);
        }
    }

    Stage output(target.parent_path());
    auto& out = output.stream();
    putBytes(out, ByteView((const Byte*)MAGIC.data(), MAGIC.size()));
    put(out, VERSION);
    put(out, (uint32_t)sources.size());
    for (size_t i = 0; i < sources.size(); ++i) {
        if (progress) progress(i, sources.size());
        const auto& src = sources[i];
        auto in = openRegularFile(src.path);
        Bytes original(src.size);
        getBytes(in, (char*)original.data(), original.size());
        if (in.peek() != char_traits<char>::eof() || in.bad()) {
            throw runtime_error("Source file changed size or could not be read: "
                                + src.path.string());
        }

        auto compressed = compress(original);
        put(out, (uint16_t)src.name.size());
        out.write(src.name.data(), (streamsize)src.name.size());
        put(out, src.size);
        put(out, (uint64_t)compressed.payload.size());
        put(out, (Byte)compressed.method);
        putBytes(out, compressed.payload);
    }
    output.publish(target);
}

Archive openArchive(const fs::path& path)
{
    auto in = openRegularFile(path);
    in.seekg(0, ios::end);
    auto end = in.tellg();
    if (end < 10 || (uint64_t)end > MAX_ARCHIVE_SIZE) throw runtime_error("Invalid archive size");
    auto size = (uint64_t)end;
    in.seekg(0);
    for (char expected : MAGIC) {
        if (get<Byte>(in) != (Byte)expected) {
            throw runtime_error("This file is not a MARC archive");
        }
    }
    if (get<uint16_t>(in) != VERSION) throw runtime_error("Unsupported MARC format version");
    auto count = get<uint32_t>(in);
    if (count == 0 || count > maxEntries) throw runtime_error("Invalid archive file count");

    vector<Entry> entries;
    entries.reserve(count);
    unordered_set<string> names;
    uint64_t total = 0;
    for (uint32_t i = 0; i < count; ++i) {
        auto nameLength = get<uint16_t>(in);
        if (nameLength == 0 || nameLength > maxNameSize) {
            throw runtime_error("Invalid archive filename length");
        }
        string name(nameLength, '\0');
        getBytes(in, name.data(), name.size());
        validateName(name);
        if (!names.insert(name).second) throw runtime_error("Duplicate filename in archive");
        Entry e{move(name), get<uint64_t>(in), get<uint64_t>(in),
                (Method)get<Byte>(in), 0};
        addSize(total, e.originalSize);
        validateSizes(e);
        e.payloadOffset = (uint64_t)in.tellg();
        if (e.payloadOffset > size || e.compressedSize > size - e.payloadOffset) {
            throw runtime_error("Archive payload extends beyond the end of the file");
        }
        in.seekg((streamoff)(e.payloadOffset + e.compressedSize));
        if (!in) throw runtime_error("Could not skip archive payload");
        entries.push_back(move(e));
    }
    if ((uint64_t)in.tellg() != size) {
        throw runtime_error("Unexpected data after the last archive entry");
    }
    return {move(in), move(entries)};
}

Bytes readEntry(Archive& archive, size_t index)
{
    const auto& e = archive.entries.at(index);
    auto& in = archive.input;
    in.clear();
    if (!in.seekg((streamoff)e.payloadOffset)) {
        throw runtime_error("Could not seek to archive entry: " + e.name);
    }
    Bytes payload(e.compressedSize);
    getBytes(in, (char*)payload.data(), payload.size());
    return decode(e.method, payload, e.originalSize);
}

void extractEntries(Archive& archive, span<const size_t> indices, const fs::path& directory,
                    const Progress& progress)
{
    auto dest = fs::canonical(directory);
    if (!fs::is_directory(dest)) throw runtime_error("Extraction destination must be a directory");
    unordered_set<size_t> requested;
    for (auto index : indices) {
        requireUnused(dest / archive.entries.at(index).name);
        if (!requested.insert(index).second) {
            throw runtime_error("An archive entry can only be extracted once per operation");
        }
    }
    for (size_t i = 0; i < indices.size(); ++i) {
        auto index = indices[i];
        const auto& e = archive.entries[index];
        if (progress) progress(i, indices.size());
        try {
            auto bytes = readEntry(archive, index);
            Stage file(dest);
            putBytes(file.stream(), bytes);
            file.publish(dest / e.name);
        } catch (const exception& error) {
            throw runtime_error("Could not extract " + e.name + ": " + error.what());
        }
    }
}

} // namespace marc
