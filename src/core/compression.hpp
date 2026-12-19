#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace marc {

using Byte = std::uint8_t;
using Bytes = std::vector<Byte>;
using ByteView = std::span<const Byte>;

inline constexpr std::size_t maxFileSize = 64 * 1024 * 1024;
inline constexpr std::size_t windowSize = 32768;
inline constexpr std::size_t minMatch = 3;
inline constexpr std::size_t maxMatch = 258;

enum class Method : Byte { store, huffman, lz77, hybrid };
enum class Finder { bruteForce, hashChain };
enum class Level : std::size_t { fast = 8, normal = 64, best = 256 };

struct Options {
    Finder finder = Finder::hashChain;
    Level level = Level::normal;
};

struct MatchStats {
    std::uint64_t candidates = 0;
    std::uint64_t comparisons = 0;
};

struct Token {
    // A zero distance denotes a literal.
    Byte literal = 0;
    std::uint16_t distance = 0;
    std::uint16_t length = 0;
    bool operator==(const Token&) const = default;
};

struct LzEvent {
    enum class Kind { search, candidate, token, finish };
    Kind kind = Kind::search;
    std::size_t position = 0;
    std::optional<std::size_t> bucket;
    std::optional<std::size_t> candidate;
    std::size_t matched = 0;
    Token best;
    Token output;
    MatchStats stats;
    std::span<const std::size_t> chain;
};

using LzTrace = std::function<void(const LzEvent&)>;

struct HuffmanNode {
    std::uint32_t weight;
    int symbol;
    int left = -1;
    int right = -1;
};

struct HuffmanEvent {
    enum class Kind { queue, select, merge, finish };
    Kind kind;
    std::span<const HuffmanNode> nodes;
    std::span<const int> queue;
    int left = -1;
    int right = -1;
    int parent = -1;
    std::span<const Bytes> codes;
    ByteView bits;
    std::size_t bitCount = 0;
};

using HuffmanTrace = std::function<void(const HuffmanEvent&)>;

struct Compressed {
    Method method;
    Bytes payload;
};

std::string_view methodName(Method method);
Bytes huffmanEncode(ByteView input, const HuffmanTrace& trace = {});
Bytes huffmanDecode(ByteView payload, std::size_t originalSize);
Bytes lzEncode(ByteView input, Options options = {}, MatchStats* stats = nullptr,
               const LzTrace& trace = {});
Bytes lzDecode(ByteView payload, std::size_t originalSize);

Bytes encode(Method method, ByteView input, Options options = {}, MatchStats* stats = nullptr);
Bytes decode(Method method, ByteView payload, std::size_t originalSize);
Compressed compress(Method preferred, ByteView input, Options options = {});

} // namespace marc
