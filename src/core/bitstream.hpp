#pragma once

#include "core/compression.hpp"

#include <stdexcept>

namespace marc {

class BitWriter {
public:
    explicit BitWriter(Bytes& bytes) : bytes_(bytes) {}

    void write(Byte bit)
    {
        if (count_ % 8 == 0) {
            bytes_.push_back(0);
        }
        bytes_.back() |= bit << (7 - count_ % 8);
        ++count_;
    }

    std::size_t count() const { return count_; }

private:
    Bytes& bytes_;
    std::size_t count_ = 0;
};

class BitReader {
public:
    explicit BitReader(ByteView bytes) : bytes_(bytes) {}

    Byte read()
    {
        if (position_ / 8 >= bytes_.size()) {
            throw std::runtime_error("Truncated Huffman bitstream");
        }
        const auto bit = (bytes_[position_ / 8] >> (7 - position_ % 8)) & 1;
        ++position_;
        return static_cast<Byte>(bit);
    }

    void finish()
    {
        if ((position_ + 7) / 8 != bytes_.size()) {
            throw std::runtime_error("Trailing Huffman data");
        }
        while (position_ % 8 != 0) {
            if (read() != 0) {
                throw std::runtime_error("Nonzero Huffman padding");
            }
        }
    }

private:
    ByteView bytes_;
    std::size_t position_ = 0;
};

} // namespace marc
