#!/usr/bin/env python3
"""Generate deterministic fixtures for the archive compression benchmark."""

import csv
import gzip
import json
import random
import sys
from pathlib import Path


def main():
    target = Path(sys.argv[1])
    target.mkdir(parents=True, exist_ok=True)
    rng = random.Random(731)
    paragraph = (
        "The archive keeps an independent payload for every file. "
        "When reading an entry, the decoder starts at that file's offset. "
        "The compression inspector shows how repeated bytes become references.\n"
    )
    (target / "text.txt").write_text(paragraph * 220, encoding="utf-8")
    records = [
        {"station": f"sensor-{i % 12:02d}", "tick": i, "reading": rng.randrange(900, 1200)}
        for i in range(1400)
    ]
    with (target / "records.csv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(records[0]))
        writer.writeheader()
        writer.writerows(records)
    (target / "records.json").write_text(json.dumps(records[:800], indent=2) + "\n", encoding="utf-8")
    (target / "repeated.bin").write_bytes(bytes(range(128)) * 320)
    noise = rng.randbytes(40_960)
    (target / "random.bin").write_bytes(noise)
    mixed = b"".join(noise[i : i + 512] + b"sensor-record\n" * 48 for i in range(0, len(noise), 512))
    (target / "mixed.gz").write_bytes(gzip.compress(mixed, mtime=0))


if __name__ == "__main__":
    main()
