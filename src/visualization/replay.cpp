#include "visualization/replay.hpp"

namespace marc::visualization {

LzReplay replayLz(ByteView sample, Options options)
{
    LzReplay replay;
    std::size_t searchStart = 0;
    lzEncode(sample, options, &replay.totals, [&](LzEvent event) {
        if (event.kind == LzEvent::Kind::search || event.kind == LzEvent::Kind::finish) {
            searchStart = replay.frames.size();
        }
        if (event.kind == LzEvent::Kind::token) {
            replay.tokens.push_back(event.output);
        }
        const auto chain = event.chain;
        event.chain = {};
        replay.frames.push_back({event, searchStart, replay.tokens.size(), {chain.begin(), chain.end()}});
    });
    return replay;
}

HuffmanReplay replayHuffman(ByteView sample)
{
    HuffmanReplay replay;
    huffmanEncode(sample, [&](const HuffmanEvent& event) {
        replay.frames.push_back({event.kind, {event.nodes.begin(), event.nodes.end()},
                                 {event.queue.begin(), event.queue.end()}, event.left,
                                 event.right, event.parent});
        if (event.kind == HuffmanEvent::Kind::finish) {
            replay.codes.assign(event.codes.begin(), event.codes.end());
            replay.bits.assign(event.bits.begin(), event.bits.end());
            replay.bitCount = event.bitCount;
        }
    });
    return replay;
}

} // namespace marc::visualization
