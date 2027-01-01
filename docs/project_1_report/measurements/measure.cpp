// Build from the project root with the commands in Appendix C.
#include "core/archive.hpp"
#include "core/binary.hpp"
#include <algorithm>
#include <iostream>
using namespace marc;

int main(int argc, char** argv) {
    std::cout << "file,block,input,literals,matches,tokens_bytes,symbols,header,bitstream_bytes,candidate,method\n";
    for (int i = 1; i < argc; ++i) {
        auto src = describeSource(argv[i]);
        std::size_t block = 0;
        forEachSourceBlock(src, [&](ByteView input) {
            auto tokens = lzEncode(input);
            auto encoded = deflateEncode(input);
            auto result = compress(input);
            auto decoded = decode(Method::deflate, encoded, input.size());
            if (!std::ranges::equal(decoded, input)) throw std::runtime_error("round trip failed");
            ByteView t = tokens;
            std::size_t literals = 0, matches = 0;
            while (!t.empty()) {
                auto flags = takeByte(t);
                for (int j = 0; j < 8 && !t.empty(); ++j) {
                    if (flags & (1u << j)) {
                        takeLittle<std::uint16_t>(t);
                        ++matches;
                    } else ++literals;
                    takeByte(t);
                }
            }
            ByteView p = encoded;
            if (takeLittle<std::uint32_t>(p) != tokens.size()) throw std::runtime_error("token size");
            auto k = takeLittle<std::uint16_t>(p);
            auto header = 6 + 5 * k;
            std::cout << src.name << ',' << ++block << ',' << input.size() << ',' << literals
                      << ',' << matches << ',' << tokens.size() << ',' << k << ',' << header
                      << ',' << encoded.size()-header << ',' << encoded.size()
                      << ',' << methodName(result.method) << '\n';
        });
    }
}
