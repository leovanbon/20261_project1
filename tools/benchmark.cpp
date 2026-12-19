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

void measure(std::string_view label, ByteView input)
{
    std::array<double, trials> encodeTime{};
    std::array<double, trials> decodeTime{};
    std::size_t payloadSize = 0;
    Method method = Method::store;
    for (int i = 0; i < trials; ++i) {
        const auto start = Clock::now();
        const auto encoded = compress(input);
        const auto encodedAt = Clock::now();
        const auto decoded = decode(encoded.method, encoded.payload, input.size());
        const auto decodedAt = Clock::now();
        if (!std::ranges::equal(input, decoded)) {
            throw std::runtime_error("Round trip failed for " + std::string(label));
        }
        payloadSize = encoded.payload.size();
        method = encoded.method;
        encodeTime[i] = milliseconds(encodedAt - start);
        decodeTime[i] = milliseconds(decodedAt - encodedAt);
    }
    std::ranges::sort(encodeTime);
    std::ranges::sort(decodeTime);
    std::cout << label << ',' << input.size() << ',' << payloadSize << ',';
    if (input.empty()) {
        std::cout << "n/a";
    } else {
        std::cout << 100.0 * payloadSize / input.size();
    }
    std::cout << ',' << methodName(method) << ','
              << encodeTime[trials / 2] << ',' << decodeTime[trials / 2] << '\n';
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
                  << "dataset,input_bytes,payload_bytes,payload_ratio_percent,archive_method,compress_ms,decode_ms\n";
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
            measure(label, input);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
