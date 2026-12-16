#!/usr/bin/env python3
"""Create a Mac preview library from the saved Vita app list and icons."""
from pathlib import Path
import csv
import shutil
import math
import struct

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
LIBRARY = ROOT / "testdata/mac-library"
FONT = ROOT / "assets/fonts/OpenSans.ttf"

APPS = [
    ("VLTR00001", "Balatro", "MG", (42, 22, 66), "cards"),
    ("HKVT12222", "Hollow Knight", "MG", (15, 37, 51), "cavern"),
    ("GTA300000", "Grand Theft Auto III", "MG", (194, 87, 46), "city"),
    ("AZAHARPSV", "Azahar Vita", "MG", (85, 40, 120), "handheld"),
    ("PCSA00004", "Escape Plan", "gd", (35, 79, 107), "stairs"),
    ("NPEF00015", "Theme Hospital", "UG", (60, 115, 102), "cross"),
    ("NPEE00001", "Crash Bandicoot", "ME", (190, 100, 32), "crate"),
    ("VITASHELL", "VitaShell", "MG", (53, 103, 129), "folder"),
]


def make_sfo(path, title, category):
    entries = [(b"TITLE", title.encode("utf-8") + b"\0"),
               (b"CATEGORY", category.encode("ascii") + b"\0")]
    keys = bytearray()
    data = bytearray()
    records = []
    for key, value in entries:
        key_offset = len(keys)
        keys.extend(key + b"\0")
        data_offset = len(data)
        data.extend(value)
        records.append(struct.pack("<HHIII", key_offset, 0x0204, len(value), len(value), data_offset))
    key_table = 20 + 16 * len(records)
    data_table = key_table + len(keys)
    header = struct.pack("<4sIIII", b"\0PSF", 0x00000101, key_table, data_table, len(records))
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(header + b"".join(records) + keys + data)


def wrap(draw, text, font, max_width):
    lines, line = [], ""
    for word in text.split():
        candidate = (line + " " + word).strip()
        if draw.textbbox((0, 0), candidate, font=font)[2] > max_width and line:
            lines.append(line)
            line = word
        else:
            line = candidate
    if line:
        lines.append(line)
    return lines


def make_icon(path, title, base, motif, seed):
    size = 512
    image = Image.new("RGB", (size, size))
    yy, xx = np.mgrid[0:size, 0:size]
    t = yy.astype(np.float32) / (size - 1)
    glow = np.maximum(0.0, 1.0 - np.sqrt(((xx - size * .68) / size) ** 2 + ((yy - size * .3) / size) ** 2))
    factor = .58 + .47 * (1 - t)
    pixels = np.stack([np.clip(c * factor + 34 * glow, 0, 255) for c in base], axis=-1).astype(np.uint8)
    image = Image.fromarray(pixels)
    d = ImageDraw.Draw(image, "RGBA")
    accent = (105 + seed * 13 % 130, 150 + seed * 9 % 100, 205, 190)
    # Original geometric sample art, deliberately not copied from game covers.
    if motif == "cards":
        for i, color in enumerate(((227, 73, 87, 245), (80, 166, 224, 245), (235, 188, 79, 245))):
            x, y = 120 + i * 92, 95 - i * 22
            d.rounded_rectangle((x, y, x + 155, y + 225), 20, fill=color, outline=(255,255,255,200), width=5)
            d.ellipse((x + 48, y + 70, x + 108, y + 130), fill=(255,255,255,205))
    elif motif in ("cavern", "city", "stairs", "handheld"):
        for i in range(9):
            x = (i * 83 + seed * 17) % 600 - 45
            y = 100 + (i * 53) % 220
            r = 22 + (i * 13) % 52
            d.ellipse((x-r, y-r, x+r, y+r), fill=(*accent[:3], 34 + (i % 3) * 18))
        if motif == "city":
            for i, w in enumerate((65, 94, 72, 110, 80, 66)):
                x = 18 + i * 82
                h = 120 + ((i * 47 + seed) % 140)
                d.rectangle((x, 390-h, x+w, 390), fill=(12, 20, 31, 205))
                for wy in range(410-h, 380, 35):
                    for wx in range(x+12, x+w-8, 24):
                        d.rectangle((wx, wy, wx+7, wy+12), fill=(245, 194, 108, 150))
        elif motif == "stairs":
            for i in range(6):
                d.polygon([(35+i*52, 390-i*42), (300+i*33, 390-i*42), (300+i*33, 425-i*42), (35+i*52, 425-i*42)], fill=(220,235,245,90))
        elif motif == "handheld":
            d.rounded_rectangle((155, 95, 365, 360), 35, fill=(22, 16, 36, 230), outline=(226,214,255,210), width=8)
            d.rounded_rectangle((180, 125, 340, 285), 12, fill=(121, 88, 188, 220))
            d.ellipse((205, 310, 242, 347), fill=(226,214,255,235))
            d.ellipse((284, 310, 321, 347), fill=(226,214,255,235))
        else:
            d.ellipse((190, 120, 322, 252), fill=(220,235,245,230))
            d.polygon([(210,145),(180,84),(243,119)], fill=(220,235,245,230))
            d.polygon([(285,145),(335,84),(307,176)], fill=(220,235,245,230))
            d.ellipse((225, 168, 239, 186), fill=(20,32,45,255))
            d.ellipse((274, 168, 288, 186), fill=(20,32,45,255))
    elif motif == "cross":
        d.rounded_rectangle((92, 105, 420, 395), 28, fill=(235, 232, 209, 230))
        d.rectangle((220, 145, 292, 355), fill=(189, 70, 79, 255))
        d.rectangle((150, 215, 362, 287), fill=(189, 70, 79, 255))
        for i in range(5): d.line((110, 130+i*52, 398, 130+i*52), fill=(60,90,87,90), width=4)
    elif motif == "crate":
        d.rounded_rectangle((110, 100, 402, 392), 22, fill=(205, 109, 35, 245), outline=(255,219,138,255), width=12)
        d.line((130,120,380,370), fill=(255,219,138,200), width=18)
        d.line((380,120,130,370), fill=(255,219,138,200), width=18)
        d.ellipse((212, 190, 300, 278), fill=(238, 179, 87, 255), outline=(100,49,25,255), width=8)
    elif motif == "folder":
        d.rounded_rectangle((78, 152, 432, 372), 22, fill=(226, 191, 111, 245))
        d.rounded_rectangle((95, 112, 260, 186), 18, fill=(240, 207, 132, 255))
        for i in range(4): d.line((122, 220+i*36, 388, 220+i*36), fill=(92, 108, 120, 175), width=8)
    # Subtle frame and title band keep the icon legible at Vita's small card size.
    d.rounded_rectangle((10, 10, size-11, size-11), 30, outline=(255,255,255,90), width=3)
    d.rectangle((0, 365, size, size), fill=(7, 12, 20, 184))
    title_font = ImageFont.truetype(FONT, 40)
    lines = wrap(d, title.upper(), title_font, 450)[:2]
    y = 390 if len(lines) == 2 else 410
    for line in lines:
        d.text((32, y), line, font=title_font, fill=(255,255,255,248), stroke_width=1, stroke_fill=(0,0,0,150))
        y += 52
    d.text((34, 480, ), "HORIZON  /  DEMO ART", font=ImageFont.truetype(FONT, 15), fill=(213,224,235,190))
    path.parent.mkdir(parents=True, exist_ok=True)
    image.save(path, "PNG", optimize=True)


def main():
    manifest = ROOT / "testdata/vita-installed-apps.tsv"
    if manifest.exists():
        apps = []
        with manifest.open(encoding="utf-8", newline="") as f:
            for row in csv.reader(f, delimiter="\t"):
                if len(row) < 3 or row[0] == "VER":
                    continue
                title_id, title, category = row[:3]
                seed = sum(title_id.encode("ascii", "ignore"))
                base = ((38 + seed % 90), (45 + (seed * 3) % 95), (68 + (seed * 7) % 125))
                motif = ("cards", "cavern", "city", "handheld", "stairs", "crate", "cross", "folder")[seed % 8]
                apps.append((title_id, title, category, base, motif))
    else:
        apps = APPS
    using_vita_manifest = manifest.exists()
    if LIBRARY.exists():
        shutil.rmtree(LIBRARY)
    real_icons = ROOT / "testdata/vita-icons"
    copied = 0
    for index, (title_id, title, category, base, motif) in enumerate(apps):
        app = LIBRARY / title_id
        make_sfo(app / "sce_sys/param.sfo", title, category)
        icon = real_icons / title_id / "icon0.png"
        if icon.exists():
            shutil.copyfile(icon, app / "sce_sys/icon0.png")
            copied += 1
        elif not using_vita_manifest:
            make_icon(app / "sce_sys/icon0.png", title, base, motif, index + 1)
    print(f"Created {len(apps)} sample apps under {LIBRARY}; copied {copied} real Vita icons; missing icons use launcher fallback cards")


if __name__ == "__main__":
    main()
