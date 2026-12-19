#pragma once

#include "core/compression.hpp"

namespace marc::visualization {

struct LzFrame {
    LzEvent event;
    std::size_t searchStart;
    std::size_t tokenCount;
    std::vector<std::size_t> chain;
};

struct LzReplay {
    std::vector<LzFrame> frames;
    std::vector<Token> tokens;
};

struct HuffmanFrame {
    HuffmanEvent::Kind kind;
    std::vector<HuffmanNode> nodes;
    std::vector<int> queue;
    int left;
    int right;
    int parent;
};

struct HuffmanReplay {
    Bytes input;
    std::vector<HuffmanFrame> frames;
    std::vector<Bytes> codes;
    Bytes bits;
    std::size_t bitCount = 0;
};

struct DeflateReplay {
    LzReplay lz;
    HuffmanReplay huffman;
};

DeflateReplay replayDeflate(ByteView sample);

} // namespace marc::visualization
