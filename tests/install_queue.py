#!/usr/bin/env python3
"""Builds tests/install_queue.cpp with sanitizers and runs it in a temporary directory."""
from pathlib import Path
import struct
import subprocess
import tempfile
import zipfile
import zlib

root = Path(__file__).resolve().parents[1]
sdl = root.parent / 'prototype/third_party/sdl2'


def archive(path, entries, method=zipfile.ZIP_DEFLATED):
    with zipfile.ZipFile(path, 'w', method) as z:
        for name, data in entries:
            z.writestr(name, data)


def sfo(**fields):
    index, keys, values = b'', b'', b''
    for key, value in fields.items():
        data = value.encode() + b'\0'
        index += struct.pack('<HHIII', len(keys), 0x0204, len(data), len(data), len(values))
        keys += key.encode() + b'\0'
        values += data
    start = 20 + len(index)
    return struct.pack('<IIIII', 0x46535000, 0x101, start, start + len(keys),
                       len(fields)) + index + keys + values


def huge_archive(path):
    """Writes a sparse archive whose last entry starts beyond 4 GiB."""
    size, body = 4500 << 20, b'beyond'
    local = lambda name, n: struct.pack('<IHHHHHIIIHH', 0x04034b50, 45, 0, 0, 0, 0, 0, n, n,
                                        len(name), 0) + name
    central = lambda name, crc, n, at: struct.pack(
        '<IHHHHHHIIIHHHHHII', 0x02014b50, 45, 45, 0, 0, 0, 0, crc, 0xffffffff, 0xffffffff,
        len(name), 28, 0, 0, 0, 0, 0xffffffff) + name + struct.pack('<HHQQQ', 1, 24, n, n, at)
    with open(path, 'wb') as f:
        f.write(local(b'hole.bin', 0xffffffff))
        f.seek(size, 1)
        second = f.tell()
        f.write(local(b'last.bin', len(body)) + body)
        start = f.tell()
        f.write(central(b'hole.bin', 0, size, 0) +
                central(b'last.bin', zlib.crc32(body), len(body), second))
        end = f.tell()
        f.write(struct.pack('<IQHHIIQQQQ', 0x06064b50, 44, 45, 45, 0, 0, 2, 2, end - start, start))
        f.write(struct.pack('<IIQI', 0x07064b50, 0, end, 1))
        f.write(struct.pack('<IHHHHIIH', 0x06054b50, 0, 0, 2, 2, 0xffffffff, 0xffffffff, 0))


with tempfile.TemporaryDirectory(prefix='horizon-queue-') as tmp:
    tmp = Path(tmp)
    libs = subprocess.run([str(sdl / 'bin/sdl2-config'), '--static-libs'], check=True, text=True,
                          capture_output=True).stdout.split()
    subprocess.run(['clang++', '-std=c++17', '-O1', '-g', '-w', '-fsanitize=address,undefined',
                    f'-I{sdl}/include/SDL2', str(root / 'tests/install_queue.cpp'), '-o',
                    str(tmp / 'test'), *libs, '-framework', 'OpenGL', '-lz'], check=True)
    archive(tmp / 'good.zip', [('eboot.bin', 'root')])
    archive(tmp / 'self.zip', [('sce_sys/param.sfo', sfo(TITLE_ID='VLCH00001'))])
    archive(tmp / 'updater.zip', [('eboot.bin', 'x'), ('sce_sys/param.sfo', sfo(
        TITLE_ID='HZNUPDT01', APP_VER='00.87'))])
    archive(tmp / 'nested.zip', [('data/eboot.bin', 'nested'), ('old_eboot.bin', 'prefix'),
                                 ('eboot.bin', 'root')])
    archive(tmp / 'escape.zip', [('../escaped.txt', 'x')])
    archive(tmp / 'corrupt.zip', [('eboot.bin', 'original')], zipfile.ZIP_STORED)
    data = (tmp / 'corrupt.zip').read_bytes()
    (tmp / 'corrupt.zip').write_bytes(data.replace(b'original', b'0riginal'))
    # Тот же архив, но все размеры и смещения записаны в полях ZIP64.
    limit, zipfile.ZIP64_LIMIT = zipfile.ZIP64_LIMIT, 1
    archive(tmp / 'zip64.zip', [('a.bin', bytes(300000)), ('dir/b.bin', 'second')])
    zipfile.ZIP64_LIMIT = limit
    huge_archive(tmp / 'huge.zip')
    for i in range(400):
        archive(tmp / f'zero{i}.zip', [('zero.bin', bytes(100000 + i * 977))])
    raise SystemExit(subprocess.run([str(tmp / 'test')], cwd=tmp, timeout=120).returncode)
