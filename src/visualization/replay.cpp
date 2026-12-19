#include "visualization/replay.hpp"

namespace marc::visualization {

DeflateReplay replayDeflate(ByteView sample)
{
    DeflateReplay replay;
    std::size_t searchStart = 0;
    const auto recordLz = [&](LzEvent event) {
        if (event.kind == LzEvent::Kind::search || event.kind == LzEvent::Kind::finish) {
            searchStart = replay.lz.frames.size();
        }
        if (event.kind == LzEvent::Kind::token) {
            replay.lz.tokens.push_back(event.output);
        }
        if (event.kind == LzEvent::Kind::finish) {
            replay.huffman.input.assign(event.serialized.begin(), event.serialized.end());
        }
        const auto chain = event.chain;
        event.chain = {};
        event.serialized = {};
        replay.lz.frames.push_back({event, searchStart, replay.lz.tokens.size(), {chain.begin(), chain.end()}});
    };
    const auto recordHuffman = [&](const HuffmanEvent& event) {
        replay.huffman.frames.push_back({event.kind, {event.nodes.begin(), event.nodes.end()},
                                         {event.queue.begin(), event.queue.end()}, event.left,
                                         event.right, event.parent});
        if (event.kind == HuffmanEvent::Kind::finish) {
            replay.huffman.codes.assign(event.codes.begin(), event.codes.end());
            replay.huffman.bits.assign(event.bits.begin(), event.bits.end());
            replay.huffman.bitCount = event.bitCount;
        }
    };
    deflateEncode(sample, recordLz, recordHuffman);
    return replay;
}

} // namespace marc::visualization
