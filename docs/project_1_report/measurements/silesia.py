"""Validate the Silesia ZIP, then run marc_bench on the uncompressed files."""
from pathlib import Path
from zipfile import ZipFile
import csv
import shutil
import struct
import subprocess
import sys
import tempfile

# Raw sizes from https://sun.aei.polsl.pl/~sdeor/index.php?page=silesia
SIZES = {
    "dickens": 10192446, "mozilla": 51220480, "mr": 9970564,
    "nci": 33553445, "ooffice": 6152192, "osdb": 10085684,
    "reymont": 6627202, "samba": 21606400, "sao": 7251944,
    "webster": 41458703, "xml": 5345280, "x-ray": 8474240,
}

def verify_archive(build: Path, work: Path, rows):
    source, output = work / "input", work / "output"
    output.mkdir()
    archive = work / "full.marc"
    subprocess.run([build / "marc", "-cf", archive, *sorted(source.iterdir())], check=True)
    subprocess.run([build / "marc", "-xf", archive, "-C", output], check=True)
    subprocess.run(["diff", "-qr", source, output], check=True)

    expected = {r["dataset"]: int(r["payload_bytes"]) for r in rows}
    metadata = 10 + sum(19 + len(name.encode()) for name in SIZES)
    if archive.stat().st_size != metadata + sum(expected.values()):
        raise ValueError("Unexpected MARC size")
    blocks = stored = 0
    with archive.open("rb") as src:
        if struct.unpack("<4sHI", src.read(10)) != (b"MARC", 2, len(SIZES)):
            raise ValueError("Unexpected MARC header")
        for _ in SIZES:
            name = src.read(struct.unpack("<H", src.read(2))[0]).decode()
            original, packed, method = struct.unpack("<QQB", src.read(17))
            if (original, packed, method) != (SIZES[name], expected.pop(name), 2):
                raise ValueError(f"Unexpected entry: {name}")
            end = src.tell() + packed
            while src.tell() < end:
                n, size, code = struct.unpack("<IIB", src.read(9))
                if code not in (0, 1) or n != min(original, 1 << 20):
                    raise ValueError(f"Unexpected block in {name}")
                blocks += 1
                stored += code == 0
                original -= n
                src.seek(size, 1)
            if src.tell() != end or original != 0:
                raise ValueError(f"Block sizes do not match in {name}")
    print(f"Verified {len(SIZES)} files, {blocks} blocks ({stored} Store), "
          f"{archive.stat().st_size} archive bytes including {metadata} metadata bytes")


def run(archive: Path):
    build = Path("build/report")
    with tempfile.TemporaryDirectory(dir=build) as temp:
        work = Path(temp)
        source = work / "input"
        source.mkdir()
        with ZipFile(archive) as z:
            if len(z.infolist()) != len(SIZES) or set(z.namelist()) != set(SIZES):
                raise ValueError("Unexpected list of Silesia files")
            for name, size in SIZES.items():
                if z.getinfo(name).file_size != size:
                    raise ValueError(f"Unexpected size for {name}")
                with z.open(name) as src, (source / name).open("wb") as dst:
                    shutil.copyfileobj(src, dst)  # ZipFile also verifies CRC at EOF
        print(f"Validated {len(SIZES)} files, {sum(SIZES.values())} bytes", flush=True)
        inputs = [f"{name}={source / name}" for name in SIZES]
        result = subprocess.run([build/"marc_bench", *inputs], check=True,
                                capture_output=True, text=True)
        rows = list(csv.DictReader(result.stdout.splitlines()))
        if len(rows) != len(SIZES) or {r["dataset"]: int(r["input_bytes"]) for r in rows} != SIZES:
            raise ValueError("Benchmark output does not match the corpus")
        verify_archive(build, work, rows)
        (build/"silesia.csv").write_text(result.stdout)
        print(result.stdout, end="")

if __name__ == "__main__":
    run(Path(sys.argv[1]))
