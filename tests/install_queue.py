#!/usr/bin/env python3
"""Builds tests/install_queue.cpp with sanitizers and runs it in a temporary directory."""
from pathlib import Path
import struct
import subprocess
import tempfile
import zipfile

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
    for i in range(400):
        archive(tmp / f'zero{i}.zip', [('zero.bin', bytes(100000 + i * 977))])
    raise SystemExit(subprocess.run([str(tmp / 'test')], cwd=tmp, timeout=120).returncode)
