# Mini Archive Manager

Mini Archive Manager is a C++20 / Qt Widgets application for HUST Project 1. It creates and extracts local `.marc` archives and replays the LZ77 and Huffman encoders on small samples.

## Build and run

On Arch Linux, install the compiler, CMake, Ninja, and Qt Widgets. Python is used for benchmark fixtures.

```sh
sudo pacman -S --needed gcc cmake ninja qt6-base python
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/mini_archive_manager
```

Set `-DMARC_BUILD_GUI=OFF` to build the core, core tests, and benchmark without Qt. Set `-DBUILD_TESTING=OFF` to skip test targets. The desktop tests run with Qt's offscreen platform.

## Archive workflow

1. Choose **Add Files** and select one or more files. The table shows the queue and original sizes. Files in one archive need distinct basenames.
2. Select **Store**, **Huffman**, **LZ77**, or **LZ77 + Huffman**. LZ77 and the hybrid use Hash Chain. Choose Fast (8 candidates), Normal (64), or Best (256).
3. Choose **Create Archive**. The finished table shows the method actually used for each entry. Compressed sizes include codec metadata. Ratio is compressed payload divided by original size, and space saved is its complement. The status bar reports elapsed time.
4. Choose **Open Archive** to browse an existing `.marc` file. Select one or more rows for **Extract Selected**, or use **Extract All**. Outputs keep their archived basenames. If a destination already exists, choose a different directory or move the existing file.
5. Choose **Inspect** with a row selected to use its first 64 bytes. You can also enter text or load a file sample directly in the inspector. The tabs share the same sample. **Previous**, **Next**, and **Reset** control each replay.

The LZ77 tab shows byte offsets, the window and lookahead as half-open ranges, hash bucket and chain, visited candidates, running counters, and the emitted tokens. It also shows whole-sample counters for both finders. The Huffman tab shows the priority queue, the current forest, the selected nodes and merges, then the final codes and bitstream. Try `ABABABAB` to see a match at distance two and a two-leaf Huffman tree.

## Architecture

- `src/core` implements the format and codecs using the C++ standard library. Archive creation processes one file at a time. The reader checks metadata and seeks past each payload, retaining its offset for direct extraction.
- `src/visualization` collects events from those same encoders and renders the resulting frames. Normal archive operations supply no trace callback.
- `src/gui` connects file dialogs, the archive table, and the inspector to the core. The archive and inspector use the system palette, with selection text adjusted if needed for contrast.

## MARC format version 1

All multibyte integers are unsigned and little-endian. Fields are written individually without struct padding.

| Record | Field | Encoding |
| --- | --- | --- |
| Header | Magic | Four ASCII bytes, `MARC` |
| Header | Version | `u16`, value 1 |
| Header | File count | `u32` |
| Each entry | Filename length | `u16` |
| Each entry | Filename | Basename bytes without a terminator |
| Each entry | Original size | `u64` |
| Each entry | Compressed size | `u64` |
| Each entry | Method | `u8`, Store = 0, Huffman = 1, LZ77 = 2, hybrid = 3 |
| Each entry | Payload | Exactly the compressed size in bytes |

- **Store** writes the original bytes.
- **Huffman** writes a `u16` distinct-symbol count, followed by pairs of one symbol byte and a `u32` frequency. The queue sorts by weight, then node creation order. Leaves are created in increasing symbol order. Edges use 0 on the left and 1 on the right. Bits are packed most-significant first with zero padding in the final byte. A one-symbol stream uses one 0 bit per byte. An empty stream has a zero count.
- **LZ77** uses a 32,768-byte window and match lengths from 3 to 258. Each group of up to eight tokens starts with a flags byte. From its least-significant bit, 0 means a literal byte and 1 means a `u16` distance followed by `u8(length - 3)`. Unused flags are zero. A match may copy bytes produced earlier in the same match. Candidates are checked newest first, and ties retain the nearest match.
- **Hybrid** writes a `u32` LZ77 token stream size followed by a Huffman payload containing that stream. This is a custom DEFLATE-like format.

If a payload expands after codec metadata is included, the archive writes Store for that entry. The format caps each decoded file at 64 MiB, total decoded data at 512 MiB, entry count at 4,096, and basenames at 255 bytes. Filenames containing path separators, colons, or ASCII control characters are rejected. Truncated entries and malformed codec streams fail with an error.

Creation and extraction stage each output in its destination directory and publish it with a hard link. The destination filesystem must support hard links. Publication refuses an existing path, including a symlink. During a multi-file extraction, successfully published files remain if a later payload fails. Version 1 has no checksum, so damage that still forms valid codec data can go undetected.

## Benchmark

```sh
python3 tools/benchmark_data.py build/bench-data
build/marc_bench \
  text=build/bench-data/text.txt \
  source=src/core/archive.cpp \
  csv=build/bench-data/records.csv \
  json=build/bench-data/records.json \
  repeated=build/bench-data/repeated.bin \
  random=build/bench-data/random.bin \
  gzip=build/bench-data/mixed.gz > build/benchmark.csv
```

The benchmark verifies exact bytes for every decode. It reports the median of three in-memory encoding and decoding runs for each codec and finder. `encoded_bytes` includes all codec metadata. `payload_bytes` applies the Store fallback, and `one_entry_marc_bytes` also counts the container header and entry fields. Timings measure the chosen codec, including when the archive would fall back to Store. Python's gzip module only generates the already-compressed test fixture.

The [recorded CSV](docs/benchmark-results.csv) contains 42 configurations measured on Arch Linux with GCC 16.2.1, a Release build, and an Intel Core i7-1355U. The LZ77 rows below compare the same window and match lengths. Hash Chain uses the Normal cap of 64 candidates, and Brute Force can search the whole window.

| Sample | Input B | Encoded B, Hash / Brute | Encode ms, Hash / Brute | Decode ms, Hash / Brute | Candidates, Hash / Brute | Byte comparisons, Hash / Brute |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Plain text | 42,240 | 718 / 718 | 0.584 / 0.395 | 0.112 / 0.106 | 221 / 45,689 | 42,287 / 90,454 |
| C++ source | 11,604 | 4,699 / 4,656 | 0.611 / 47.819 | 0.063 / 0.062 | 14,055 / 8,997,899 | 98,611 / 9,536,394 |
| CSV | 27,832 | 11,548 / 11,352 | 1.814 / 334.689 | 0.122 / 0.174 | 76,028 / 49,519,377 | 538,733 / 53,088,179 |
| JSON | 58,832 | 7,199 / 7,185 | 1.485 / 388.987 | 0.316 / 0.350 | 28,494 / 57,153,460 | 621,544 / 58,696,122 |
| Repetitive binary | 40,960 | 641 / 641 | 0.829 / 0.329 | 0.130 / 0.130 | 159 / 28,480 | 40,832 / 69,153 |
| Random binary | 40,960 | 46,067 / 46,067 | 3.813 / 3,680.062 | 0.290 / 0.143 | 24,513 / 802,461,953 | 24,734 / 805,605,003 |
| Gzip | 41,637 | 46,652 / 46,652 | 4.270 / 3,134.730 | 0.346 / 0.116 | 25,067 / 818,601,882 | 26,161 / 821,811,826 |

Hash Chain greatly reduced search work on the non-repetitive samples. Brute Force was faster on these plain-text and repetitive fixtures, where it often found a maximum-length match early. Searching older candidates gave Brute Force slightly smaller streams on the C++, CSV, and JSON samples. Both LZ77 strategies fell back to Store on the random and gzip fixtures.

## Verification

The core suites cover all codec round trips, Store fallback, overlap, window boundaries, hash collisions, chain limits, malformed data, independent extraction, and output conflicts. The [desktop verification report](docs/ui-verification.md) records the widget interactions and layout checks.
