#include "core/archive.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>

namespace {

using namespace marc;
using Clock = std::chrono::steady_clock;
constexpr int trials = 3;

double milliseconds(Clock::duration elapsed)
{
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

void measure(std::string_view label, const Source& source, ByteView input, Method method, Finder finder)
{
    std::array<double, trials> encodeTime{};
    std::array<double, trials> decodeTime{};
    MatchStats stats;
    std::size_t encodedSize = 0;
    for (int i = 0; i < trials; ++i) {
        const auto start = Clock::now();
        const auto encoded = encode(method, input, {finder, Level::normal}, &stats);
        const auto encodedAt = Clock::now();
        const auto decoded = decode(method, encoded, input.size());
        const auto decodedAt = Clock::now();
        if (!std::ranges::equal(input, decoded)) {
            throw std::runtime_error("Round trip failed for " + std::string(label));
        }
        encodedSize = encoded.size();
        encodeTime[i] = milliseconds(encodedAt - start);
        decodeTime[i] = milliseconds(decodedAt - encodedAt);
    }
    std::ranges::sort(encodeTime);
    std::ranges::sort(decodeTime);
    const bool searches = method == Method::lz77 || method == Method::hybrid;
    const auto actualMethod = encodedSize > input.size() ? Method::store : method;
    const auto payloadSize = std::min(encodedSize, input.size());
    // One archive header plus the fixed-width entry fields and the encoded filename.
    const auto archiveSize = 10 + 19 + source.name.size() + payloadSize;
    const auto ratio = input.empty() ? 0.0 : 100.0 * payloadSize / input.size();
    std::cout << label << ',' << methodName(method) << ','
              << (searches ? (finder == Finder::hashChain ? "Hash Chain" : "Brute Force") : "n/a")
              << ',' << input.size() << ',' << encodedSize << ',' << methodName(actualMethod)
              << ',' << payloadSize << ',' << ratio << ',' << archiveSize << ','
              << encodeTime[trials / 2] << ',' << decodeTime[trials / 2] << ','
              << stats.candidates << ',' << stats.comparisons << '\n';
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::cerr << "Usage: marc_bench label=path [label=path ...]\n";
        return 1;
    }
    try {
        std::cout << std::fixed << std::setprecision(3)
                  << "dataset,codec,finder,input_bytes,encoded_bytes,archive_method,payload_bytes,"
                     "payload_ratio_percent,one_entry_marc_bytes,encode_ms,decode_ms,candidates,comparisons\n";
        for (int i = 1; i < argc; ++i) {
            const std::string_view argument(argv[i]);
            const auto split = argument.find('=');
            if (split == std::string_view::npos || split == 0
                || argument.substr(0, split).find_first_of(",\"\n\r") != std::string_view::npos) {
                throw std::runtime_error("Expected a CSV-safe label followed by =path");
            }
            const auto label = argument.substr(0, split);
            const auto source = describeSource(argument.substr(split + 1));
            const auto input = readSample(source.path, maxFileSize);
            if (input.size() != source.size) {
                throw std::runtime_error("Fixture changed size while reading: " + source.name);
            }
            for (const auto method : {Method::store, Method::huffman, Method::lz77, Method::hybrid}) {
                measure(label, source, input, method, Finder::hashChain);
                if (method == Method::lz77 || method == Method::hybrid) {
                    measure(label, source, input, method, Finder::bruteForce);
                }
            }
            std::cout.flush();
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
