#pragma once

#include "core/compression.hpp"

#include <stdexcept>

namespace marc {

template<class T, class Put>
void writeLittle(T value, Put put)
{
    static_assert(sizeof(T) <= sizeof(std::uint64_t));
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        put(static_cast<Byte>(static_cast<std::uint64_t>(value) >> (8 * i)));
    }
}

template<class T, class Get>
T readLittle(Get get)
{
    static_assert(sizeof(T) <= sizeof(std::uint64_t));
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        value |= static_cast<std::uint64_t>(get()) << (8 * i);
    }
    return static_cast<T>(value);
}

template<class T>
void appendLittle(Bytes& bytes, T value)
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

template<class T>
T takeLittle(ByteView& input)
{
    return readLittle<T>([&] { return takeByte(input); });
}

} // namespace marc
