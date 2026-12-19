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
    MatchStats totals;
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
    std::vector<HuffmanFrame> frames;
    std::vector<Bytes> codes;
    Bytes bits;
    std::size_t bitCount = 0;
};

LzReplay replayLz(ByteView sample, Options options);
HuffmanReplay replayHuffman(ByteView sample);

} // namespace marc::visualization
