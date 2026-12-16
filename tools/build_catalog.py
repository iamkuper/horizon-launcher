#!/usr/bin/env python3
"""Build the offline catalogue from the VitaDB SQL dump and Wikidata query JSON."""
import csv
import json
import re
import sqlite3
import sys
import unicodedata
from collections import defaultdict
from pathlib import Path

if len(sys.argv) != 4:
    raise SystemExit('usage: build_catalog.py VitaDB.sql wikidata.json output.tsv')
connection = sqlite3.connect(':memory:')
connection.executescript(Path(sys.argv[1]).read_text(encoding='utf-8'))
rows = connection.execute("""SELECT TITLE_ID, NAME, CATEGORY FROM Apps
    WHERE CATEGORY IN (1,2,3,4) AND TITLE_ID LIKE 'PC%' AND NAME IS NOT NULL""")

def normalize(name):
    name = unicodedata.normalize('NFKC', name).casefold()
    name = name.replace('®', '').replace('™', '').replace('©', '')
    name = re.sub(r'\b(full game|full version|digital edition)\s*$', '', name).strip()
    return ''.join(c for c in name if c.isalnum())

entries = defaultdict(list)
for title_id, name, category in rows:
    if re.fullmatch(r'PC[A-Z]{2}\d{5}', title_id) and name.strip():
        entries[title_id].append((name.strip(), category))
wiki = defaultdict(dict)
for item in json.loads(Path(sys.argv[2]).read_text(encoding='utf-8'))['results']['bindings']:
    label = item.get('label', {}).get('value', '')
    description = item.get('ru', item.get('en', {})).get('value', '')
    qid = item['item']['value'].rsplit('/', 1)[-1]
    if label and description:
        wiki[normalize(label)][qid] = (label, description, qid)
count = 0
with Path(sys.argv[3]).open('w', encoding='utf-8', newline='') as out:
    writer = csv.writer(out, delimiter='\t', lineterminator='\n')
    for title_id, values in sorted(entries.items()):
        # Prefer full game entries and names without store suffixes.
        values.sort(key=lambda v: (v[1] != 1, bool(re.search(r'\b(full game|full version|digital edition)\s*$', v[0], re.I)), len(v[0]), v[0]))
        name = values[0][0]
        candidates = {}
        for candidate, _ in values:
            candidates.update(wiki.get(normalize(candidate), {}))
        description = qid = ''
        if len(candidates) == 1:
            _, description, qid = next(iter(candidates.values()))
            count += 1
        clean = lambda v: ' '.join(v.split())
        writer.writerow([title_id, clean(name), clean(description), qid])
print(f'{len(entries)} Title IDs, {count} unambiguous description matches')
