#include "core/binary.hpp"

#include <algorithm>
#include <iostream>
#include <random>
#include <string>

using namespace marc;

namespace {

void require(bool condition, const char* message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Action>
void rejects(Action action)
{
    try {
        action();
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("Expected malformed data to be rejected");
}

void roundTrips()
{
    Bytes random(8192);
    std::mt19937 engine(342);
    std::generate(random.begin(), random.end(), [&] { return static_cast<Byte>(engine()); });
    Bytes symbols(256);
    for (std::size_t i = 0; i < symbols.size(); ++i) {
        symbols[i] = static_cast<Byte>(i);
    }
    for (const auto& input : {Bytes{}, Bytes{42}, Bytes{0, 255, 254}, Bytes(4096, 0), random, symbols}) {
        for (const auto method : {Method::store, Method::huffman, Method::lz77, Method::hybrid}) {
            const auto encoded = encode(method, input);
            require(decode(method, encoded, input.size()) == input, "Codec round trip failed");
            const auto packed = compress(method, input);
            require(packed.payload.size() <= input.size(), "Expansion fallback failed");
            require(decode(packed.method, packed.payload, input.size()) == input, "Fallback round trip failed");
        }
    }
    const Bytes tiny{1, 2};
    require(compress(Method::huffman, tiny).method == Method::store, "Huffman metadata must count");
    require(compress(Method::hybrid, tiny).method == Method::store, "Hybrid metadata must count");
    require(compress(Method::lz77, tiny).method == Method::store, "LZ77 flags must count");
}

void matchFinding()
{
    const Bytes overlap(260, 'x');
    for (auto finder : {Finder::bruteForce, Finder::hashChain}) {
        std::vector<Token> tokens;
        MatchStats stats;
        const auto encoded = lzEncode(overlap, {finder}, &stats, [&](const LzEvent& event) {
            if (event.kind == LzEvent::Kind::token) {
                tokens.push_back(event.output);
            }
        });
        require(tokens == std::vector<Token>{{'x', 0, 0}, {0, 1, 258}, {'x', 0, 0}}, "Overlapping match");
        require(stats.candidates == 1 && stats.comparisons == 258, "Comparison counters");
        require(lzDecode(encoded, overlap.size()) == overlap, "Overlapping decode");
    }
    for (const auto distance : {windowSize, windowSize + 1}) {
        Bytes input{1, 2, 3};
        input.resize(distance, 0);
        input.insert(input.end(), {1, 2, 3});
        for (const auto finder : {Finder::bruteForce, Finder::hashChain}) {
            Token final;
            const auto encoded = lzEncode(input, {finder}, nullptr, [&](const LzEvent& event) {
                if (event.kind == LzEvent::Kind::token && event.position == distance) {
                    final = event.output;
                }
            });
            require(final.distance == (distance == windowSize ? windowSize : 0), "Window boundary");
            require(lzDecode(encoded, input.size()) == input, "Window round trip");
        }
    }

    const std::string phrase = "abcabcabcxyzabcxyz";
    const Bytes consumed(phrase.begin(), phrase.end());
    bool linked = false;
    const auto encoded = lzEncode(consumed, {}, nullptr, [&](const LzEvent& event) {
        if (event.kind == LzEvent::Kind::token && event.position == 12) {
            linked = event.output == Token{0, 6, 6};
        }
    });
    require(linked, "Positions inside matches must be inserted in the chain");
    require(lzDecode(encoded, consumed.size()) == consumed, "Consumed positions round trip");

    const Bytes collision{0, 0, 0, 255, 0, 130, 138};
    bool verified = false;
    lzEncode(collision, {}, nullptr, [&](const LzEvent& event) {
        if (event.position == 4 && event.candidate == 0 && event.matched < minMatch) {
            verified = true;
        }
    });
    require(verified, "Hash collisions must be compared byte for byte");

    Bytes chain;
    for (Byte i = 1; i <= 20; ++i) {
        chain.insert(chain.end(), {'a', 'b', 'c', i});
    }
    const auto visits = [&](Level level) {
        std::size_t candidates = 0;
        lzEncode(chain, {Finder::hashChain, level}, nullptr, [&](const LzEvent& event) {
            if (event.position == 76 && event.kind == LzEvent::Kind::candidate) {
                ++candidates;
            }
        });
        return candidates;
    };
    require(visits(Level::fast) == 8 && visits(Level::normal) == 19, "Hash-chain candidate cap");
}

void malformed()
{
    rejects([] { decode(Method::store, Bytes{42}, 2); });
    rejects([] { lzDecode(Bytes{1, 0, 0, 0}, 3); });
    rejects([] { lzDecode(Bytes{1, 1, 0, 0}, 3); });
    rejects([] { lzDecode(Bytes{1, 0}, 3); });
    rejects([] { lzDecode(Bytes{2, 'x'}, 1); });
    rejects([] { lzDecode(Bytes{2, 'x', 1, 0, 1}, 4); });
    rejects([] { lzDecode(Bytes{0, 'x', 'y'}, 1); });
    rejects([] { huffmanDecode(Bytes{0, 0}, 1); });
    rejects([] { huffmanDecode(Bytes{1, 1}, 257); });
    auto one = huffmanEncode(Bytes(9, 'z'));
    one.back() = 1;
    rejects([&] { huffmanDecode(one, 9); });
    one.back() = 128;
    rejects([&] { huffmanDecode(one, 9); });
    auto two = huffmanEncode(Bytes{'a', 'b', 'a', 'b'});
    two.back() = 0;
    rejects([&] { huffmanDecode(two, 4); });
    two.pop_back();
    rejects([&] { huffmanDecode(two, 4); });
    rejects([] { decode(Method::hybrid, Bytes{255, 255, 255, 255}, 1); });
    rejects([] { decode(Method::lz77, {}, maxFileSize + 1); });
}

void huffmanTrace()
{
    using Kind = HuffmanEvent::Kind;
    std::vector<Kind> events;
    const Bytes data{'b', 'a', 'a', 'c'};
    auto encoded = huffmanEncode(data, [&](const HuffmanEvent& event) {
        events.push_back(event.kind);
        if (event.kind == Kind::finish) {
            require(event.bitCount == 6 && event.nodes.size() == 5, "Huffman final trace");
            require(event.codes['a'] == Bytes{0} && event.codes['b'] == Bytes{1, 0}, "Stable Huffman order");
        }
    });
    require(events == std::vector<Kind>{Kind::queue, Kind::select, Kind::merge, Kind::select, Kind::merge,
                                        Kind::finish}, "Huffman event order");
    require(encoded == huffmanEncode(data) && huffmanDecode(encoded, data.size()) == data, "Huffman trace parity");
}

} // namespace

int main()
{
    try {
        roundTrips();
        matchFinding();
        malformed();
        huffmanTrace();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
