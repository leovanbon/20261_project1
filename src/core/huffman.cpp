#include "core/binary.hpp"

#include <array>
#include <functional>
#include <queue>
using namespace std;

namespace marc {
namespace {

using Frequencies = array<uint32_t, 256>;
using Codes = array<Bytes, 256>;
constexpr size_t MAX_HUFFMAN_INPUT = maxFileSize + (maxFileSize + 7) / 8;

vector<HuffmanNode> buildTree(const Frequencies& freq, const HuffmanTrace& trace = {})
{
    vector<HuffmanNode> nodes;
    using Entry = pair<uint32_t, int>;
    priority_queue<Entry, vector<Entry>, greater<>> pq;
    for (int s = 0; s < 256; ++s) {
        if (freq[s]) {
            nodes.push_back({freq[s], s});
            pq.emplace(freq[s], (int)nodes.size() - 1);
        }
    }

    auto emit = [&](HuffmanEvent::Kind kind, int left = -1, int right = -1, int parent = -1) {
        auto copy = pq;
        vector<int> ordered;
        while (!copy.empty()) {
            ordered.push_back(copy.top().second);
            copy.pop();
        }
        trace({kind, nodes, ordered, left, right, parent, {}, {}, 0});
    };

    if (trace) emit(HuffmanEvent::Kind::queue);
    while (pq.size() > 1) {
        auto [lw, l] = pq.top();
        pq.pop();
        auto [rw, r] = pq.top();
        pq.pop();
        if (trace) emit(HuffmanEvent::Kind::select, l, r);
        int p = nodes.size();
        nodes.push_back({lw + rw, -1, l, r});
        pq.emplace(lw + rw, p);
        if (trace) emit(HuffmanEvent::Kind::merge, l, r, p);
    }
    return nodes;
}

void assignCodes(span<const HuffmanNode> nodes, int i, Bytes& path, Codes& codes)
{
    const auto& node = nodes[i];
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

Byte readBit(ByteView data, size_t& pos)
{
    if (pos / 8 >= data.size()) throw runtime_error("Truncated Huffman bitstream");
    Byte bit = (data[pos / 8] >> (7 - pos % 8)) & 1;
    ++pos;
    return bit;
}

} // namespace

Bytes huffmanEncode(ByteView in, const HuffmanTrace& trace)
{
    if (in.size() > MAX_HUFFMAN_INPUT) throw runtime_error("Huffman input exceeds the size limit");
    Frequencies freq{};
    for (Byte c : in) ++freq[c];

    Bytes out;
    uint16_t count = 0;
    for (auto f : freq) count += f != 0;
    appendLittle(out, count);
    for (int s = 0; s < 256; ++s) {
        if (freq[s]) {
            out.push_back(Byte(s));
            appendLittle(out, freq[s]);
        }
    }

    auto nodes = buildTree(freq, trace);
    Codes codes;
    if (!nodes.empty()) {
        Bytes path;
        assignCodes(nodes, (int)nodes.size() - 1, path, codes);
    }
    size_t start = out.size(), bitCount = 0;
    for (Byte c : in) {
        for (Byte bit : codes[c]) {
            if (bitCount % 8 == 0) out.push_back(0);
            out.back() |= bit << (7 - bitCount % 8);
            ++bitCount;
        }
    }
    if (trace) {
        vector<int> root;
        if (!nodes.empty()) root.push_back((int)nodes.size() - 1);
        trace({HuffmanEvent::Kind::finish, nodes, root, -1, -1, -1, codes,
               ByteView(out).subspan(start), bitCount});
    }
    return out;
}

Bytes huffmanDecode(ByteView in, size_t originalSize)
{
    if (originalSize > MAX_HUFFMAN_INPUT) throw runtime_error("Huffman output exceeds the size limit");
    auto count = takeLittle<uint16_t>(in);
    if (count > 256 || count > originalSize) throw runtime_error("Invalid Huffman symbol count");

    Frequencies rem{};
    uint64_t total = 0;
    for (uint16_t i = 0; i < count; ++i) {
        Byte s = takeByte(in);
        auto w = takeLittle<uint32_t>(in);
        if (!w || rem[s]) throw runtime_error("Invalid Huffman frequency table");
        rem[s] = w;
        total += w;
    }
    if (total != originalSize) throw runtime_error("Huffman frequencies do not match the output size");
    auto nodes = buildTree(rem);
    if (in.size() < (originalSize + 7) / 8) throw runtime_error("Truncated Huffman bitstream");

    size_t pos = 0;
    Bytes out;
    out.reserve(originalSize);
    for (size_t i = 0; i < originalSize; ++i) {
        int node = (int)nodes.size() - 1;
        if (nodes.size() == 1 && readBit(in, pos) != 0) {
            throw runtime_error("Invalid one-symbol Huffman code");
        }
        while (nodes[node].symbol < 0) {
            node = readBit(in, pos) ? nodes[node].right : nodes[node].left;
        }
        Byte s = nodes[node].symbol;
        if (!rem[s]) throw runtime_error("Decoded Huffman symbols do not match the frequency table");
        --rem[s];
        out.push_back(s);
    }
    if ((pos + 7) / 8 != in.size()) throw runtime_error("Trailing Huffman data");
    while (pos % 8) {
        if (readBit(in, pos)) throw runtime_error("Nonzero Huffman padding");
    }
    return out;
}

} // namespace marc
