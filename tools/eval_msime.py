#!/usr/bin/env python3
"""Score local full-pinyin CLI results on the upstream msime TSV fixtures.

No upstream binaries or test data are shipped. Example:
  make cli
  python3 tools/eval_msime.py ../msime/resources/eval
"""

import argparse
import csv
import json
from pathlib import Path
import subprocess


def evaluate(executable, data, directory):
    fixtures = ("quanpin-words-v2", "sentences-particles-v1", "sentences-neutral-v1")
    cases = {}
    for name in fixtures:
        with (directory / (name + ".tsv")).open(encoding="utf-8") as f:
            rows = csv.DictReader(
                (s for s in f if not s.startswith("#")), delimiter="\t"
            )
            cases[name] = [(r["input"], r["gold"]) for r in rows]

    # Batch on stdin to build the trie just once, without hitting argv size limits.
    inputs = [code for pairs in cases.values() for code, _ in pairs]
    proc = subprocess.run(
        [
            executable,
            "--lm",
            data / "naive_pinyin.bigram.bin",
            data / "naive_pinyin.dict.txt",
            "{}",
        ],
        input="".join(code + "\n" for code in inputs),
        stdout=subprocess.PIPE,
        text=True,
        check=True,
    )
    results = iter(proc.stdout.splitlines())
    for name, pairs in cases.items():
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
    parser.add_argument("fixtures", type=Path)
    parser.add_argument("--cli", type=Path, default=Path("build/native/cli"))
    parser.add_argument("--data", type=Path, default=Path("data"))
    args = parser.parse_args()
    evaluate(args.cli, args.data, args.fixtures)
