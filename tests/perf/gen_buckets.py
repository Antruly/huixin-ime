#!/usr/bin/env python3
"""生成按串长分档的合成 perf 语料（b88）。

用法:
    python3 tests/perf/gen_buckets.py [--per-bucket 120] [--seed 20261215] \
        [--out-dir build/perf-b88]

每个目标串长一档（5/8/12/18/24/32/40 键），每档 --per-bucket 条 commit。
串由仓库既有 fixture 里的按键串首尾相接凑到目标长度再截断：
tests/replay/sample.jsonl、tests/replay/full.jsonl、tests/session/cases.tsv。
随机源只有固定 seed 的伪随机数，不读真实输入日志、不联网、不取当前时间；
同参数两次运行写出的文件 sha256 相同。

输出：<out-dir>/n<长度>.jsonl，一行一条 commit；末行打
    文件\t条数\tsha256=…
"""
from __future__ import annotations

import argparse
import hashlib
import json
import random
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
SAMPLE = ROOT / "tests/replay/sample.jsonl"
FULL = ROOT / "tests/replay/full.jsonl"
CASES = ROOT / "tests/session/cases.tsv"

LENGTHS = (5, 8, 12, 18, 24, 32, 40)


def load_jsonl_keys(path: Path) -> list[str]:
    """读 fixture 里的 commit 键串；坏行跳过。只收纯小写字母。"""
    keys = []
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line:
            continue
        try:
            obj = json.loads(line)
        except json.JSONDecodeError:
            continue
        value = obj.get("keys")
        if obj.get("event") != "commit" or not isinstance(value, str):
            continue
        if value and value.isascii() and value.isalpha() and value.islower():
            keys.append(value)
    return keys


def load_cases(path: Path) -> list[str]:
    keys = []
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line or line.startswith("#"):
            continue
        fields = line.split("\t")
        if len(fields) < 2 or fields[0] != "type":
            continue
        value = fields[1].strip()
        if value and value.isascii() and value.isalpha() and value.islower():
            keys.append(value)
    return keys


def build_templates() -> list[str]:
    pool = load_jsonl_keys(SAMPLE) + load_jsonl_keys(FULL) + load_cases(CASES)
    # 去重后按字典序排，保证模板集合不随读取顺序变化。
    return sorted(set(pool))


def compose(rng: random.Random, pieces: list[str], length: int) -> str:
    """从 piece 里随机取，首尾相接，凑够 length 就截断。"""
    out = ""
    while len(out) < length:
        out += pieces[int(rng.random() * len(pieces))]
    return out[:length]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--per-bucket", type=int, default=120)
    parser.add_argument("--seed", type=int, default=20261215)
    parser.add_argument("--out-dir", default="build/perf-b88")
    args = parser.parse_args()
    if args.per_bucket <= 0:
        print("--per-bucket 必须为正整数", file=sys.stderr)
        return 2

    pieces = build_templates()
    if not pieces:
        print("fixture 里没有可用的按键串", file=sys.stderr)
        return 2
    out_dir = Path(args.out_dir)
    if not out_dir.is_absolute():
        out_dir = ROOT / out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    for length in LENGTHS:
        # 每档一条独立随机源：档与档之间互不影响，改档数不改已有档。
        rng = random.Random(f"{args.seed}-{length}")
        commits = [compose(rng, pieces, length) for _ in range(args.per_bucket)]
        body = "".join(
            json.dumps({"event": "commit", "keys": keys},
                       ensure_ascii=False, separators=(",", ":")) + "\n"
            for keys in commits
        )
        path = out_dir / f"n{length}.jsonl"
        path.write_text(body, encoding="utf-8")
        digest = hashlib.sha256(body.encode("utf-8")).hexdigest()
        print(f"{path}\t{len(commits)}\tsha256={digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
