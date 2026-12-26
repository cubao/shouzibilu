#!/usr/bin/env python3
"""Compare full-pinyin suggestions against TSV files with input and gold columns.

  make cli
  python3 tools/evaluate.py path/to/words.tsv path/to/sentences.tsv
"""

import argparse
import csv
import json
from pathlib import Path
import subprocess


def evaluate(executable, data, fixtures):
    cases = []
    for path in fixtures:
        with path.open(encoding="utf-8") as f:
            rows = csv.DictReader(
                (s for s in f if not s.startswith("#")), delimiter="\t"
            )
            if not {"input", "gold"}.issubset(rows.fieldnames or ()):
                raise ValueError(f"{path}: expected TSV columns input and gold")
            pairs = [(r["input"], r["gold"]) for r in rows]
            if not pairs or not all(code and gold for code, gold in pairs):
                raise ValueError(f"{path}: expected nonempty inputs and gold text")
            cases.append((path.stem, pairs))

    # Batch on stdin to build the trie just once, without hitting argv size limits.
    inputs = [code for _, pairs in cases for code, _ in pairs]
    proc = subprocess.run(
        [
            executable,
            "--lm",
            data / "wanxiang.gram.bin",
            data / "naive_pinyin.dict.txt",
            "{}",
        ],
        input="".join(code + "\n" for code in inputs),
        stdout=subprocess.PIPE,
        text=True,
        check=True,
    )
    results = iter(proc.stdout.splitlines())
    for name, pairs in cases:
        first = top_five = 0
        for code, gold in pairs:
            result = json.loads(next(results).removeprefix("> "))
            if result.get("input") != code or "error" in result:
                raise ValueError((code, result))
            candidates = [
                c["text"] if c["consumed"] == len(code) else None
                for c in result["candidates"]
            ]
            first += gold in candidates[:1]
            top_five += gold in candidates[:5]
        print(
            f"{name:<25} n={len(pairs):5}  top-1={first:5} ({first / len(pairs):.2%})"
            f"  top-5={top_five:5} ({top_five / len(pairs):.2%})"
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixtures", type=Path, nargs="+")
    parser.add_argument("--cli", type=Path, default=Path("build/native/cli"))
    parser.add_argument("--data", type=Path, default=Path("data"))
    args = parser.parse_args()
    evaluate(args.cli, args.data, args.fixtures)
