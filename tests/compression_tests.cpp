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
        const auto encoded = deflateEncode(input);
        require(decode(Method::deflate, encoded, input.size()) == input, "DEFLATE-style round trip failed");
        const auto packed = compress(input);
        require(packed.payload.size() <= input.size(), "Expansion fallback failed");
        require(decode(packed.method, packed.payload, input.size()) == input, "Fallback round trip failed");
    }
    const Bytes tiny{1, 2};
    require(compress(tiny).method == Method::store, "Metadata must count for fallback");
    require(compress(Bytes(4096, 'A')).method == Method::deflate, "Repetitive input should compress");
}

void matchFinding()
{
    const Bytes overlap(260, 'x');
    const auto overlapBytes = lzEncode(overlap);
    require(overlapBytes == Bytes{0x02, 'x', 1, 0, 0xFF, 'x'}, "Overlapping match encoding");
    require(lzDecode(overlapBytes, overlap.size()) == overlap, "Overlapping decode");
    for (const auto distance : {windowSize, windowSize + 1}) {
        Bytes input{1, 2, 3};
        input.resize(distance, 0);
        input.insert(input.end(), {1, 2, 3});
        const auto encoded = lzEncode(input);
        require(lzDecode(encoded, input.size()) == input, "Window round trip");
    }

    const std::string phrase = "abcabcabcxyzabcxyz";
    const Bytes consumed(phrase.begin(), phrase.end());
    const auto encoded = lzEncode(consumed);
    require(lzDecode(encoded, consumed.size()) == consumed, "Consumed positions round trip");

    const Bytes collision{0, 0, 0, 255, 0, 130, 138};
    require(lzDecode(lzEncode(collision), collision.size()) == collision, "Hash collision round trip");

    Bytes chain;
    for (Byte i = 1; i <= 70; ++i) {
        chain.insert(chain.end(), {'a', 'b', 'c', i});
    }
    require(lzDecode(lzEncode(chain), chain.size()) == chain, "Long hash-chain round trip");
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
    rejects([] { decode(Method::deflate, Bytes{255, 255, 255, 255}, 1); });
    rejects([] { decode(Method::lz77, {}, maxFileSize + 1); });
}

void deterministicExamples()
{
    require(lzEncode(Bytes{'A', 'B', 'A', 'B', 'A', 'B', 'A', 'B'})
                == Bytes{0x04, 0x41, 0x42, 0x02, 0x00, 0x03},
            "Exact LZ77 encoding");
    const auto data = Bytes{'b', 'a', 'a', 'c'};
    const auto encoded = huffmanEncode(data);
    const auto expected = Bytes{3, 0, 'a', 2, 0, 0, 0, 'b', 1, 0, 0, 0, 'c', 1, 0, 0, 0, 0x8C};
    require(encoded == expected, "Deterministic Huffman encoding");
    require(huffmanDecode(encoded, data.size()) == data, "Huffman round trip");
}

} // namespace

int main()
{
    try {
        roundTrips();
        matchFinding();
        malformed();
        deterministicExamples();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
