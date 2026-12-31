# Mini Archive Manager

Mini Archive Manager is a C++20 command-line tool for Project 1. It implements one DEFLATE-style compression pipeline from scratch. LZ77 finds repeated sequences with a hash chain, then Huffman codes the serialized tokens. The result uses the project's MARC format and is incompatible with RFC 1951 streams.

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
./build/marc -cf files.marc notes.txt data.csv
./build/marc -tf files.marc
./build/marc -tvf files.marc
mkdir extracted
./build/marc -xf files.marc -C extracted
```

Choose one operation and pass the archive path with `-f` or `--file`. When grouping flags, put `f` last so it consumes the next argument.

- `-c`, `--create` compresses each input independently. Use distinct basenames.
- `-t`, `--list` prints one filename per line. Add `-v` for sizes, compression ratios, savings and methods.
- `-x`, `--extract` extracts into the current directory by default. To select entries, give their archived names, e.g. `./build/marc -xf files.marc -C extracted notes.txt`. Existing files are preserved.
- `-C DIR`, `--directory DIR` sets the base directory for input files or the existing extraction directory. The archive path is relative to the working directory.
- `-T FILE`, `--tokens FILE` writes the serialized LZ77 token stream of one input file to `FILE`. Use it with `--create` and exactly one input file. For files larger than 1 MiB, the first block's token stream is written.
- `-v`, `--verbose` prints filenames to stderr during creation and extraction.

Use `--` before names starting with a dash, e.g. `./build/marc -cf files.marc -- -notes.txt`. Run `./build/marc -h` for help. 



Files larger than 1 MiB are compressed and extracted in independent 1 MiB blocks. The CLI uses bounded working memory per file and keeps metadata for each entry. The archive can contain up to **1 TiB of uncompressed data**, including a single file of that size. The output filesystem needs enough space for the full result.
