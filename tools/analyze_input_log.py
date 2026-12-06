#!/usr/bin/env python3
"""复现 docs/DATA-ANALYSIS.md 里的指标。

用法:
    python3 tools/analyze_input_log.py ~/.local/share/<IM>/records/input-log.jsonl

只读，不写任何文件。兼容 Q 0.4.x 的 input-log.jsonl 格式。
"""
from __future__ import annotations

import argparse
import collections
import json
import statistics
import sys
from datetime import datetime


def lev(a: str, b: str) -> int:
    d = list(range(len(b) + 1))
    for i, ca in enumerate(a, 1):
        prev, d[0] = d[:], i
        for j, cb in enumerate(b, 1):
            d[j] = min(prev[j] + 1, d[j - 1] + 1, prev[j - 1] + (ca != cb))
    return d[-1]


def pct(n: int, d: int) -> str:
    return f"{n}/{d} ({n / d * 100:.1f}%)" if d else "0/0"


def q(xs, p):
    xs = sorted(xs)
    return xs[min(len(xs) - 1, int(p * len(xs)))] if xs else 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    args = ap.parse_args()

    events = [json.loads(l) for l in open(args.log, encoding="utf-8") if l.strip()]
    commits = [e for e in events if e["event"] == "commit"]
    retype = [e for e in events if e["event"] == "retype"]
    retract = [e for e in events if e["event"] == "retract"]
    passthrough = [e for e in events if e["event"] == "passthrough"]

    print(f"事件 {len(events)}  上屏 {len(commits)}  退格重打 {len(retype)} "
          f"撤回 {len(retract)}  直通 {len(passthrough)}")

    indexed = [c for c in commits if isinstance(c.get("index"), int)]
    dist = collections.Counter(c["index"] for c in indexed)
    print("\n候选位次:")
    for i in range(0, 10):
        if dist[i]:
            print(f"  {i:>2}: {pct(dist[i], len(indexed))}")
    beyond = sum(v for k, v in dist.items() if k >= 9)
    print(f"  第2页及以后: {pct(beyond, len(indexed))}")

    lens = collections.Counter(len(c["text"]) for c in commits)
    print("\n上屏长度:")
    for n in sorted(lens)[:6]:
        print(f"  {n} 字: {pct(lens[n], len(commits))}")

    gaps = [
        (datetime.fromisoformat(b["t"]) - datetime.fromisoformat(a["t"])).total_seconds()
        for a, b in zip(commits, commits[1:])
    ]
    print(f"\n上屏间隔 p50 {q(gaps,.5):.0f}s  p90 {q(gaps,.9):.0f}s  >30s 断点 {sum(g > 30 for g in gaps)}")

    per_key = [
        c["ms"] / len(c["keys"])
        for c in commits
        if isinstance(c.get("ms"), (int, float)) and c.get("keys") and c["ms"] < 20000
    ]
    print(f"每键耗时(估) p50 {q(per_key,.5):.0f}ms  p90 {q(per_key,.9):.0f}ms")

    cats = collections.Counter()
    for e in retype:
        a, b = e["before"], e["after"]
        if b == a[: len(b)]:
            cats["纯退格(打多了)"] += 1
        elif a == b[: len(a)]:
            cats["追加输入"] += 1
        elif sorted(a) == sorted(b):
            cats["字母换位"] += 1
        elif lev(a, b) <= 2:
            cats["轻微拼错"] += 1
        else:
            cats["大幅改写"] += 1
    print("\n退格类型:")
    for k, v in cats.most_common():
        print(f"  {k:<12} {v} ({v / len(retype) * 100:.1f}%)")

    print(f"\n退格率 {pct(len(retype), len(commits))}  撤回率 {pct(len(retract), len(commits))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
