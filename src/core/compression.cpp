#include "core/binary.hpp"

namespace marc {

using namespace std;

string_view methodName(Method method)
{
    switch (method) {
    case Method::store: return "Store";
    case Method::deflate: return "DEFLATE-style";
    case Method::blocks: return "Blocks";
    }
    throw invalid_argument("Unknown compression method");
}

Bytes deflateEncode(ByteView input)
{
    const auto tokens = lzEncode(input);
    Bytes payload;
    appendLittle(payload, static_cast<uint32_t>(tokens.size()));
    appendHuffman(payload, tokens);
    return payload;
}

Bytes decode(Method method, ByteView payload, size_t originalSize)
{
    if (originalSize > maxFileSize) {
        throw runtime_error("Output exceeds the file size limit");
    }
    switch (method) {
    case Method::store:
        if (payload.size() != originalSize) {
            throw runtime_error("Invalid stored size");
        }
        return {payload.begin(), payload.end()};
    case Method::deflate: {
        const auto size = takeLittle<uint32_t>(payload);
        // Each token uses at most one byte per decoded byte, plus the group flags.
        if (size > originalSize + (originalSize + 7) / 8) {
            throw runtime_error("Invalid DEFLATE-style token stream size");
        }
        return lzDecode(huffmanDecode(payload, size), originalSize);
    }
    case Method::blocks:
        throw invalid_argument("Block entries must be decoded by the archive reader");
    }
    throw invalid_argument("Unknown compression method");
}

Compressed compress(ByteView input)
{
    auto payload = deflateEncode(input);
    if (payload.size() > input.size()) {
        return {Method::store, {input.begin(), input.end()}};
    }
    return {Method::deflate, move(payload)};
}

} // namespace marc
