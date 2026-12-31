#!/bin/sh
# Run from the project root after generating build/report/data.
set -eu
work=$(mktemp -d)
d=build/report/data
echo 'limit,file,literals,matches,tokens_bytes,candidate'
for limit in 1 8 64 256; do
    sed "s/maxChainLength = 64;/maxChainLength = $limit;/" src/core/lz77.cpp > "$work/lz77.cpp"
    grep -q "maxChainLength = $limit;" "$work/lz77.cpp"
    g++ -std=c++20 -O2 -Isrc docs/project_1_report/measurements/stages.cpp \
        "$work/lz77.cpp" build/report/libmarc_core.a -o "$work/measure"
    "$work/measure" src/core/archive.cpp "$d/records.csv" "$d/records.json" \
        "$d/text.txt" "$d/random.bin" > "$work/data.csv"
    awk -F, -v c="$limit" 'BEGIN {OFS=","} NR>1 {print c,$1,$4,$5,$6,$10}' "$work/data.csv"
done
