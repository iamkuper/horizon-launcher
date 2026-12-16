#!/usr/bin/env python3
"""Translate catalog strings offline with Argos/CTranslate2 models.

The model files are intentionally not bundled. They are build-time tools only;
the Vita receives the finished TSV and performs no machine translation.
"""
import argparse
import csv
from pathlib import Path

import ctranslate2
import sentencepiece as spm


def load_model(model_dir, device, threads):
    model_dir = Path(model_dir)
    sp_file = model_dir / "sentencepiece.model"
    model_dir = model_dir / "model"
    return spm.SentencePieceProcessor(model_file=str(sp_file)), ctranslate2.Translator(
        str(model_dir), device=device, inter_threads=threads, intra_threads=threads
    )


def translate(lines, model_dir, device, threads, batch_size):
    sp, translator = load_model(model_dir, device, threads)
    result = {}
    for start in range(0, len(lines), batch_size):
        chunk = lines[start:start + batch_size]
        encoded = [sp.encode(row[3], out_type=str) for row in chunk]
        decoded = translator.translate_batch(encoded, max_batch_size=batch_size, beam_size=2)
        for row, translated in zip(chunk, decoded):
            value = sp.decode(translated.hypotheses[0]).strip()
            if value:
                result[row[0]] = " ".join(value.split())
        print(f"{min(start + batch_size, len(lines))}/{len(lines)} translated", flush=True)
    return result


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--queue", default="data/psvitaalive_translation_queue.tsv")
    p.add_argument("--output", default="data/psvitaalive_translations.tsv")
    p.add_argument("--en-ru-model", required=True, help="Argos translate-en_ru model directory")
    p.add_argument("--ru-en-model", required=True, help="Argos translate-ru_en model directory")
    p.add_argument("--device", choices=("cpu", "mps"), default="cpu")
    p.add_argument("--threads", type=int, default=2)
    p.add_argument("--batch-size", type=int, default=32)
    a = p.parse_args()
    rows = []
    with Path(a.queue).open(encoding="utf-8", newline="") as f:
        rows = [tuple(r) for r in csv.reader(f, delimiter="\t") if len(r) >= 4]
    outputs = {}
    output_path = Path(a.output)
    if output_path.exists():
        with output_path.open(encoding="utf-8", newline="") as f:
            outputs.update({row[0]: row[1] for row in csv.reader(f, delimiter="\t") if len(row) >= 2})
    for direction, model in (("en-ru", a.en_ru_model), ("ru-en", a.ru_en_model)):
        batch = [r for r in rows if r[1] + "-" + r[2] == direction]
        if batch:
            outputs.update(translate(batch, model, a.device, a.threads, a.batch_size))
    out = output_path; out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, delimiter="\t", lineterminator="\n")
        for key, value in sorted(outputs.items()):
            w.writerow([key, value])
    print(f"Wrote {len(outputs)} translations to {out}")


if __name__ == "__main__":
    main()
