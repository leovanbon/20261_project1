#include "core/archive.hpp"
#include "core/binary.hpp"

#include <array>
#include <iostream>
#include <random>

using namespace std;
using namespace marc;
namespace fs = filesystem;

namespace {

void require(bool condition, const char* message)
{
    if (!condition) {
        throw runtime_error(message);
    }
}

template<class Action>
void rejects(Action action)
{
    try {
        action();
    } catch (const runtime_error&) {
        return;
    }
    throw runtime_error("Expected the archive operation to fail");
}

struct Workspace {
    fs::path path = fs::temp_directory_path() / ("marc-test-" + to_string(random_device{}()));

    Workspace()
    {
        require(fs::create_directory(path), "Could not create test workspace");
    }
    ~Workspace()
    {
        error_code ignored;
        fs::remove_all(path, ignored);
    }
};

void write(const fs::path& path, ByteView data)
{
    ofstream file(path, ios::binary);
    if (!data.empty()) {
        file.write(reinterpret_cast<const char*>(data.data()), static_cast<streamsize>(data.size()));
    }
    require(static_cast<bool>(file), "Could not write test file");
}

Bytes load(const fs::path& path)
{
    ifstream file(path, ios::binary);
    require(static_cast<bool>(file), "Could not open test file");
    return {istreambuf_iterator<char>(file), {}};
}

void roundTrips(const fs::path& root)
{
    const Bytes first(4096, 'A');
    const Bytes second{0, 127, 255, 0};
    write(root / "first.bin", first);
    write(root / "second.bin", second);
    write(root / "empty.bin", {});
    const array sources{describeSource(root / "first.bin"), describeSource(root / "second.bin"),
                        describeSource(root / "empty.bin")};
    const auto directory = root / "extracted";
    fs::create_directory(directory);
    const auto archivePath = root / "files.marc";
    createArchive(archivePath, sources);
    auto archive = openArchive(archivePath);
    const auto& entries = archive.entries;
    require(entries.size() == 3 && entries[0].method == Method::deflate && entries[1].method == Method::store,
            "Effective archive methods");
    auto bytes = load(archivePath);
    require(bytes[entries[0].payloadOffset - 1] == 1 && bytes[entries[1].payloadOffset - 1] == 0,
            "Expected method IDs 1 for DEFLATE-style and 0 for Store");
    bytes[entries[0].payloadOffset - 1] = 3;
    write(root / "legacy.marc", bytes);
    auto legacy = openArchive(root / "legacy.marc");
    require(readEntry(legacy, 0) == first, "Read legacy DEFLATE-style entry");
    require(readEntry(archive, 2).empty() && readEntry(archive, 1) == second && readEntry(archive, 0) == first,
            "Random access round trip");
    extractEntries(archive, array<size_t, 1>{1}, directory);
    require(load(directory / "second.bin") == second && !fs::exists(directory / "first.bin"),
            "Independent extraction");
    rejects([&] { extractEntries(archive, array<size_t, 3>{0, 1, 2}, directory); });
    require(!fs::exists(directory / "first.bin"), "Conflict should fail before extracting");
    rejects([&] { createArchive(archivePath, sources); });
    auto reopened = openArchive(archivePath);
    require(readEntry(reopened, 0) == first, "Existing archive must be preserved");
    fs::remove(directory / "second.bin");
    fs::create_symlink(directory / "missing", directory / "second.bin");
    rejects([&] { extractEntries(archive, array<size_t, 1>{1}, directory); });
    require(!fs::exists(directory / "missing"), "Extraction followed a symlink");
    fs::remove(directory / "second.bin");
    rejects([&] {
        extractEntries(archive, array<size_t, 1>{1}, directory, [&](size_t, size_t) {
            write(directory / "second.bin", Bytes{42});
        });
    });
    require(load(directory / "second.bin") == Bytes{42}, "A new destination must not be overwritten");
    fs::remove(directory / "second.bin");
    extractEntries(archive, array<size_t, 3>{0, 1, 2}, directory);
    require(load(directory / "first.bin") == first && load(directory / "second.bin") == second
            && load(directory / "empty.bin").empty(), "Extract all");

    const auto path = root / "changed.marc";
    write(sources[1].path, {});
    rejects([&] { createArchive(path, sources); });
    require(!fs::exists(path), "Failed creation should not publish an archive");
    for (const auto& entry : fs::directory_iterator(root)) {
        require(!entry.path().filename().string().starts_with(".marc-stage-"), "Stage leaked");
    }
}

Bytes makeArchive(string_view name, uint64_t original,
                  uint64_t compressed, Byte method, ByteView payload)
{
    Bytes bytes{'M', 'A', 'R', 'C'};
    appendLittle(bytes, uint16_t{2});
    appendLittle(bytes, uint32_t{1});
    appendLittle(bytes, static_cast<uint16_t>(name.size()));
    bytes.insert(bytes.end(), name.begin(), name.end());
    appendLittle(bytes, original);
    appendLittle(bytes, compressed);
    bytes.push_back(method);
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    return bytes;
}

void streaming(const fs::path& root)
{
    // A full compressed block followed by a short stored block and another entry.
    Bytes data(blockSize, 'A');
    data.push_back(42);
    write(root / "blocks.bin", data);
    write(root / "other.bin", Bytes{8});
    const array sources{describeSource(root / "blocks.bin"), describeSource(root / "other.bin")};
    const auto path = root / "blocks.marc";
    createArchive(path, sources);
    auto archive = openArchive(path);
    const auto& entry = archive.entries.front();
    require(entry.method == Method::blocks, "Expected a blocked entry");
    require(readEntry(archive, 1) == Bytes{8} && readEntry(archive, 0) == data,
            "Random access across blocks");
    const auto out = root / "streamed";
    fs::create_directory(out);
    const array<size_t, 1> selected{0};
    extractEntries(archive, selected, out);
    require(load(out / "blocks.bin") == data && !fs::exists(out / "other.bin"),
            "Selective extraction across block boundary");
    fs::remove(out / "blocks.bin");

    const auto bytes = load(path);
    require(bytes[4] == 2 && bytes[entry.payloadOffset - 1] == 2 && bytes[entry.payloadOffset + 8] == 1,
            "Expected MARC v2 with method 2 and a method 1 first block");
    const auto last = entry.payloadOffset + entry.compressedSize - blockHeaderSize - 1;
    require(bytes[last + 8] == 0, "Expected a stored final byte");
    auto oldBytes = bytes;
    oldBytes[entry.payloadOffset - 1] = 4;
    oldBytes[entry.payloadOffset + 8] = 3;
    write(root / "legacy-blocks.marc", oldBytes);
    auto legacy = openArchive(root / "legacy-blocks.marc");
    require(readEntry(legacy, 0) == data, "Read legacy block and entry method IDs");
    for (const auto field : {0, 4, 8}) {
        auto damaged = bytes;
        damaged[last + field] = 255;
        const auto bad = root / "damaged.marc";
        write(bad, damaged);
        auto broken = openArchive(bad);
        rejects([&] { extractEntries(broken, selected, out); });
        require(fs::is_empty(out), "A bad final block left partial output");
        require(readEntry(broken, 1) == Bytes{8}, "A bad block affected another entry");
    }
}

void malformed(const fs::path& root)
{
    const auto path = root / "bad.marc";
    for (const auto name : {"/absolute", "../outside", "a/b", "a\\b", "C:file", "..", ".", "a\nb"}) {
        write(path, makeArchive(name, 0, 0, 0, {}));
        rejects([&] { openArchive(path); });
    }
    for (const auto& bytes : {
            makeArchive("bad", maxFileSize + 1, 0, 0, {}),
            makeArchive("bad", 0, 1, 0, {}),
            makeArchive("bad", 1, 1, 0, {}),
            makeArchive("bad", 1, 1, 0, Bytes{1, 2}),
            makeArchive("bad", 0, 0, 9, {}),
            Bytes{'M', 'A', 'R', 'C', 3, 0, 1, 0, 0, 0},
            Bytes{'M', 'A', 'R', 'C', 1, 0, 1, 0, 0, 0},
            Bytes{'B', 'A', 'D', '!', 1, 0, 1, 0, 0, 0},
            Bytes{'M', 'A', 'R', 'C', 1, 0, 255, 255, 255, 255}}) {
        write(path, bytes);
        rejects([&] { openArchive(path); });
    }

    auto corrupt = makeArchive("broken", 12, 12, static_cast<Byte>(Method::deflate), Bytes(12));
    const auto good = makeArchive("valid", 1, 1, 0, Bytes{42});
    corrupt[6] = 2;
    corrupt.insert(corrupt.end(), good.begin() + 10, good.end());
    write(path, corrupt);
    auto archive = openArchive(path);
    require(readEntry(archive, 1) == Bytes{42}, "Unrelated corrupt payload must not be decoded");
    rejects([&] { extractEntries(archive, array<size_t, 1>{0}, root); });
    require(!fs::exists(root / "broken"), "Corrupt payload was published");
    require(readEntry(archive, 1) == Bytes{42}, "A failed extraction should leave the archive usable");
}

} // namespace

int main()
{
    try {
        Workspace workspace;
        roundTrips(workspace.path);
        streaming(workspace.path);
        malformed(workspace.path);
    } catch (const exception& error) {
        cerr << error.what() << '\n';
        return 1;
    }
}
