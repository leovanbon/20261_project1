#include "core/binary.hpp"

#include <algorithm>

namespace marc {

using namespace std;

namespace {

constexpr size_t bucketCount = 32768;
constexpr size_t maxChainLength = 64;
constexpr size_t noPosition = static_cast<size_t>(-1);

struct Token {
    // A zero distance denotes a literal.
    Byte literal = 0;
    uint16_t distance = 0;
    uint16_t length = 0;
};

size_t hashAt(ByteView input, size_t position)
{
    return ((input[position] * 251u + input[position + 1]) * 251u + input[position + 2])
           % bucketCount;
}

} // namespace

Bytes lzEncode(ByteView input)
{
    if (input.size() > maxFileSize) {
        throw runtime_error("LZ77 input exceeds the size limit");
    }
    // head holds the latest position in each bucket. previous links positions
    // in the same bucket using a ring the size of the sliding window.
    vector<size_t> head;
    vector<size_t> previous;

    // head[hash("abc")] -> position 12
    // previous[12 % 32768] -> position 7
    // previous[7 % 32768] -> position 0
    // previous[0 % 32768] -> noPosition

    if (input.size() >= minMatch) {
        head.assign(bucketCount, noPosition);
        previous.assign(windowSize, noPosition);
    }
    Bytes payload;
    size_t flagOffset = 0; // current group's flags byte
    unsigned tokenIndex = 0; // token index inside the current group

    for (size_t position = 0; position < input.size();) { //manually advanced

        const auto available = min(maxMatch, input.size() - position); //how many remain, capped at the maximum match length

        const auto first = position - min(position, windowSize);
        size_t candidate = noPosition;
        if (available >= minMatch) {
            candidate = head[hashAt(input, position)];
        }
        Token best{};
        for (size_t visited = 0; candidate != noPosition && candidate >= first && visited < maxChainLength;
             ++visited) {
            size_t length = 0;
            // Reading through the current position allows self-overlapping matches.
            while (length < available && input[candidate + length] == input[position + length]) {
                ++length;
            }
            if (length >= minMatch && length > best.length) {
                best = {0, static_cast<uint16_t>(position - candidate),
                        static_cast<uint16_t>(length)};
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
        const auto next = position + max<size_t>(1, best.length);
        for (size_t i = position; i < next && input.size() - i >= minMatch; ++i) {
            const auto key = hashAt(input, i);
            previous[i % windowSize] = head[key];
            head[key] = i;
        }
        position = next;
    }
    return payload;
}

Bytes lzDecode(ByteView payload, size_t originalSize)
{
    if (originalSize > maxFileSize) {
        throw runtime_error("LZ77 output exceeds the size limit");
    }
    if (payload.size() < (originalSize + maxMatch - 1) / maxMatch) {
        throw runtime_error("LZ77 data is too short for the output size");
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
            const auto distance = takeLittle<uint16_t>(payload);
            const auto length = takeByte(payload) + minMatch;
            if (distance == 0 || distance > windowSize || distance > output.size()
                || length > originalSize - output.size()) {
                throw runtime_error("Invalid LZ77 match");
            }
            for (size_t i = 0; i < length; ++i) {
                const Byte byte = output[output.size() - distance];
                output.push_back(byte);
            }
        }
        if ((flags >> token) != 0) {
            throw runtime_error("Nonzero flags after the final LZ77 token");
        }
    }
    if (!payload.empty()) {
        throw runtime_error("Trailing LZ77 data");
    }
    return output;
}

} // namespace marc
