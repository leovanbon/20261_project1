#pragma author leovanbon
#pragma description MARC v2 archive (Mini Archive Manager)
#pragma endian little

import std.core;

enum Method : u8 {
    Store = 0,
    Deflate = 1,
    Blocks = 2,
    LegacyDeflate = 3,
    LegacyBlocks = 4
};

struct Block {
    u32 originalSize;
    u32 compressedSize;
    Method method;
    u8 payload[compressedSize];
};

struct Entry {
    u16 nameLength;
    char name[nameLength];
    u64 originalSize;
    u64 compressedSize;
    Method method;

    if (method == Method::Blocks || method == Method::LegacyBlocks) {
        auto blockCount = (originalSize + 0xFFFFF) / 0x100000;
        Block blocks[blockCount];
    } else {
        u8 payload[compressedSize];
    }
};

struct Archive {
    char magic[4];
    u16 version;
    u32 entryCount;

    if (magic != "MARC")
        std::error("Invalid MARC magic");
    if (version != 2)
        std::error("Unsupported MARC version");

    Entry entries[entryCount];
};

Archive archive @ 0x00;
