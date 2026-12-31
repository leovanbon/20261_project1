#pragma once

#include "core/compression.hpp"

#include <concepts>
#include <stdexcept>

namespace marc {

// Write directly after any existing MARC fields, without copying the encoded stream.
void appendHuffman(Bytes& payload, ByteView input);

template<std::unsigned_integral Integer, class Put>
void writeLittle(Integer value, Put put)
{
    static_assert(sizeof(Integer) <= sizeof(std::uint64_t));
    for (std::size_t i = 0; i < sizeof(Integer); ++i) {
        put(static_cast<Byte>(static_cast<std::uint64_t>(value) >> (8 * i)));
    }
}

template<std::unsigned_integral Integer, class Get>
Integer readLittle(Get get)
{
    static_assert(sizeof(Integer) <= sizeof(std::uint64_t));
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < sizeof(Integer); ++i) {
        value |= static_cast<std::uint64_t>(get()) << (8 * i);
    }
    return static_cast<Integer>(value);
}

template<std::unsigned_integral Integer>
void appendLittle(Bytes& bytes, Integer value)
{
    writeLittle(value, [&](Byte byte) { bytes.push_back(byte); });
}

inline Byte takeByte(ByteView& input)
{
    if (input.empty()) {
        throw std::runtime_error("Unexpected end of compressed data");
    }
    const Byte value = input.front();
    input = input.subspan(1);
    return value;
}

template<std::unsigned_integral Integer>
Integer takeLittle(ByteView& input)
{
    return readLittle<Integer>([&] { return takeByte(input); });
}

} // namespace marc
