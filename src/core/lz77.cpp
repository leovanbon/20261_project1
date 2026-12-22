#include "core/binary.hpp"

#include <algorithm>
using namespace std;

namespace marc {
namespace {

constexpr size_t BUCKETS = 32768, MAX_CHAIN = 64, NONE = (size_t)-1;

size_t hashAt(ByteView s, size_t p)
{
    return ((s[p] * 251u + s[p + 1]) * 251u + s[p + 2]) % BUCKETS;
}

} // namespace

Bytes lzEncode(ByteView in, const LzTrace& trace)
{
    if (in.size() > maxFileSize) throw runtime_error("LZ77 input exceeds the size limit");
    size_t n = in.size();
    vector<size_t> head, prev;
    if (n >= minMatch) {
        head.assign(BUCKETS, NONE);
        prev.assign(windowSize, NONE);
    }
    MatchStats st{};
    Bytes out;
    size_t flag = 0;
    unsigned bit = 0;

    for (size_t p = 0; p < n;) {
        size_t avail = min(maxMatch, n - p);
        size_t first = p > windowSize ? p - windowSize : 0;
        optional<size_t> bucket;
        size_t cand = NONE;
        if (avail >= minMatch) {
            bucket = hashAt(in, p);
            cand = head[*bucket];
        }

        Token best{};
        if (trace) {
            vector<size_t> chain;
            for (size_t c = cand; c != NONE && c >= first; c = prev[c % windowSize]) {
                chain.push_back(c);
            }
            trace({LzEvent::Kind::search, p, bucket, {}, 0, best, {}, st, chain, {}});
        }

        for (size_t k = 0; cand != NONE && cand >= first && k < MAX_CHAIN; ++k) {
            size_t len = 0;
            while (len < avail && in[cand + len] == in[p + len]) ++len;
            if (len >= minMatch && len > best.length) {
                best = {0, (uint16_t)(p - cand), (uint16_t)len};
            }
            if (trace) {
                ++st.candidates;
                st.comparisons += len + (len < avail);
                trace({LzEvent::Kind::candidate, p, bucket, cand, len, best, {}, st, {}, {}});
            }
            if (len == avail || cand == first) break;
            cand = prev[cand % windowSize];
        }

        if (bit == 0) {
            flag = out.size();
            out.push_back(0);
        }
        Token tok = best;
        if (best.distance) {
            out[flag] |= Byte(1u << bit);
            appendLittle(out, best.distance);
            out.push_back(Byte(best.length - minMatch));
        } else {
            tok.literal = in[p];
            out.push_back(tok.literal);
        }
        bit = (bit + 1) % 8;
        if (trace) trace({LzEvent::Kind::token, p, bucket, {}, 0, best, tok, st, {}, {}});

        size_t next = p + max<size_t>(1, best.length);
        for (size_t i = p; i < next && n - i >= minMatch; ++i) {
            size_t h = hashAt(in, i);
            prev[i % windowSize] = head[h];
            head[h] = i;
        }
        p = next;
    }

    if (trace) trace({LzEvent::Kind::finish, n, {}, {}, 0, {}, {}, st, {}, out});
    return out;
}

Bytes lzDecode(ByteView in, size_t originalSize)
{
    if (originalSize > maxFileSize) throw runtime_error("LZ77 output exceeds the size limit");
    if (in.size() < (originalSize + maxMatch - 1) / maxMatch) {
        throw runtime_error("LZ77 data is too short for the output size");
    }
    Bytes out;
    out.reserve(originalSize);
    while (out.size() < originalSize) {
        Byte flags = takeByte(in);
        unsigned k = 0;
        for (; k < 8 && out.size() < originalSize; ++k) {
            if (!(flags & (1u << k))) {
                out.push_back(takeByte(in));
                continue;
            }
            auto dist = takeLittle<uint16_t>(in);
            auto len = takeByte(in) + minMatch;
            if (!dist || dist > windowSize || dist > out.size()
                || len > originalSize - out.size()) {
                throw runtime_error("Invalid LZ77 match");
            }
            for (size_t i = 0; i < len; ++i) {
                Byte b = out[out.size() - dist];
                out.push_back(b);
            }
        }
        if (flags >> k) throw runtime_error("Nonzero flags after the final LZ77 token");
    }
    if (!in.empty()) throw runtime_error("Trailing LZ77 data");
    return out;
}

} // namespace marc
