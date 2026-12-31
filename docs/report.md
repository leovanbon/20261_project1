# Project 1 Report — Mini Archive Manager

## 1. Introduction

Data compression shrinks information by removing its redundancy. It comes in two flavors: *lossy* compression (JPEG, MP3) discards information the human senses tolerate losing, while *lossless* compression reproduces the original byte-for-byte — the requirement for archives, source code, and documents. This project is about lossless compression.

Two families of lossless techniques dominate:

- **Entropy coding** exploits uneven symbol frequencies. Information theory (Shannon, 1948) ties the information content of a symbol to how rarely it occurs; an optimal code gives frequent symbols shorter codewords. Morse code is a familiar precursor; Huffman coding (Huffman, 1952) is the classic optimal prefix-code construction, and arithmetic coding (1970s–80s) refines it further.
- **Dictionary coding** exploits repeated sequences. Instead of encoding bytes one by one, the encoder replaces a repeated run of data with a reference to an earlier occurrence. The founding work is LZ77 (Lempel & Ziv, 1977), whose sliding window of recent data doubles as the dictionary; its successor LZ78 and the LZW variant build the dictionary explicitly and powered Unix `compress` and GIF.

**DEFLATE**, specified in RFC 1951 and created by Phil Katz for PKZIP in the early 1990s, combines one representative of each family: LZ77 to remove repeated sequences, Huffman coding to compress the result. It became the de facto standard of general-purpose compression — `.zip`, gzip, PNG, and countless protocols rely on it. Its success comes from a balance that has aged well: decent ratio, fast decoding, a tiny memory footprint, and no patent encumbrance.

Later algorithms moved the frontier in both directions: LZ4 and Snappy for raw speed, Brotli and zstd (2016) for better ratios at comparable speed. Yet DEFLATE remains the most widely implemented compression format in the world, and its structure — a greedy LZ77 front end over a Huffman back end — is the standard pedagogical introduction to the field. That makes it a natural target for this project.

**Mini Archive Manager** (`marc`) is a command-line tool written in **C++20** that implements a DEFLATE-style compression pipeline from scratch: **LZ77** finds repeated sequences, then **Huffman coding** encodes the resulting token stream. The output is stored in the project's own archive format — **MARC** — and is not intended to be compatible with RFC 1951 streams (gzip/zlib).

Project goals:

- Understand and implement the two foundational compression algorithms (LZ77, Huffman) by hand, without ready-made libraries.
- Build a complete archiving program: create, list, and extract multi-file archives.
- Guarantee correctness: extraction reproduces every original byte exactly, backed by automated tests.

Main scope and limits:

- Each file is compressed and extracted in independent **1 MiB blocks**; an archive holds at most **1 TiB of uncompressed data**, at most **4,096 entries**, with basenames up to 255 bytes.
- If encoding makes the data larger than the original, the program automatically falls back to **Store** (no compression).
- The format has no checksum, so damage that still forms a valid codec stream can go undetected.

Basic usage:

```sh
./build/marc -cf files.marc notes.txt data.csv   # create an archive
./build/marc -tvf files.marc                     # list with compression ratios
./build/marc -xf files.marc -C extracted         # extract into a directory
```

## 2. Theoretical background

### 2.1. DEFLATE

DEFLATE is the lossless compression format specified in RFC 1951 and used by gzip, zlib and PNG. It is not a single algorithm but a **pipeline of two**: a dictionary scheme that removes repeated byte sequences, followed by an entropy coder that removes statistical redundancy from what remains.

1. **Stage 1 — LZ77**: replaces repeated byte sequences with (distance, length) references, removing *positional* redundancy.
2. **Stage 2 — Huffman coding**: encodes the remaining symbols with variable-length prefix codes, giving fewer bits to more frequent symbols and removing *frequency* redundancy.

The two stages complement each other. LZ77 pays off only when data contains long repeated sequences; Huffman pays off on almost any non-uniform byte distribution. Their combination is what makes DEFLATE effective across text, structured data, and binary files.

A DEFLATE stream is a sequence of **blocks**, each decoded independently with its own coding mode:

- **Stored blocks** — copied verbatim; used when data is incompressible.
- **Fixed Huffman blocks** — a pre-agreed code table; cheap to encode, modest compression.
- **Dynamic Huffman blocks** — the code table itself is transmitted in a compact form; best ratio, slightly larger headers.

The encoder may choose a different mode per block and typically splits large inputs so that adaptive decisions can change as data statistics change.

Inside a Huffman block, RFC 1951 maintains **two code trees**: one over the literal/length alphabet (0–285) and one over the distance alphabet (0–29), so that each alphabet can be tuned independently. Both trees are transmitted as canonical code lengths rather than as explicit trees.

This project keeps the same overall pipeline but simplifies the second stage: a single Huffman tree over a serialized LZ77 token stream, with the frequency table transmitted directly (see Section 3). The core DEFLATE structure — dictionary coding followed by entropy coding — is preserved, while the format stays small enough to implement and verify from scratch.

### 2.2. LZ77

LZ77 exploits the fact that nearby regions of most real data repeat. The encoder keeps a **sliding window** of already-emitted bytes and scans the input left to right. At each position it looks for the longest match within the window:

- If a match of sufficient length exists, it emits a **(distance, length) pair**: distance is how far back the match starts, length is how many bytes it covers.
- Otherwise, it emits a **literal**: the current byte as-is.

On decode, the decompressor only needs the window it has already rebuilt: a match is replayed by copying `length` bytes starting `distance` bytes back. This makes decoding extremely cheap.

Typical parameter choices — and the ones used here — are a 32 KiB window (distances fit in 15 bits) and match lengths of 3–258 bytes (fitting in a byte after subtracting the 3-byte minimum).

**Overlapping matches.** The match source is read *as it is being written*: the copy in the decoder proceeds byte by byte, so a match whose distance is smaller than its length is legal and well-defined. The classic example is a run of one repeated byte encoded as (distance = 1, length = n): each copied byte immediately becomes the source for the next. Any encoding that cannot express such runs would need a separate run-length scheme; overlapping matches fold that case into the same mechanism.

**The matching problem.** The naive search compares the current position against every in-window position, costing O(n·w) — quadratic in practice for w = 32 KiB. Real encoders speed this up with an index over the window:

- **Hash chains**: hash the first few bytes at each position; all positions with the same hash are linked in a chain from newest to oldest. A search walks the chain, so only positions that actually share a 3-byte prefix are compared, and the search can be cut off after a bounded number of candidates.
- **Binary trees / hash tables**: alternatives used by faster encoders such as zlib; they guarantee better asymptotics at the cost of more complex bookkeeping.

All index schemes share one property: only the *most recent* positions matter in practice, so the search can be truncated (a maximum chain depth) with almost no ratio loss.

**Serializing the tokens.** The token stream — literals and matches interleaved — still needs a compact encoding. LZ77 itself is usually serialized with a flags mechanism: a bit per token says whether the next item is a literal byte or a (distance, length) pair. Grouping, say, 8 tokens per flags byte keeps the flag overhead at 1 bit per token, and fixed-width fields (e.g. 2-byte distances, 1-byte length offsets) make the stream trivially parseable — a job that Huffman coding (Section 2.3) then compresses further.

### 2.3. Huffman coding

Fixed-length codes spend the same number of bits per symbol regardless of how often it occurs. A **variable-length code** assigns shorter codewords to frequent symbols and longer ones to rare symbols, reducing the average length.

The constraint that makes this usable is the **prefix property**: no codeword may be a prefix of another. With it, a decoder can parse the bitstream greedily from left to right without separators and without ambiguity. Morse code fails this property (it needs pauses between letters); Huffman codes satisfy it by construction.

**Optimality.** Huffman's algorithm builds an optimal prefix code for a known symbol distribution: among all prefix codes, the resulting code has the minimum possible total encoded length for those frequencies. The construction:

1. Create one leaf per symbol, weighted by its frequency; insert all leaves into a min-heap.
2. Extract the two lowest-weight nodes, merge them under a new internal node whose weight is their sum, and re-insert it.
3. Repeat until one node remains — the root of the code tree.

Each merge step glues together the two rarest items, which end up deepest in the tree and thus get the longest codes. The per-symbol cost of a leaf is its depth, so the total cost equals the sum of all merge weights — which Huffman's exchange argument shows is minimal. The result needs at most ⌈log₂(1/p)⌉ + 1 bits for a symbol with probability p, within one bit of the entropy lower bound per symbol.

**Building and walking the tree.** The tree is built bottom-up and codes are read off top-down: the path from the root to each leaf is that symbol's codeword. By convention one branch (say left) is bit 0 and the other (right) bit 1; the convention is arbitrary but must match between encoder and decoder.

Two details matter in a real implementation:

- **Determinism.** Equal weights occur constantly (e.g. uniform-random data). The heap comparison must include a deterministic tie-breaker (e.g. node creation order) so both sides build an identical tree.
- **The one-symbol case.** A tree with a single leaf has no edges, hence an empty code. It must be handled explicitly — typically by reserving one bit per symbol — or the decoder cannot even advance its bit position.

**Serializing the tree.** The decoder must know the code. Two standard options:

- **Transmit the code lengths** of all symbols in canonical order; the decoder derives the codes from the lengths (this is what DEFLATE does).
- **Transmit the raw frequencies** (or the tree itself); the decoder rebuilds the tree with the same deterministic algorithm. Slightly more bytes, but far simpler to implement correctly.

After the code, the payload is a bitstream: symbols' codewords are concatenated and packed into bytes, with the last byte padded to a byte boundary. The decoder rebuilds the tree and walks it bit by bit; as an integrity measure it can also check that the number of decoded symbols matches the stated total and that padding bits are zero.

## 3. Algorithm implementation

This section is about how the pieces above are assembled in this project. The codec lives in four files; the archive layer and CLI build on top.

### 3.1. Source layout

| File | Role |
| --- | --- |
| `src/core/compression.hpp/.cpp` | Codec constants, the `Method` enum, `deflateEncode()`, `decode()`, `compress()` (Store fallback) |
| `src/core/lz77.cpp` | `lzEncode()` / `lzDecode()` — hash chain, token serialization |
| `src/core/huffman.cpp` | `appendHuffman()` / `huffmanEncode()` / `huffmanDecode()` — frequency table, tree, bitstream |
| `src/core/binary.hpp` | `Byte`/`Bytes`/`ByteView`, little-endian read/write helpers |
| `src/core/archive.cpp` | The MARC format: create, list, extract, staged files |
| `src/main.cpp` | CLI built on `getopt_long` (flag and positional syntaxes) |

The exact parameters live in `compression.hpp`:

```cpp
inline constexpr std::size_t maxFileSize = 1024 * 1024 * 1024; // per-codec limit
inline constexpr std::size_t windowSize  = 32768;              // 15-bit distances
inline constexpr std::size_t minMatch    = 3;
inline constexpr std::size_t maxMatch    = 258;                // length - 3 fits a byte
```

### 3.2. The pipeline: `deflateEncode()`

`deflateEncode()` is four lines — the whole DEFLATE-style pipeline is just composition:

```cpp
Bytes deflateEncode(ByteView input) {
    const auto tokens = lzEncode(input);          // stage 1: LZ77
    Bytes payload;
    appendLittle(payload, static_cast<uint32_t>(tokens.size()));
    appendHuffman(payload, tokens);               // stage 2: Huffman
    return payload;
}
```

The token count is written because Huffman decoding needs to know where the token stream ends, and LZ77 decoding needs the original file size (kept in the MARC entry header).

Decoding in `decode()` (`compression.cpp`) reverses the flow and validates at every seam:

```cpp
case Method::deflate: {
    const auto size = takeLittle<uint32_t>(payload);
    // Each token uses at most one byte per decoded byte, plus the group flags.
    if (size > originalSize + (originalSize + 7) / 8)
        throw runtime_error("Invalid DEFLATE-style token stream size");
    return lzDecode(huffmanDecode(payload, size), originalSize);
}
```

The `size` bound is a real invariant, not a guess: the LZ77 encoder emits at most one byte per input byte (literals) plus ⅛ for flags, so a larger claimed stream is corrupted input and is rejected before any decoding work happens.

### 3.3. LZ77 in `lz77.cpp`

**Matching state.** Two arrays implement the hash chain, with memory proportional to the window:

- `head[32768]` — the most recent position per bucket;
- `previous[32768]` — the chain predecessor, indexed by `position % windowSize`, so old entries are reused as the window slides (a ring buffer).

The hash over the first three bytes:

```cpp
size_t hashAt(ByteView input, size_t position) {
    return ((input[position] * 251u + input[position + 1]) * 251u + input[position + 2])
           % bucketCount;   // bucketCount = 32768
}
```

**The search.** Per position, the encoder walks the chain for at most `maxChainLength = 64` candidates, newest first, stopping early when it reaches the window boundary (`candidate == first`) or a maximal match (`length == available`):

```cpp
for (size_t visited = 0; candidate != noPosition && candidate >= first && visited < maxChainLength;
     ++visited) {
    size_t length = 0;
    // Reading through the current position allows self-overlapping matches.
    while (length < available && input[candidate + length] == input[position + length])
        ++length;
    if (length >= minMatch && length > best.length)
        best = {0, static_cast<uint16_t>(position - candidate), static_cast<uint16_t>(length)};
    ...
    candidate = previous[candidate % windowSize];
}
```

The tie-break is implicit in the traversal: candidates arrive newest first and the best is only replaced on a strictly longer match, so equal-length matches keep the **nearest** source — which also minimizes distance bits downstream.

**Overlap handling** is the `input[candidate + length]` read above: `candidate + length` may run past `position`, comparing bytes the encoder has not yet consumed. On the decode side the copy is byte-at-a-time (`output.push_back(output[output.size() - distance])`), so distance 1 with length 200 reproduces a 200-byte run correctly.

**Insertion policy.** After emitting a token at `position`, every position the match covered is inserted into the hash index (`for (i = position; i < next; ...)`) — not just the start position. Without this, matches that span gaps would never be findable later; with it, each byte inside a match is a searchable 3-byte prefix.

**Token serialization.** Up to eight tokens share one flags byte; a literal is one raw byte, a match is `u16 distance` + `u8(length - 3)`:

```cpp
if (tokenIndex == 0) { flagOffset = payload.size(); payload.push_back(0); }
if (best.distance != 0) {
    payload[flagOffset] |= static_cast<Byte>(1u << tokenIndex);
    appendLittle(payload, best.distance);
    payload.push_back(static_cast<Byte>(best.length - minMatch));
} else {
    payload.push_back(input[position]);
}
tokenIndex = (tokenIndex + 1) % 8;
```

The decoder mirrors this and rejects anything structurally impossible: zero distance, distance beyond the window or beyond bytes already output, length beyond the remaining output, non-zero unused flag bits, trailing bytes after the final token. An early size check (`payload.size() < (originalSize + maxMatch - 1) / maxMatch`) catches truncated streams before the loop.

### 3.4. Huffman in `huffman.cpp`

**Frequencies and the table.** A fixed `array<uint32_t, 256>` counts symbols; the table is written as `u16 count` followed by `(symbol, u32 frequency)` pairs — the "raw frequencies" serialization option from Section 2.3, chosen because it lets both sides share one tree-building function. A `static_assert` proves the input bound keeps counts in range:

```cpp
inline constexpr size_t maxHuffmanInput = maxFileSize + (maxFileSize + 7) / 8;
static_assert(maxHuffmanInput <= UINT32_MAX);
```

**Tree construction** is exactly the min-heap algorithm from Section 2.3, with determinism built in:

```cpp
// Order by weight, then by node ID so both encoder and decoder break ties alike.
using Entry = pair<uint32_t, int>;
priority_queue<Entry, vector<Entry>, greater<>> queue;
```

Leaves are created scanning symbols 0…255 in order, so the node ID order is fully determined by the frequency table; equal-weight merges always pop the same node on both sides.

**Code assignment** is a DFS from the root carrying the path as a byte vector; edges are 0 on the left and 1 on the right:

```cpp
void assignCodes(span<const Node> nodes, int index, Bytes& path, Codes& codes) {
    const auto& node = nodes[index];
    if (node.symbol >= 0) {
        codes[node.symbol] = path.empty() ? Bytes{0} : path;   // one-symbol tree
        return;
    }
    path.push_back(0);                    // left edge = 0
    assignCodes(nodes, node.left, path, codes);
    path.back() = 1;                      // right edge = 1 (reuses the last slot)
    assignCodes(nodes, node.right, path, codes);
    path.pop_back();
}
```

The one-symbol special case from Section 2.3 is the `path.empty() ? Bytes{0} : path` line: a lone symbol gets a one-bit code instead of an empty one.

**Bit packing** is MSB-first, with the buffer sized exactly once:

```cpp
uint64_t encodedBits = 0;
for (size_t symbol = 0; symbol < frequencies.size(); ++symbol)
    encodedBits += uint64_t{frequencies[symbol]} * codes[symbol].size();
payload.reserve(payload.size() + (encodedBits + 7) / 8);
...
if (bitCount % 8 == 0) payload.push_back(0);
payload.back() |= bit << (7 - bitCount % 8);
```

**Decoding** (`huffmanDecode`) validates everything the encoder knows:

1. `count ≤ 256` and `count ≤ originalSize`; no duplicate symbols; every frequency non-zero; `total == originalSize` exactly.
2. The tree is rebuilt with the same `buildTree()`, so no code table is ever transmitted.
3. Each symbol is decoded by walking from the root; a copy of the frequency table is decremented per emitted symbol, so a symbol appearing more often than recorded is rejected.
4. The one-symbol stream must decode as all-zero bits; padding bits must be zero; and `(position + 7) / 8` must equal `payload.size()`, so trailing bytes fail.

### 3.5. The MARC archive format

`compress()` decides the method and applies the fallback from Section 1:

```cpp
Compressed compress(ByteView input) {
    auto payload = deflateEncode(input);
    if (payload.size() > input.size())
        return {Method::store, {input.begin(), input.end()}};
    return {Method::deflate, move(payload)};
}
```

**Layout.** Header: magic `MARC`, version `u16` (always 2), file count `u32`. Per entry: name length `u16`, basename bytes, original size `u64`, compressed size `u64`, method `u8`, payload. All integers are little-endian, written field-by-field via the `writeLittle`/`readLittle` templates in `binary.hpp` — no struct padding, so the format is byte-exact on any platform.

| Method | Value | Payload |
| --- | --- | --- |
| Store | 0 | The original bytes |
| DEFLATE-style | 1 | `[u32 token-stream size][Huffman payload]` |
| Blocks | 2 | Sequence of `[u32 original][u32 packed][u8 method][payload]` blocks |

**Block mode.** `createArchive()` (`archive.cpp`) writes every archive as version 2. Files over `blockSize` (1 MiB) are streamed through `forEachSourceBlock()`, which reads exactly one block at a time — this is what bounds working memory at ~1 MiB per file even for a 1 TiB entry:

```cpp
forEachSourceBlock(source, [&](ByteView block) {
    const auto compressed = compress(block);           // per-block method choice
    writeField(out, static_cast<uint32_t>(block.size()));
    writeField(out, static_cast<uint32_t>(compressed.payload.size()));
    packedSize += blockHeaderSize + compressed.payload.size();
    writeField(out, static_cast<Byte>(compressed.method));
    writeBytes(out, compressed.payload);
});
```

Because the entry's compressed size is not known until every block is written, it is written as a placeholder and **patched afterwards** by seeking back (`seekp(sizeOffset)`), keeping the payload a single forward pass while remaining skippable for listing. Extraction mirrors this in `readBlocks()`, which validates each block header (`original` must match the expected remaining size, `method` must be Store or deflate, sizes must satisfy `validatePayload()`) before decoding it.

**Reader-side checks.** `openArchive()` re-validates everything it reads: magic, version (only 2), count ≤ 4096, name length ≤ 255 and name sanity (`validateName()` rejects separators, colons, control characters, `.`/`..`), duplicate names, payload offsets within the file, per-method minimum sizes in `validatePayload()`, and that the archive ends exactly after the last entry. Version 2 archives allow 1 TiB total via the block path.

### 3.6. Atomicity and safety

Both creation and extraction publish files through `StagedFile` (`archive.cpp`): output goes to a uniquely named staging directory (`.marc-stage-<random>`) inside the destination, and `publish()` closes the file and hard-links it to the final name:

```cpp
void publish(const fs::path& destination) {
    out_.close();
    // Publishing with a hard link atomically fails when any destination exists.
    fs::create_hard_link(directory_ / "payload", destination);
}
```

Because hard-link creation fails if the target exists, `publish()` doubles as the exists-check — `requireUnused()` (using `symlink_status`, which also sees dangling links) runs it earlier for a better error message. On any exception the destructor removes the staging directory, so a failed run leaves no partial output; in a multi-file extraction, entries published before a later failure simply stay published.

## 4. Testing & conclusion

### 4.1. Testing

CTest runs two unit suites (`compression_tests.cpp`, `archive_tests.cpp`) and a CLI test (`cli_test.cmake`). Coverage: round trips for every method, Store fallback, overlapping matches, hash-chain behavior, malformed streams and archives, selective extraction, and CLI parsing including `--` and the `-f`-last rule.

### 4.2. Benchmark results

The benchmark (`tools/benchmark.cpp`, fixtures from `tools/benchmark_data.py`) runs three in-memory trials per dataset, verifies every decode byte-exactly, and reports the median; the recorded results (`docs/benchmark-results.csv`):

| Dataset | Original (B) | Packed (B) | Ratio | Method | Encode (ms) | Decode (ms) |
| --- | ---: | ---: | ---: | --- | ---: | ---: |
| text | 42,240 | 542 | 1.28% | DEFLATE-style | 0.244 | 0.081 |
| source (C++) | 11,507 | 5,062 | 43.99% | DEFLATE-style | 0.514 | 0.188 |
| csv | 27,832 | 10,459 | 37.58% | DEFLATE-style | 1.362 | 0.580 |
| json | 58,832 | 7,290 | 12.39% | DEFLATE-style | 0.824 | 0.348 |
| repeated | 40,960 | 929 | 2.27% | DEFLATE-style | 0.193 | 0.063 |
| random | 40,960 | 40,960 | 100% | Store | 1.602 | 0.001 |
| gzip (pre-compressed) | 41,637 | 41,637 | 100% | Store | 1.309 | 0.001 |

The results track the theory from Section 2: highly repetitive text (mostly long matches) compresses best; structured data mixes the two stages; random and already-compressed data fall back to Store exactly as designed.

### 4.3. Conclusion

**Achievements:**

- A complete from-scratch DEFLATE-style pipeline in C++20: LZ77 with a hash chain, two-part Huffman coding, and the matching decoders; every decode reproduces the **exact original bytes**.
- A practical archiving tool: a tar-style CLI (`-c/-t/-x`, `-C`, `-v`), files up to 1 TiB with bounded working memory, selective entry extraction, and atomic publication via hard links.
- Tests cover the main cases: round trips, Store fallback, overlapping matches, the hash chain, malformed data, independent extraction, and the CLI.

**Limitations:**

- **Not gzip/zlib compatible**: it uses the private MARC format, and its token and Huffman layouts differ from RFC 1951.
- **No checksum** (CRC32): damage that still forms a valid codec stream can decode incorrectly without being detected.
- **One Huffman tree for the whole token stream** instead of separate literal/distance trees as in real DEFLATE — simpler, but it gives up some compression ratio, and each block carries a frequency table (up to 256 × 5 bytes) of metadata.
- **No parallel compression**: the independent 1 MiB blocks are currently processed sequentially.

**Future work:**

- Add a CRC32 per entry/block to detect corruption.
- Split literal/distance trees and use canonical Huffman code lengths to shrink metadata and approach real DEFLATE's ratio.
- Compress independent blocks in parallel (multi-threading) to improve throughput on large files.
- Support directory trees and file permissions inside archives.
