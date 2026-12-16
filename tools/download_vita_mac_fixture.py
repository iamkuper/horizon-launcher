#!/usr/bin/env python3
"""Download app icons listed in the Vita launcher cache for Mac UI previews."""
import argparse
import csv
import time
from ftplib import FTP, all_errors
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def connect(host, port):
    ftp = FTP()
    ftp.connect(host, port, timeout=10)
    ftp.set_pasv(True)
    return ftp


def connect_wait(host, port):
    for attempt in range(60):
        try:
            ftp = connect(host, port)
            ftp.voidcmd("NOOP")
            return ftp
        except all_errors:
            try:
                ftp.close()
            except Exception:
                pass
            if attempt == 59:
                raise
            time.sleep(1)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--host", default="192.168.0.105")
    p.add_argument("--port", type=int, default=1337)
    p.add_argument("--manifest", default="testdata/vita-installed-apps.tsv")
    p.add_argument("--output", default="testdata/vita-icons")
    a = p.parse_args()
    manifest = Path(a.manifest)
    rows = []
    with manifest.open(encoding="utf-8", newline="") as f:
        for row in csv.reader(f, delimiter="\t"):
            if len(row) >= 3 and row[0] != "VER":
                rows.append(row)

    ftp = connect_wait(a.host, a.port)
    output = Path(a.output)
    output.mkdir(parents=True, exist_ok=True)
    downloaded, missing = [], []
    for i, row in enumerate(rows, 1):
        title_id = row[0]
        path = output / title_id / "icon0.png"
        path.parent.mkdir(parents=True, exist_ok=True)
        if path.exists() and path.stat().st_size >= 64:
            downloaded.append(title_id)
            print(f"{i}/{len(rows)} {title_id}: already saved", flush=True)
            continue
        try:
            ftp.cwd("/")
            for component in ("ux0:", "app", title_id, "sce_sys"):
                ftp.cwd(component)
            with path.open("wb") as f:
                ftp.retrbinary("RETR icon0.png", f.write)
            if path.stat().st_size < 64:
                path.unlink(missing_ok=True)
                missing.append(title_id)
            else:
                downloaded.append(title_id)
        except all_errors:
            path.unlink(missing_ok=True)
            missing.append(title_id)
            try:
                ftp.close()
            except Exception:
                pass
            if i < len(rows):
                try:
                    ftp = connect_wait(a.host, a.port)
                except all_errors:
                    print(f"FTP stopped after {i - 1} entries; enable it again to resume.")
                    break
        print(f"{i}/{len(rows)} {title_id}: {'icon' if title_id in downloaded else 'missing'}", flush=True)
    try:
        ftp.quit()
    except Exception:
        ftp.close()
    print(f"Downloaded {len(downloaded)} icons; {len(missing)} unavailable; output: {output}")


if __name__ == "__main__":
    main()
