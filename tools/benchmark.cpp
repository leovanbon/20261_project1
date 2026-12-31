#include "core/archive.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>

using namespace std;

namespace {

using namespace marc;
using Clock = chrono::steady_clock;
constexpr int trials = 3;

double milliseconds(Clock::duration elapsed)
{
    return chrono::duration<double, milli>(elapsed).count();
}

void measure(string_view label, const Source& source)
{
    array<double, trials> encodeTime{};
    array<double, trials> decodeTime{};
    uint64_t payloadSize = 0;
    Method method = Method::store;
    forEachSourceBlock(source, [&](ByteView input) {
        for (int i = 0; i < trials; ++i) {
            const auto start = Clock::now();
            const auto encoded = compress(input);
            const auto encodedAt = Clock::now();
            const auto decoded = decode(encoded.method, encoded.payload, input.size());
            const auto decodedAt = Clock::now();
            if (!ranges::equal(input, decoded)) {
                throw runtime_error("Round trip failed for " + string(label));
            }
            if (i == 0) {
                payloadSize += encoded.payload.size();
                method = encoded.method;
                if (source.size > blockSize) {
                    payloadSize += blockHeaderSize;
                    method = Method::blocks;
                }
            }
            encodeTime[i] += milliseconds(encodedAt - start);
            decodeTime[i] += milliseconds(decodedAt - encodedAt);
        }
    });
    ranges::sort(encodeTime);
    ranges::sort(decodeTime);
    cout << label << ',' << source.size << ',' << payloadSize << ',';
    if (source.size == 0) {
        cout << "n/a";
    } else {
        cout << 100.0 * payloadSize / source.size;
    }
    cout << ',' << methodName(method) << ','
         << encodeTime[trials / 2] << ',' << decodeTime[trials / 2] << '\n';
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        cerr << "Usage: marc_bench label=path [label=path ...]\n";
        return 1;
    }
    try {
        cout << fixed << setprecision(3)
             << "dataset,input_bytes,payload_bytes,payload_ratio_percent,archive_method,compress_ms,decode_ms\n";
        for (int i = 1; i < argc; ++i) {
            const string_view argument(argv[i]);
            const auto split = argument.find('=');
            if (split == string_view::npos || split == 0
                || argument.substr(0, split).find_first_of(",\"\n\r") != string_view::npos) {
                throw runtime_error("Expected a CSV-safe label followed by =path");
            }
            const auto label = argument.substr(0, split);
            const auto source = describeSource(argument.substr(split + 1));
            measure(label, source);
        }
    } catch (const exception& error) {
        cerr << error.what() << '\n';
        return 1;
    }
}
