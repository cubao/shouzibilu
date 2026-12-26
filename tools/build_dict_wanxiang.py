#!/usr/bin/env python3
"""Convert Wanxiang's seven Simplified Chinese Lite tables to naive_pinyin v3.

The SHA-256 manifest follows custom/wanxiang_lite.dict.yaml in rime-wanxiang.
Dictionary and grammar data by amzxyz and rime-wanxiang-data contributors
(CC BY 4.0). See NOTICE.md for attribution.
"""

import argparse
import hashlib
import math
from pathlib import Path
import re
import subprocess
import tempfile
import unicodedata

TOOLS = Path(__file__).resolve().parent
REVISION = "20836e9d4fad502e2804e0a6b91c1072312b2bdc"
CACHE = Path("build/wanxiang-data")
GRAMMAR = "wanxiang-lts-zh-hans.gram"
GRAMMAR_ASSET = 920606382  # 2026-12-22, LTS
GRAMMAR_SHA256 = "f524299e34277883f36068ec2cd036bac91d16656c39f66279c91408aa0a742b"
LN_SPAN = 18.4  # lattice_options.h: unigram_char_span and unigram_phrase_span

# Lite spells ü as v, syllabic m as me and n/ng as en/eng.
TONES = str.maketrans("āáǎàēéěèīíǐìōóǒòūúǔùüǖǘǚǜ", "aaaaeeeeiiiioooouuuuvvvvv")
TONES.update(str.maketrans({"ḿ": "me", "ń": "en", "ň": "en", "ǹ": "en"}))
KEY = re.compile(r"[a-z]+(?: [a-z]+)*")


def pinyin(code):
    return unicodedata.normalize("NFC", code).replace("m̀", "me").translate(TONES)


def score_of(weight):
    return min(1000, round(1000 * math.log(max(1, weight)) / LN_SPAN))


def verify(path, digest):
    sha = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            sha.update(block)
    if sha.hexdigest() != digest:
        raise ValueError(f"{path}: SHA-256 mismatch, expected {digest}")


def fetch(path, url, digest):
    """Never expose a partial or unverified download as the pinned asset."""
    if not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
            dest = Path(tmp) / path.name
            subprocess.run(["curl", "-fsSL", "--retry", "3", "-H",
                            "Accept: application/octet-stream", "-o", dest, url], check=True)
            verify(dest, digest)
            dest.replace(path)
    else:
        verify(path, digest)
    return path


def sources(root):
    for line in (TOOLS / "wanxiang-dict.sha256").read_text().splitlines():
        digest, name = line.split()
        if root.is_dir():
            verify(root / name, digest)
            yield root / name
        else:
            url = f"https://raw.githubusercontent.com/amzxyz/rime-wanxiang-data/{REVISION}/{name}"
            yield fetch(CACHE / REVISION / name, url, digest)


def entries(path):
    """Read only Rime's tab-separated body, ignoring optional comment columns."""
    with path.open(encoding="utf-8") as src:
        lines = enumerate(src, 1)
        for _, line in lines:
            if line.strip() == "...":
                break
        else:
            raise ValueError(f"{path}: missing Rime header terminator")
        for number, line in lines:
            if line.startswith("#") or not line.strip():
                continue
            fields = line.rstrip("\r\n").split("\t")
            if len(fields) < 2 or not fields[0] or any(c in fields[0] for c in ",:"):
                raise ValueError(f"{path}:{number}: invalid entry")
            key = pinyin(fields[1])
            if not KEY.fullmatch(key):
                raise ValueError(f"{path}:{number}: unsupported spelling {key!r}")
            # A few source rows have no weight or a typo (e.g. "10s").
            weight = int(fields[2]) if len(fields) >= 3 and fields[2].isdigit() else 0
            yield key, fields[0], weight


def build(paths, out):
    table = {}
    for path in paths:
        for key, word, weight in entries(path):
            words = table.setdefault(key, {})
            words[word] = max(words.get(word, 0), weight)

    count = 0
    out.write("# naive_pinyin dict v3\n")
    out.write(f"# Wanxiang Lite: https://github.com/amzxyz/rime-wanxiang-data/tree/{REVISION}/dicts\n")
    out.write("# CC BY 4.0 https://creativecommons.org/licenses/by/4.0/ (see NOTICE.md)\n")
    out.write("# Toneless, max weight per reading, round(1000*ln(max(1,weight))/18.4)\n")
    for key in sorted(table):
        words = table[key]
        # Preserve source order for ties, even when quantization hides differences.
        ranked = sorted(words, key=words.get, reverse=True)
        body = ",".join(f"{w}:{score_of(words[w])}" for w in ranked)
        out.write(f"{key}\t{body}\n")
        count += len(words)
    return len(table), count


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("packer", type=Path, help="compiled tools/pack_grammar.cc")
    args = ap.parse_args()
    paths = list(sources(Path("../rime-wanxiang-data")))
    gram = fetch(CACHE / GRAMMAR,
                 f"https://api.github.com/repos/amzxyz/rime-wanxiang-data/releases/assets/{GRAMMAR_ASSET}",
                 GRAMMAR_SHA256)
    data = Path("data")
    with tempfile.TemporaryDirectory(dir=data) as tmp:
        dictionary = Path(tmp) / "naive_pinyin.dict.txt"
        model = Path(tmp) / "wanxiang.gram.bin"
        with dictionary.open("w", encoding="utf-8", newline="\n") as f:
            keys, count = build(paths, f)
        print(f"{dictionary.name}: {keys:,} keys, {count:,} entries, "
              f"{dictionary.stat().st_size / 2**20:.2f} MiB", flush=True)
        subprocess.run([args.packer, gram, model], check=True)
        dictionary.replace(data / dictionary.name)
        model.replace(data / model.name)


if __name__ == "__main__":
    main()
