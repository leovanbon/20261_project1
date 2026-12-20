#include "core/binary.hpp"

#include <array>
#include <functional>
#include <queue>
#include <utility>

namespace marc {
namespace {

using Frequencies = std::array<std::uint32_t, 256>;
using Codes = std::array<Bytes, 256>;
inline constexpr std::size_t maxHuffmanInput = maxFileSize + (maxFileSize + 7) / 8;

std::vector<HuffmanNode> buildTree(const Frequencies& frequencies, const HuffmanTrace& trace = {})
{
    std::vector<HuffmanNode> nodes;
    // Order by weight, then by node ID so both encoder and decoder break ties alike.
    using Entry = std::pair<std::uint32_t, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;
    for (int symbol = 0; symbol < 256; ++symbol) {
        const auto weight = frequencies[symbol];
        if (weight == 0) {
            continue;
        }
        const auto id = static_cast<int>(nodes.size());
        nodes.push_back({weight, symbol});
        queue.emplace(weight, id);
    }

    const auto record = [&](HuffmanEvent::Kind kind, int left = -1, int right = -1, int parent = -1) {
        auto copy = queue;
        std::vector<int> ordered;
        while (!copy.empty()) {
            ordered.push_back(copy.top().second);
            copy.pop();
        }
        trace({kind, nodes, ordered, left, right, parent, {}, {}, 0});
    };

    if (trace) {
        record(HuffmanEvent::Kind::queue);
    }
    while (queue.size() > 1) {
        const auto [leftWeight, left] = queue.top();
        queue.pop();
        const auto [rightWeight, right] = queue.top();
        queue.pop();
        if (trace) {
            record(HuffmanEvent::Kind::select, left, right);
        }
        const auto parent = static_cast<int>(nodes.size());
        const auto weight = leftWeight + rightWeight;
        nodes.push_back({weight, -1, left, right});
        queue.emplace(weight, parent);
        if (trace) {
            record(HuffmanEvent::Kind::merge, left, right, parent);
        }
    }
    return nodes;
}

void assignCodes(std::span<const HuffmanNode> nodes, int index, Bytes& path, Codes& codes)
{
    const auto& node = nodes[index];
    if (node.symbol >= 0) {
        codes[node.symbol] = path.empty() ? Bytes{0} : path;
        return;
    }
    path.push_back(0);
    assignCodes(nodes, node.left, path, codes);
    path.back() = 1;
    assignCodes(nodes, node.right, path, codes);
    path.pop_back();
}

Byte readBit(ByteView data, std::size_t& position)
{
    if (position / 8 >= data.size()) {
        throw std::runtime_error("Truncated Huffman bitstream");
    }
    const auto bit = (data[position / 8] >> (7 - position % 8)) & 1;
    ++position;
    return static_cast<Byte>(bit);
}

} // namespace

Bytes huffmanEncode(ByteView input, const HuffmanTrace& trace)
{
    if (input.size() > maxHuffmanInput) {
        throw std::runtime_error("Huffman input exceeds the size limit");
    }
    Frequencies frequencies{};
    for (const Byte symbol : input) {
        ++frequencies[symbol];
    }

    Bytes payload;
    std::uint16_t count = 0;
    for (const auto frequency : frequencies) {
        count += frequency != 0;
    }
    appendLittle(payload, count);
    for (std::size_t symbol = 0; symbol < frequencies.size(); ++symbol) {
        if (frequencies[symbol] != 0) {
            payload.push_back(static_cast<Byte>(symbol));
            appendLittle(payload, frequencies[symbol]);
        }
    }

    const auto nodes = buildTree(frequencies, trace);
    Codes codes;
    if (!nodes.empty()) {
        Bytes path;
        assignCodes(nodes, static_cast<int>(nodes.size()) - 1, path, codes);
    }
    const auto dataOffset = payload.size();
    std::size_t bitCount = 0;
    for (const auto symbol : input) {
        for (const auto bit : codes[symbol]) {
            // Pack bits from the most significant to the least significant.
            if (bitCount % 8 == 0) {
                payload.push_back(0);
            }
            payload.back() |= bit << (7 - bitCount % 8);
            ++bitCount;
        }
    }
    if (trace) {
        const std::vector<int> root = nodes.empty() ? std::vector<int>{}
                                                  : std::vector<int>{static_cast<int>(nodes.size()) - 1};
        trace({HuffmanEvent::Kind::finish, nodes, root, -1, -1, -1,
               codes, ByteView(payload).subspan(dataOffset), bitCount});
    }
    return payload;
}

Bytes huffmanDecode(ByteView payload, std::size_t originalSize)
{
    if (originalSize > maxHuffmanInput) {
        throw std::runtime_error("Huffman output exceeds the size limit");
    }
    const auto count = takeLittle<std::uint16_t>(payload);
    if (count > 256 || count > originalSize) {
        throw std::runtime_error("Invalid Huffman symbol count");
    }
    Frequencies remaining{};
    std::uint64_t total = 0;
    for (std::uint16_t i = 0; i < count; ++i) {
        const auto symbol = takeByte(payload);
        const auto weight = takeLittle<std::uint32_t>(payload);
        if (weight == 0 || remaining[symbol] != 0) {
            throw std::runtime_error("Invalid Huffman frequency table");
        }
        remaining[symbol] = weight;
        total += weight;
    }
    if (total != originalSize) {
        throw std::runtime_error("Huffman frequencies do not match the output size");
    }
    const auto nodes = buildTree(remaining);
    // Even a one-symbol tree uses one bit per byte.
    if (payload.size() < (originalSize + 7) / 8) {
        throw std::runtime_error("Truncated Huffman bitstream");
    }
    std::size_t position = 0;
    Bytes output;
    output.reserve(originalSize);
    for (std::size_t i = 0; i < originalSize; ++i) {
        auto node = static_cast<int>(nodes.size()) - 1;
        if (nodes.size() == 1 && readBit(payload, position) != 0) {
            throw std::runtime_error("Invalid one-symbol Huffman code");
        }
        while (nodes[node].symbol < 0) {
            node = readBit(payload, position) ? nodes[node].right : nodes[node].left;
        }
        const auto symbol = static_cast<Byte>(nodes[node].symbol);
        if (remaining[symbol] == 0) {
            throw std::runtime_error("Decoded Huffman symbols do not match the frequency table");
        }
        --remaining[symbol];
        output.push_back(symbol);
    }
    if ((position + 7) / 8 != payload.size()) {
        throw std::runtime_error("Trailing Huffman data");
    }
    while (position % 8 != 0) {
        if (readBit(payload, position) != 0) {
            throw std::runtime_error("Nonzero Huffman padding");
        }
    }
    return output;
}

} // namespace marc
