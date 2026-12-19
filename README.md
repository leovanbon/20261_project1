# Mini Archive Manager

Mini Archive Manager is a C++20 / Qt Widgets application for HUST Project 1. It implements one DEFLATE-style compression pipeline from scratch. LZ77 finds repeated sequences with a hash chain, then Huffman codes the serialized tokens. The result uses the project's MARC format and is incompatible with RFC 1951 streams.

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
2. Choose **Create Archive**. The app compresses each file independently and stores the original bytes if the compressed payload grows. The table shows the resulting sizes and method. The status bar reports elapsed time.
3. Choose **Open Archive** to browse an existing `.marc` file. Select rows for **Extract Selected**, or use **Extract All**. Outputs keep their archived basenames. If a destination exists, choose another directory or move the existing file.
4. Choose **Inspect** to replay the pipeline on the first 64 bytes of the selected file. You can also enter text or load a file sample directly. **Previous**, **Next**, and **Reset** control the steps in each stage.

Try `ABABABAB` in the inspector. The **LZ77 tokens** tab emits two literals and a match at distance 2 with length 6. The **Huffman coding** tab takes the six resulting bytes `04 41 42 02 00 03` as its input. Follow the queue and tree merges to see the final codes and bitstream. An archive uses Store for this short input because the codec metadata outweighs the savings.

## Architecture

- `src/core` implements the pipeline and archive format using the C++ standard library. The reader keeps each entry's payload offset for direct extraction.
- `src/visualization` collects events from the same pipeline used to write archives. Normal archive creation runs without tracing.
- `src/gui` connects file dialogs, the archive table, and the inspector to the core.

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

The benchmark checks exact bytes on every decode and reports the median of three in-memory runs. Payload size includes codec metadata and accounts for Store fallback. Decode time measures the stored method. Python's gzip module generates the already-compressed fixture. [Recorded results](docs/benchmark-results.csv)

## Verification

The core suites cover pipeline round trips, Store fallback, overlapping matches, the hash chain, malformed data, compatibility, and independent extraction. The desktop test verifies the LZ77 bytes reach the Huffman stage. [Desktop verification](docs/ui-verification.md)
