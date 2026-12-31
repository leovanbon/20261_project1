#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace marc {

using Byte = std::uint8_t;
using Bytes = std::vector<Byte>;
using ByteView = std::span<const Byte>;

// Limit for an individual in-memory codec operation.
inline constexpr std::size_t maxFileSize = 1024 * 1024 * 1024;
inline constexpr std::size_t windowSize = 32768;
inline constexpr std::size_t minMatch = 3;
inline constexpr std::size_t maxMatch = 258;

enum class Method : Byte { store = 0, deflate = 1, blocks = 2 };

struct Compressed {
    Method method;
    Bytes payload;
};

std::string_view methodName(Method method);
Bytes huffmanEncode(ByteView input);
Bytes huffmanDecode(ByteView payload, std::size_t originalSize);
Bytes lzEncode(ByteView input);
Bytes lzDecode(ByteView payload, std::size_t originalSize);

// Encodes a DEFLATE-style MARC payload with a serialized LZ77 token stream.
Bytes deflateEncode(ByteView input);
Bytes decode(Method method, ByteView payload, std::size_t originalSize);
Compressed compress(ByteView input);

} // namespace marc
