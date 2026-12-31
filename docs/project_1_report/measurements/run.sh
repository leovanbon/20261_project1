#!/bin/sh
# Run from the project root after building the Release targets.
set -eu
d=build/report/data
r=docs/project_1_report/measurements
python3 tools/benchmark_data.py "$d"
build/report/marc_bench text="$d/text.txt" source=src/core/archive.cpp \
    csv="$d/records.csv" json="$d/records.json" repeated="$d/repeated.bin" \
    random="$d/random.bin" gzip="$d/mixed.gz" > build/report/benchmark.csv
g++ -std=c++20 -O2 -Isrc "$r/stages.cpp" build/report/libmarc_core.a -o build/report/stages
build/report/stages "$d/text.txt" src/core/archive.cpp "$d/records.csv" \
    "$d/records.json" "$d/repeated.bin" "$d/random.bin" "$d/mixed.gz" > build/report/stages.csv
sh "$r/chain.sh" > build/report/chain.csv
