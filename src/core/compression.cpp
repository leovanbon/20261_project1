#include "core/binary.hpp"
using namespace std;

namespace marc {

string_view methodName(Method m)
{
    switch (m) {
    case Method::store: return "Store";
    case Method::huffman: return "Huffman";
    case Method::lz77: return "LZ77";
    case Method::deflate: return "DEFLATE-style";
    }
    throw invalid_argument("Unknown compression method");
}

Bytes deflateEncode(ByteView in, const LzTrace& lzTrace, const HuffmanTrace& huffmanTrace)
{
    auto tokens = lzEncode(in, lzTrace);
    auto coded = huffmanEncode(tokens, huffmanTrace);
    Bytes out;
    out.reserve(sizeof(uint32_t) + coded.size());
    appendLittle(out, (uint32_t)tokens.size());
    out.insert(out.end(), coded.begin(), coded.end());
    return out;
}

Bytes decode(Method method, ByteView payload, size_t originalSize)
{
    if (originalSize > maxFileSize) throw runtime_error("Output exceeds the file size limit");
    switch (method) {
    case Method::store:
        if (payload.size() != originalSize) throw runtime_error("Invalid stored size");
        return {payload.begin(), payload.end()};
    case Method::huffman:
        return huffmanDecode(payload, originalSize);
    case Method::lz77:
        return lzDecode(payload, originalSize);
    case Method::deflate: {
        auto size = takeLittle<uint32_t>(payload);
        if (size > originalSize + (originalSize + 7) / 8) {
            throw runtime_error("Invalid DEFLATE-style token stream size");
        }
        return lzDecode(huffmanDecode(payload, size), originalSize);
    }
    }
    throw invalid_argument("Unknown compression method");
}

Compressed compress(ByteView in)
{
    auto payload = deflateEncode(in);
    if (payload.size() > in.size()) return {Method::store, {in.begin(), in.end()}};
    return {Method::deflate, move(payload)};
}

} // namespace marc
