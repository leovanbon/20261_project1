#!/bin/sh
# Run from the project root after building the Release targets.
# Usage: sh chain.sh build/report/silesia.zip
set -eu
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
python3 - "$1" "$work" <<'EOF'
import shutil, sys
from zipfile import ZipFile
z = ZipFile(sys.argv[1])
for name in ("dickens", "samba", "nci", "x-ray"):
    with z.open(name) as src, open(sys.argv[2] + "/" + name, "wb") as dst:
        shutil.copyfileobj(src, dst)
EOF
echo 'limit,file,tokens_bytes,candidate'
for limit in 1 8 64 256; do
    sed "s/maxChainLength = 64;/maxChainLength = $limit;/" src/core/lz77.cpp > "$work/lz77.cpp"
    grep -q "maxChainLength = $limit;" "$work/lz77.cpp"
    g++ -std=c++20 -O2 -Isrc docs/project_1_report/measurements/measure.cpp \
        "$work/lz77.cpp" build/report/libmarc_core.a -o "$work/measure"
    "$work/measure" "$work/dickens" "$work/samba" "$work/nci" "$work/x-ray" > "$work/data.csv"
    awk -F, -v c="$limit" 'BEGIN {OFS=","} NR>1 {t[$1]+=$6; k[$1]+=$10} END {for (f in t) print c,f,t[f],k[f]}' "$work/data.csv"
done
