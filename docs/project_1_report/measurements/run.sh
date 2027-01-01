#!/bin/sh
# Run from the project root after building the Release targets.
# Usage: sh run.sh build/report/silesia.zip
set -eu
r=docs/project_1_report/measurements
python3 "$r/silesia.py" "$1"
sh "$r/chain.sh" "$1" > build/report/chain.csv
