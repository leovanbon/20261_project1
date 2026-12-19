#include "core/binary.hpp"

namespace marc {

std::string_view methodName(Method method)
{
    switch (method) {
    case Method::store: return "Store";
    case Method::huffman: return "Huffman";
    case Method::lz77: return "LZ77";
    case Method::hybrid: return "LZ77 + Huffman";
    }
    throw std::invalid_argument("Unknown compression method");
}

Bytes encode(Method method, ByteView input, Options options, MatchStats* stats)
{
    if (input.size() > maxFileSize) {
        throw std::runtime_error("Input exceeds the file size limit");
    }
    if (stats) {
        *stats = {};
    }
    switch (method) {
    case Method::store:
        return {input.begin(), input.end()};
    case Method::huffman:
        return huffmanEncode(input);
    case Method::lz77:
        return lzEncode(input, options, stats);
    case Method::hybrid: {
        const auto tokens = lzEncode(input, options, stats);
        auto coded = huffmanEncode(tokens);
        Bytes payload;
        payload.reserve(sizeof(std::uint32_t) + coded.size());
        appendLittle(payload, static_cast<std::uint32_t>(tokens.size()));
        payload.insert(payload.end(), coded.begin(), coded.end());
        return payload;
    }
    }
    throw std::invalid_argument("Unknown compression method");
}

Bytes decode(Method method, ByteView payload, std::size_t originalSize)
{
    if (originalSize > maxFileSize) {
        throw std::runtime_error("Output exceeds the file size limit");
    }
    switch (method) {
    case Method::store:
        if (payload.size() != originalSize) {
            throw std::runtime_error("Invalid stored size");
        }
        return {payload.begin(), payload.end()};
    case Method::huffman:
        return huffmanDecode(payload, originalSize);
    case Method::lz77:
        return lzDecode(payload, originalSize);
    case Method::hybrid: {
        Cursor cursor(payload);
        const auto size = cursor.read<std::uint32_t>();
        // Each token uses at most one byte per decoded byte, plus the group flags.
        if (size > originalSize + (originalSize + 7) / 8) {
            throw std::runtime_error("Invalid hybrid token stream size");
        }
        return lzDecode(huffmanDecode(cursor.remaining(), size), originalSize);
    }
    }
    throw std::invalid_argument("Unknown compression method");
}

Compressed compress(Method preferred, ByteView input, Options options)
{
    auto payload = encode(preferred, input, options);
    if (payload.size() > input.size()) {
        return {Method::store, {input.begin(), input.end()}};
    }
    return {preferred, std::move(payload)};
}

} // namespace marc
