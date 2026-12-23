#include "core/binary.hpp"

#include <algorithm>

namespace marc {
namespace {

constexpr std::size_t bucketCount = 32768;
constexpr std::size_t maxChainLength = 64;
constexpr std::size_t noPosition = static_cast<std::size_t>(-1);

struct Token {
    // A zero distance denotes a literal.
    Byte literal = 0;
    std::uint16_t distance = 0;
    std::uint16_t length = 0;
};

std::size_t hashAt(ByteView input, std::size_t position)
{
    return ((input[position] * 251u + input[position + 1]) * 251u + input[position + 2])
           % bucketCount;
}

} // namespace

Bytes lzEncode(ByteView input)
{
    if (input.size() > maxFileSize) {
        throw std::runtime_error("LZ77 input exceeds the size limit");
    }
    // head holds the latest position in each bucket. previous links positions
    // in the same bucket using a ring the size of the sliding window.
    std::vector<std::size_t> head;
    std::vector<std::size_t> previous;

    // head[hash("abc")] -> position 12
    // previous[12 % 32768] -> position 7
    // previous[7 % 32768] -> position 0
    // previous[0 % 32768] -> noPosition

    if (input.size() >= minMatch) {
        head.assign(bucketCount, noPosition);
        previous.assign(windowSize, noPosition);
    }
    Bytes payload;
    std::size_t flagOffset = 0; // current group's flags byte
    unsigned tokenIndex = 0; // token index inside the current group

    for (std::size_t position = 0; position < input.size();) { //manually advanced

        const auto available = std::min(maxMatch, input.size() - position); //how many remain, capped at the maximum match length

        const auto first = position - std::min(position, windowSize);
        std::size_t candidate = noPosition;
        if (available >= minMatch) {
            candidate = head[hashAt(input, position)];
        }
        Token best{};
        for (std::size_t visited = 0;
             candidate != noPosition && candidate >= first && visited < maxChainLength;
             ++visited) {
            std::size_t length = 0;
            // Reading through the current position allows self-overlapping matches.
            while (length < available && input[candidate + length] == input[position + length]) {
                ++length;
            }
            if (length >= minMatch && length > best.length) {
                best = {0, static_cast<std::uint16_t>(position - candidate),
                        static_cast<std::uint16_t>(length)};
            }
            if (length == available || candidate == first) {
                break;
            }
            candidate = previous[candidate % windowSize];
        }

        if (tokenIndex == 0) {
            flagOffset = payload.size();
            payload.push_back(0);
        }
        if (best.distance != 0) {
            payload[flagOffset] |= static_cast<Byte>(1u << tokenIndex);
            appendLittle(payload, best.distance);
            payload.push_back(static_cast<Byte>(best.length - minMatch));
        } else {
            payload.push_back(input[position]);
        }
        tokenIndex = (tokenIndex + 1) % 8;
        const auto next = position + std::max<std::size_t>(1, best.length);
        for (std::size_t i = position; i < next && input.size() - i >= minMatch; ++i) {
            const auto key = hashAt(input, i);
            previous[i % windowSize] = head[key];
            head[key] = i;
        }
        position = next;
    }
    return payload;
}

Bytes lzDecode(ByteView payload, std::size_t originalSize)
{
    if (originalSize > maxFileSize) {
        throw std::runtime_error("LZ77 output exceeds the size limit");
    }
    if (payload.size() < (originalSize + maxMatch - 1) / maxMatch) {
        throw std::runtime_error("LZ77 data is too short for the output size");
    }
    Bytes output;
    output.reserve(originalSize);
    while (output.size() < originalSize) {
        const auto flags = takeByte(payload);
        unsigned token = 0;
        for (; token < 8 && output.size() < originalSize; ++token) {
            if ((flags & (1u << token)) == 0) {
                output.push_back(takeByte(payload));
                continue;
            }
            const auto distance = takeLittle<std::uint16_t>(payload);
            const auto length = takeByte(payload) + minMatch;
            if (distance == 0 || distance > windowSize || distance > output.size()
                || length > originalSize - output.size()) {
                throw std::runtime_error("Invalid LZ77 match");
            }
            for (std::size_t i = 0; i < length; ++i) {
                const Byte byte = output[output.size() - distance];
                output.push_back(byte);
            }
        }
        if ((flags >> token) != 0) {
            throw std::runtime_error("Nonzero flags after the final LZ77 token");
        }
    }
    if (!payload.empty()) {
        throw std::runtime_error("Trailing LZ77 data");
    }
    return output;
}

} // namespace marc
