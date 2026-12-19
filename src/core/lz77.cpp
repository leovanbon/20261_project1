#include "core/binary.hpp"

#include <algorithm>

namespace marc {
namespace {

constexpr std::size_t bucketCount = 32768;
constexpr std::size_t noPosition = static_cast<std::size_t>(-1);

class HashChain {
public:
    HashChain() : head_(bucketCount, noPosition), prev_(windowSize, noPosition) {}

    static std::size_t bucket(ByteView input, std::size_t position)
    {
        return ((input[position] * 251u + input[position + 1]) * 251u + input[position + 2])
               % bucketCount;
    }

    std::size_t head(std::size_t bucket) const { return head_[bucket]; }
    std::size_t previous(std::size_t position) const { return prev_[position % windowSize]; }

    void insert(std::size_t position, std::size_t bucket)
    {
        // Entries outside the window are rejected before their ring slot is read.
        prev_[position % windowSize] = head_[bucket];
        head_[bucket] = position;
    }

private:
    std::vector<std::size_t> head_;
    std::vector<std::size_t> prev_;
};

} // namespace

Bytes lzEncode(ByteView input, Options options, MatchStats* stats, const LzTrace& trace)
{
    if (input.size() > maxFileSize) {
        throw std::runtime_error("LZ77 input exceeds the size limit");
    }
    if (options.finder != Finder::bruteForce && options.finder != Finder::hashChain) {
        throw std::invalid_argument("Unknown LZ77 match finder");
    }
    const auto limit = static_cast<std::size_t>(options.level);
    if (limit != 8 && limit != 64 && limit != 256) {
        throw std::invalid_argument("Unknown LZ77 compression level");
    }

    const bool useHash = options.finder == Finder::hashChain;
    std::optional<HashChain> chain;
    if (useHash && input.size() >= minMatch) {
        chain.emplace();
    }
    MatchStats totals;
    Bytes payload;
    std::size_t flags = 0;
    unsigned tokenIndex = 0;
    for (std::size_t position = 0; position < input.size();) {
        const auto available = std::min(maxMatch, input.size() - position);
        const auto first = position - std::min(position, windowSize);
        std::optional<std::size_t> bucket;
        std::size_t candidate = noPosition;
        if (available >= minMatch) {
            if (useHash) {
                bucket = HashChain::bucket(input, position);
                candidate = chain->head(*bucket);
            } else if (position != 0) {
                candidate = position - 1;
            }
        }
        Token best{};
        if (trace) {
            std::vector<std::size_t> positions;
            if (useHash) {
                for (auto current = candidate; current != noPosition && current >= first;
                     current = chain->previous(current)) {
                    positions.push_back(current);
                }
            }
            trace({LzEvent::Kind::search, position, bucket, {}, 0, best, {}, totals, positions});
        }
        const auto attempts = useHash ? limit : windowSize;
        for (std::size_t visited = 0;
             candidate != noPosition && candidate >= first && visited < attempts;
             ++visited) {
            std::size_t length = 0;
            // Reading through the current position allows self-overlapping matches.
            while (length < available && input[candidate + length] == input[position + length]) {
                ++length;
            }
            ++totals.candidates;
            totals.comparisons += length + (length < available);
            if (length >= minMatch && length > best.length) {
                best = {0, static_cast<std::uint16_t>(position - candidate),
                        static_cast<std::uint16_t>(length)};
            }
            if (trace) {
                trace({LzEvent::Kind::candidate, position, bucket, candidate, length, best, {}, totals, {}});
            }
            if (length == available || candidate == first) {
                break;
            }
            candidate = useHash ? chain->previous(candidate) : candidate - 1;
        }

        if (tokenIndex == 0) {
            flags = payload.size();
            payload.push_back(0);
        }
        Token output = best;
        if (best.distance != 0) {
            payload[flags] |= static_cast<Byte>(1u << tokenIndex);
            appendLittle(payload, best.distance);
            payload.push_back(static_cast<Byte>(best.length - minMatch));
        } else {
            output.literal = input[position];
            payload.push_back(output.literal);
        }
        tokenIndex = (tokenIndex + 1) % 8;
        if (trace) {
            trace({LzEvent::Kind::token, position, bucket, {}, 0, best, output, totals, {}});
        }
        const auto consumed = std::max<std::size_t>(1, best.length);
        if (chain) {
            for (std::size_t i = position; i < position + consumed && input.size() - i >= minMatch; ++i) {
                chain->insert(i, HashChain::bucket(input, i));
            }
        }
        position += consumed;
    }
    if (stats) {
        *stats = totals;
    }
    if (trace) {
        trace({LzEvent::Kind::finish, input.size(), {}, {}, 0, {}, {}, totals, {}});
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
    Cursor cursor(payload);
    Bytes output;
    output.reserve(originalSize);
    while (output.size() < originalSize) {
        const auto flags = cursor.byte();
        unsigned token = 0;
        for (; token < 8 && output.size() < originalSize; ++token) {
            if ((flags & (1u << token)) == 0) {
                output.push_back(cursor.byte());
                continue;
            }
            const auto distance = cursor.read<std::uint16_t>();
            const auto length = cursor.byte() + minMatch;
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
    if (!cursor.remaining().empty()) {
        throw std::runtime_error("Trailing LZ77 data");
    }
    return output;
}

} // namespace marc
