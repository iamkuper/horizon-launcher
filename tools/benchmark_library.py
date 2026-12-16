"""Создает временную библиотеку SFO и запускает замер сканирования."""

from pathlib import Path
import struct
import subprocess
import sys
import tempfile


def make_sfo(values):
    keys = bytearray()
    data = bytearray()
    entries = []
    for key, value in values.items():
        key_offset = len(keys)
        keys.extend(key.encode() + b"\0")
        data_offset = len(data)
        encoded = value.encode() + b"\0"
        data.extend(encoded)
        while len(data) % 4:
            data.append(0)
        entries.append(struct.pack("<HHIII", key_offset, 0x0204, len(encoded),
                                   len(encoded), data_offset))
    keys_start = 20 + 16 * len(entries)
    header = struct.pack("<IIIII", 0x46535000, 0x101, keys_start,
                         keys_start + len(keys), len(entries))
    return header + b"".join(entries) + keys + data


def main():
    if len(sys.argv) != 2:
        raise SystemExit("Usage: benchmark_library.py /path/to/benchmark_library")
    with tempfile.TemporaryDirectory(prefix="horizon-library-") as temporary:
        root = Path(temporary)
        catalog, alive = [], []
        for index in range(1500):
            title_id = f"TEST{index:05d}"
            title = f"Game {1500 - index:04d}"
            directory = root / "app" / title_id / "sce_sys"
            directory.mkdir(parents=True)
            values = {"TITLE": title, "TITLE_ID": title_id,
                      "CATEGORY": "gd", "APP_VER": "01.00"}
            (directory / "param.sfo").write_bytes(make_sfo(values))
            catalog.append(f"{title_id}\t{title}\tDescription {index}\n")
            alive.append(f"{title_id}\tVITA\t{title}\tDescription {index}\tОписание {index}\t\t01.00\n")
        (root / "catalog.tsv").write_text("".join(catalog), encoding="utf-8")
        (root / "alive.tsv").write_text("".join(alive), encoding="utf-8")
        subprocess.run([str(Path(sys.argv[1]).resolve()), str(root)], check=True)


if __name__ == "__main__":
    main()
