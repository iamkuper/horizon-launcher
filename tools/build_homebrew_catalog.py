#!/usr/bin/env python3
"""Extract offline title/description metadata from PSVitaAlive's homebrew catalog."""
import json
import re
import sys
from pathlib import Path

if len(sys.argv) != 3:
    raise SystemExit('usage: build_homebrew_catalog.py catalog.json output.tsv')
entries = json.loads(Path(sys.argv[1]).read_text(encoding='utf-8'))
if not isinstance(entries, list):
    raise SystemExit('Expected PSVitaAlive homebrew catalog to be a list')
rows = {}
for item in entries:
    if not isinstance(item, dict):
        continue
    ident = str(item.get('tid') or '').strip().upper()
    title = ' '.join(str(item.get('n') or '').split())
    description = ' '.join(str(item.get('d') or '').split())
    if not re.fullmatch('[A-Z0-9]{9}', ident) or not title:
        continue
    # An ambiguous ID must not silently attach the wrong app's metadata.
    row = (title, description)
    if ident in rows and rows[ident] != row:
        raise SystemExit(f'Conflicting entries for {ident}')
    rows[ident] = row
with Path(sys.argv[2]).open('w', encoding='utf-8', newline='') as out:
    for ident, (title, description) in sorted(rows.items()):
        out.write(f'{ident}\t{title}\t{description}\n')
print(f'{len(rows)} apps; {sum(bool(description) for _, description in rows.values())} with descriptions')
