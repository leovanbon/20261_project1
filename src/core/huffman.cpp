#include "core/binary.hpp"

#include <array>
#include <queue>
#include <utility>

namespace marc {

using namespace std;

namespace {

using Frequencies = array<uint32_t, 256>;
using Codes = array<Bytes, 256>;
inline constexpr size_t maxHuffmanInput = maxFileSize + (maxFileSize + 7) / 8;
// MARC stores the token count in bytes and Huffman weights as 32-bit integers.
static_assert(maxHuffmanInput <= UINT32_MAX);

struct Node {
    uint32_t weight;
    int symbol;
    int left = -1;
    int right = -1;
};

vector<Node> buildTree(const Frequencies& frequencies)
{
    vector<Node> nodes;
    // Order by weight, then by node ID so both encoder and decoder break ties alike.
    using Entry = pair<uint32_t, int>;
    priority_queue<Entry, vector<Entry>, greater<>> queue;
    for (int symbol = 0; symbol < 256; ++symbol) {
        const auto weight = frequencies[symbol];
        if (weight == 0) {
            continue;
        }
        const auto id = static_cast<int>(nodes.size());
        nodes.push_back({weight, symbol});
        queue.emplace(weight, id);
    }

    while (queue.size() > 1) {
        const auto [leftWeight, left] = queue.top();
        queue.pop();
        const auto [rightWeight, right] = queue.top();
        queue.pop();
        const auto parent = static_cast<int>(nodes.size());
        const auto weight = leftWeight + rightWeight;
        nodes.push_back({weight, -1, left, right});
        queue.emplace(weight, parent);
    }
    return nodes;
}

void assignCodes(span<const Node> nodes, int index, Bytes& path, Codes& codes)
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

Byte readBit(ByteView data, uint64_t& position)
{
    if (position / 8 >= data.size()) {
        throw runtime_error("Truncated Huffman bitstream");
    }
    const auto bit = (data[position / 8] >> (7 - position % 8)) & 1;
    ++position;
    return static_cast<Byte>(bit);
}

} // namespace

void appendHuffman(Bytes& payload, ByteView input)
{
    if (input.size() > maxHuffmanInput) {
        throw runtime_error("Huffman input exceeds the size limit");
    }
    Frequencies frequencies{};
    for (const Byte symbol : input) {
        ++frequencies[symbol];
    }

    uint16_t count = 0;
    for (const auto frequency : frequencies) {
        count += frequency != 0;
    }
    appendLittle(payload, count);
    for (size_t symbol = 0; symbol < frequencies.size(); ++symbol) {
        if (frequencies[symbol] != 0) {
            payload.push_back(static_cast<Byte>(symbol));
            appendLittle(payload, frequencies[symbol]);
        }
    }

    const auto nodes = buildTree(frequencies);
    Codes codes;
    if (!nodes.empty()) {
        Bytes path;
        assignCodes(nodes, static_cast<int>(nodes.size()) - 1, path, codes);
    }
    uint64_t encodedBits = 0;
    for (size_t symbol = 0; symbol < frequencies.size(); ++symbol) {
        encodedBits += uint64_t{frequencies[symbol]} * codes[symbol].size();
    }
    payload.reserve(payload.size() + (encodedBits + 7) / 8);

    uint64_t bitCount = 0;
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
}

Bytes huffmanEncode(ByteView input)
{
    Bytes payload;
    appendHuffman(payload, input);
    return payload;
}

Bytes huffmanDecode(ByteView payload, size_t originalSize)
{
    if (originalSize > maxHuffmanInput) {
        throw runtime_error("Huffman output exceeds the size limit");
    }
    const auto count = takeLittle<uint16_t>(payload);
    if (count > 256 || count > originalSize) {
        throw runtime_error("Invalid Huffman symbol count");
    }
    Frequencies remaining{};
    uint64_t total = 0;
    for (uint16_t i = 0; i < count; ++i) {
        const auto symbol = takeByte(payload);
        const auto weight = takeLittle<uint32_t>(payload);
        if (weight == 0 || remaining[symbol] != 0) {
            throw runtime_error("Invalid Huffman frequency table");
        }
        remaining[symbol] = weight;
        total += weight;
    }
    if (total != originalSize) {
        throw runtime_error("Huffman frequencies do not match the output size");
    }
    const auto nodes = buildTree(remaining);
    // Even a one-symbol tree uses one bit per byte.
    if (payload.size() < (originalSize + 7) / 8) {
        throw runtime_error("Truncated Huffman bitstream");
    }
    uint64_t position = 0;
    Bytes output;
    output.reserve(originalSize);
    for (size_t i = 0; i < originalSize; ++i) {
        auto node = static_cast<int>(nodes.size()) - 1;
        if (nodes.size() == 1 && readBit(payload, position) != 0) {
            throw runtime_error("Invalid one-symbol Huffman code");
        }
        while (nodes[node].symbol < 0) {
            node = readBit(payload, position) ? nodes[node].right : nodes[node].left;
        }
        const auto symbol = static_cast<Byte>(nodes[node].symbol);
        if (remaining[symbol] == 0) {
            throw runtime_error("Decoded Huffman symbols do not match the frequency table");
        }
        --remaining[symbol];
        output.push_back(symbol);
    }
    if ((position + 7) / 8 != payload.size()) {
        throw runtime_error("Trailing Huffman data");
    }
    while (position % 8 != 0) {
        if (readBit(payload, position) != 0) {
            throw runtime_error("Nonzero Huffman padding");
        }
    }
    return output;
}

} // namespace marc
