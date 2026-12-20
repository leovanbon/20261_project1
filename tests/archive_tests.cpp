#include "core/archive.hpp"
#include "core/binary.hpp"

#include <array>
#include <iostream>
#include <random>

using namespace marc;
namespace fs = std::filesystem;

namespace {

void require(bool condition, const char* message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void rejects(Action action)
{
    try {
        action();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("Expected the archive operation to fail");
}

struct Workspace {
    fs::path path = fs::temp_directory_path() / ("marc-test-" + std::to_string(std::random_device{}()));

    Workspace()
    {
        require(fs::create_directory(path), "Could not create test workspace");
    }
    ~Workspace()
    {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

void write(const fs::path& path, ByteView data)
{
    std::ofstream file(path, std::ios::binary);
    if (!data.empty()) {
        file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    }
    require(static_cast<bool>(file), "Could not write test file");
}

Bytes load(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    require(static_cast<bool>(file), "Could not open test file");
    return {std::istreambuf_iterator<char>(file), {}};
}

void roundTrips(const fs::path& root)
{
    const Bytes first(4096, 'A');
    const Bytes second{0, 127, 255, 0};
    write(root / "first.bin", first);
    write(root / "second.bin", second);
    write(root / "empty.bin", {});
    const std::array sources{describeSource(root / "first.bin"), describeSource(root / "second.bin"),
                             describeSource(root / "empty.bin")};
    const auto directory = root / "extracted";
    fs::create_directory(directory);
    const auto archivePath = root / "files.marc";
    createArchive(archivePath, sources);
    auto archive = openArchive(archivePath);
    const auto& entries = archive.entries;
    require(entries.size() == 3 && entries[0].method == Method::deflate && entries[1].method == Method::store,
            "Effective archive methods");
    require(readEntry(archive, 2).empty() && readEntry(archive, 1) == second && readEntry(archive, 0) == first,
            "Random access round trip");
    extractEntries(archive, std::array<std::size_t, 1>{1}, directory);
    require(load(directory / "second.bin") == second && !fs::exists(directory / "first.bin"),
            "Independent extraction");
    rejects([&] { extractEntries(archive, std::array<std::size_t, 3>{0, 1, 2}, directory); });
    require(!fs::exists(directory / "first.bin"), "Conflict should fail before extracting");
    rejects([&] { createArchive(archivePath, sources); });
    auto reopened = openArchive(archivePath);
    require(readEntry(reopened, 0) == first, "Existing archive must be preserved");
    fs::remove(directory / "second.bin");
    fs::create_symlink(directory / "missing", directory / "second.bin");
    rejects([&] { extractEntries(archive, std::array<std::size_t, 1>{1}, directory); });
    require(!fs::exists(directory / "missing"), "Extraction followed a symlink");
    fs::remove(directory / "second.bin");
    rejects([&] {
        extractEntries(archive, std::array<std::size_t, 1>{1}, directory, [&](std::size_t, std::size_t) {
            write(directory / "second.bin", Bytes{42});
        });
    });
    require(load(directory / "second.bin") == Bytes{42}, "A new destination must not be overwritten");
    fs::remove(directory / "second.bin");
    extractEntries(archive, std::array<std::size_t, 3>{0, 1, 2}, directory);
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

Bytes makeArchive(std::string_view name, std::uint64_t original,
                  std::uint64_t compressed, Byte method, ByteView payload)
{
    Bytes bytes{'M', 'A', 'R', 'C'};
    appendLittle(bytes, std::uint16_t{1});
    appendLittle(bytes, std::uint32_t{1});
    appendLittle(bytes, static_cast<std::uint16_t>(name.size()));
    bytes.insert(bytes.end(), name.begin(), name.end());
    appendLittle(bytes, original);
    appendLittle(bytes, compressed);
    bytes.push_back(method);
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    return bytes;
}

void readOlderArchives(const fs::path& root)
{
    const auto huffmanPath = root / "legacy-huffman.marc";
    const auto lzPath = root / "legacy-lz.marc";
    const Bytes expected(16, 'X');
    const Bytes huffman{1, 0, 'X', 16, 0, 0, 0, 0, 0};
    const Bytes lz{2, 'X', 1, 0, 12};
    write(huffmanPath, makeArchive("huffman.bin", expected.size(), huffman.size(), 1, huffman));
    auto huffmanArchive = openArchive(huffmanPath);
    require(readEntry(huffmanArchive, 0) == expected, "Version 1 Huffman entry");
    write(lzPath, makeArchive("lz.bin", expected.size(), lz.size(), 2, lz));
    auto lzArchive = openArchive(lzPath);
    require(readEntry(lzArchive, 0) == expected, "Version 1 LZ77 entry");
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
            Bytes{'M', 'A', 'R', 'C', 2, 0, 1, 0, 0, 0},
            Bytes{'B', 'A', 'D', '!', 1, 0, 1, 0, 0, 0},
            Bytes{'M', 'A', 'R', 'C', 1, 0, 255, 255, 255, 255}}) {
        write(path, bytes);
        rejects([&] { openArchive(path); });
    }

    auto corrupt = makeArchive("broken", 4, 4, static_cast<Byte>(Method::lz77), Bytes{1, 0, 0, 0});
    const auto good = makeArchive("valid", 1, 1, 0, Bytes{42});
    corrupt[6] = 2;
    corrupt.insert(corrupt.end(), good.begin() + 10, good.end());
    write(path, corrupt);
    auto archive = openArchive(path);
    require(readEntry(archive, 1) == Bytes{42}, "Unrelated corrupt payload must not be decoded");
    rejects([&] { extractEntries(archive, std::array<std::size_t, 1>{0}, root); });
    require(!fs::exists(root / "broken"), "Corrupt payload was published");
    require(readEntry(archive, 1) == Bytes{42}, "A failed extraction should leave the archive usable");
}

} // namespace

int main()
{
    try {
        Workspace workspace;
        roundTrips(workspace.path);
        readOlderArchives(workspace.path);
        malformed(workspace.path);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
