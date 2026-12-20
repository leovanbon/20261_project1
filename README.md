# Mini Archive Manager

Mini Archive Manager is a C++20 command-line tool for HUST Project 1. It implements one DEFLATE-style compression pipeline from scratch. LZ77 finds repeated sequences with a hash chain, then Huffman codes the serialized tokens. The result uses the project's MARC format and is incompatible with RFC 1951 streams.

## Build and run

```sh
sudo pacman -S --needed gcc cmake ninja
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/marc --help
```

## Commands

```sh
./build/marc create files.marc notes.txt data.csv
./build/marc list files.marc
mkdir extracted
./build/marc extract files.marc extracted
./build/marc inspect --text ABABABAB
```

- `create ARCHIVE FILE...` compresses each input independently and reports elapsed time. Use a distinct basename for each file.
- `list ARCHIVE` shows original size, packed size, compression ratio, space saved, and the method used for each file. Packed sizes include codec metadata.
- `extract ARCHIVE DIRECTORY [NAME...]` extracts to an existing directory and reports elapsed time. Provide one or more archived basenames to extract specific entries. Existing files are preserved.
- `inspect FILE` or `inspect --text TEXT` traces the first 64 bytes through both stages.

With `ABABABAB`, LZ77 emits two literals and a match at distance 2 with length 6. The six serialized bytes `04 41 42 02 00 03` become the Huffman input. The trace shows the codes and the final bitstream. An archive uses Store for this short input because the codec metadata outweighs the savings.

## Reading the code

Start at `deflateEncode()` in `src/core/compression.cpp`. It passes the output of `lzEncode()` in `lz77.cpp` to `huffmanEncode()` in `huffman.cpp`. The CLI in `src/main.cpp` calls that same pipeline with trace callbacks for `inspect`. For archive I/O, follow `openArchive()`, `readEntry()`, and `extractEntries()` in `src/core/archive.cpp`.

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
| Each entry | Method | `u8`, Store = 0, legacy Huffman = 1, legacy LZ77 = 2, DEFLATE-style = 3 |
| Each entry | Payload | Exactly the compressed size in bytes |

- **Store** writes the original bytes.
- **Huffman** writes a `u16` distinct-symbol count, followed by pairs of one symbol byte and a `u32` frequency. The queue sorts by weight, then node creation order. Leaves are created in increasing symbol order. Edges use 0 on the left and 1 on the right. Bits are packed most-significant first with zero padding in the final byte. A one-symbol stream uses one 0 bit per byte. An empty stream has a zero count.
- **LZ77** uses a 32,768-byte window and match lengths from 3 to 258. A three-byte hash chain checks up to 64 candidates, newest first. Ties retain the nearest match. Each group of up to eight tokens starts with a flags byte. From its least-significant bit, 0 means a literal byte and 1 means a `u16` distance followed by `u8(length - 3)`. Unused flags are zero. A match may copy bytes produced earlier in the same match.
- **DEFLATE-style** writes a `u32` LZ77 token stream size followed by a Huffman payload containing that stream.

New archives write method 3, or method 0 if the payload grows after metadata is counted. The reader also accepts earlier archives with methods 1 and 2. The format caps each decoded file at 64 MiB, total decoded data at 512 MiB, entry count at 4,096, and basenames at 255 bytes. Filenames containing path separators, colons, or ASCII control characters are rejected. Truncated entries and malformed codec streams fail with an error.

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

The fixture generator requires Python 3. The benchmark checks exact bytes on every decode and reports the median of three in-memory runs. Payload size includes codec metadata and accounts for Store fallback. Decode time measures the stored method. [Recorded results](docs/benchmark-results.csv)

## Verification

The tests cover round trips, Store fallback, overlapping matches, the hash chain, malformed data, compatibility, independent extraction, and the CLI trace.
