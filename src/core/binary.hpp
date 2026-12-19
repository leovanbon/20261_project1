#pragma once

#include "core/compression.hpp"

#include <concepts>
#include <stdexcept>

namespace marc {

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

class Cursor {
public:
    explicit Cursor(ByteView bytes) : bytes_(bytes) {}

    Byte byte()
    {
        if (bytes_.empty()) {
            throw std::runtime_error("Unexpected end of compressed data");
        }
        const Byte value = bytes_.front();
        bytes_ = bytes_.subspan(1);
        return value;
    }

    template<std::unsigned_integral Integer>
    Integer read()
    {
        return readLittle<Integer>([&] { return byte(); });
    }

    ByteView remaining() const { return bytes_; }

private:
    ByteView bytes_;
};

} // namespace marc
