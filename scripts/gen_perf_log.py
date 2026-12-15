#!/usr/bin/env python3
"""生成可复现的 perf 语料。

用法:
    scripts/gen_perf_log.py [--events 200000] [--seed 20261215] [--out build/perf-log.jsonl]

语料只从仓库 fixture 扩增：tests/replay/sample.jsonl、tests/replay/full.jsonl、
tests/session/cases.tsv。随机源只有固定 seed 的伪随机数，不读真实输入日志、
不联网、不取当前时间；同一参数两次运行写出的文件 sha256 相同。

末行输出 events= keys= sha256= seed=。
events 是日志行数，keys 是 commit 事件里的键数（探针只会读 commit）。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import random
import sys
from datetime import datetime, timedelta, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SAMPLE = ROOT / "tests/replay/sample.jsonl"
FULL = ROOT / "tests/replay/full.jsonl"
CASES = ROOT / "tests/session/cases.tsv"

# 事件配比取自 sample.jsonl 里可解析的 60 行：commit 54、retype 2、retract 1、
# passthrough 3。按千分比放大，保证长语料里各种事件都出现。
COMMIT_WEIGHT = 900
RETYPE_WEIGHT = 33
RETRACT_WEIGHT = 17
PASSTHROUGH_WEIGHT = 50

# commit 键串来源配比：sample 与 full 各占三分之一，cases.tsv 的 type 行占三分之一。
# sample 的键串平均 6.3 键、cases 的 type 行平均 3 键，混起来接近日常输入。
KEY_SOURCES = (("sample", 1), ("full", 1), ("cases", 1))

# 固定起点，避免把运行时刻写进语料；每条事件加 1 秒。
BASE_TIME = datetime(2026, 12, 15, 0, 0, 0, tzinfo=timezone(timedelta(hours=8)))


def load_jsonl(path: Path) -> list[dict]:
    """读 fixture；坏行跳过（sample.jsonl 末尾故意留了坏行）。"""
    objects = []
    for line in path.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line:
            continue
        try:
            objects.append(json.loads(line))
        except json.JSONDecodeError:
            continue
    return objects


def load_cases(path: Path) -> list[str]:
    """取 cases.tsv 里 type 行的键串；只收纯小写字母，探针只认这个。"""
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


def pick(rng: random.Random, count: int) -> int:
    """用 random() 取下标；random() 的序列跨 Python 版本稳定。"""
    return int(rng.random() * count)


def build_templates() -> dict:
    sample = load_jsonl(SAMPLE)
    full = load_jsonl(FULL)
    sample_commits = [e for e in sample if e.get("event") == "commit" and e.get("keys")]
    full_commits = [e for e in full if e.get("event") == "commit" and e.get("keys")]
    others = [e for e in sample if e.get("event") in ("retype", "retract", "passthrough")]
    case_keys = load_cases(CASES)
    if not sample_commits or not full_commits or not case_keys:
        raise SystemExit("fixture 缺内容：需要 sample/full 的 commit 与 cases 的 type 行")
    return {
        "sample": sample_commits,
        "full": full_commits,
        "cases": case_keys,
        "retype": [e for e in others if e.get("event") == "retype"],
        "retract": [e for e in others if e.get("event") == "retract"],
        "passthrough": [e for e in others if e.get("event") == "passthrough"],
    }


def commit_from_template(template: dict, event_id: int, stamp: str) -> dict:
    record = dict(template)
    record["t"] = stamp
    record["id"] = event_id
    record["event"] = "commit"
    return record


def commit_from_case(keys: str, event_id: int, stamp: str) -> dict:
    return {
        "t": stamp,
        "event": "commit",
        "id": event_id,
        "app": "session.desktop",
        "keys": keys,
        "pinyin": "",
        "text": "",
        "index": 0,
        "top": [],
        "source": "session",
        "corrected": False,
        "ms": 0,
        "cap": "none",
    }


def other_from_template(template: dict, event_id: int, stamp: str) -> dict:
    record = dict(template)
    record["t"] = stamp
    record["id"] = event_id
    return record


def generate(events: int, seed: int, out_path: Path) -> tuple[int, int, str]:
    templates = build_templates()
    rng = random.Random(seed)
    total = COMMIT_WEIGHT + RETYPE_WEIGHT + RETRACT_WEIGHT + PASSTHROUGH_WEIGHT
    key_total = 0
    out_path.parent.mkdir(parents=True, exist_ok=True)
    digest = hashlib.sha256()
    lines = []
    for i in range(events):
        roll = rng.random() * total
        stamp = (BASE_TIME + timedelta(seconds=i)).isoformat()
        if roll < COMMIT_WEIGHT:
            source_roll = rng.random() * sum(w for _, w in KEY_SOURCES)
            picked = KEY_SOURCES[0][0]
            for name, weight in KEY_SOURCES:
                if source_roll < weight:
                    picked = name
                    break
                source_roll -= weight
            if picked == "cases":
                keys = templates["cases"][pick(rng, len(templates["cases"]))]
                record = commit_from_case(keys, i + 1, stamp)
            else:
                pool = templates[picked]
                record = commit_from_template(pool[pick(rng, len(pool))], i + 1, stamp)
            key_total += len(record["keys"])
        elif roll < COMMIT_WEIGHT + RETYPE_WEIGHT:
            pool = templates["retype"]
            record = other_from_template(pool[pick(rng, len(pool))], i + 1, stamp)
        elif roll < COMMIT_WEIGHT + RETYPE_WEIGHT + RETRACT_WEIGHT:
            pool = templates["retract"]
            record = other_from_template(pool[pick(rng, len(pool))], i + 1, stamp)
        else:
            pool = templates["passthrough"]
            record = other_from_template(pool[pick(rng, len(pool))], i + 1, stamp)
        lines.append(json.dumps(record, ensure_ascii=False, separators=(",", ":")))
    payload = ("\n".join(lines) + "\n").encode("utf-8")
    out_path.write_bytes(payload)
    digest.update(payload)
    return events, key_total, digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description="生成可复现的 perf 语料")
    parser.add_argument("--events", type=int, default=200000)
    parser.add_argument("--seed", type=int, default=20261215)
    parser.add_argument("--out", default=str(ROOT / "build/perf-log.jsonl"))
    args = parser.parse_args()
    if args.events <= 0:
        parser.error("--events 必须为正数")
    events, keys, sha = generate(args.events, args.seed, Path(args.out))
    print(f"events={events} keys={keys} sha256={sha} seed={args.seed}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
