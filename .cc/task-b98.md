# b98 学习目标在候选表里但进不了前 3：savable_top3 18 → ≥21

Refs #496（阶段 issue，保持 open）
closes: no

## 已核实事实（2026-12-13 20:35 在 `origin/main` = b5ad7ce 上实测）

- `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl`：
  ```text
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=42 savable_top3=18
  ```
  → 42 条「目标在候选表里」的事件中，只有 18 条落在前 3；剩下 24 条名次 ≥3。
- 与 b97 的分工：b97 修「解不出目标」（`--retype-unlocated` 的 `target_missing=98`）；
  本单只修「解得出但排太低」（`savable_top3`），两单不重叠，不要顺手改召回。
- 现成的排序入口：`SessionRanker::rank()` 与 `PinyinCore` 的 `rerank()`（学习权重已生效处），
  学过的目标靠 `weights.tsv` 的 `pattern → target` 提位；`yguai` 这类 `before` 串不在本单范围。

## 要做（只做这一件）

1. 先建 `docs/verification/b98.md` 骨架（含 §3 原始输出空节），把上面两行汇总贴进 §1。
2. 取 `--retype-audit` 明细里 `savable` 且名次 ≥3 的行，按「同一 `keys` 下目标权重是多少、
   被谁压住」归因，写进 §2（至少 10 行样本，逐行贴 `--keys` 前 5 条）。
3. 落**一处**通用排序改动（不许按键串/词加特判），让 `savable_top3` 从 18 到 ≥21。

## 判据（绝对条数）

| 判据 | 门槛 |
| --- | --- |
| `savable_top3` | 18 → ≥21（`--retype-audit` 汇总行） |
| `located` | 不减（仍 ≥42） |
| full `full_rank==0` / `<=2` | 不比改动前少（两份 `--report` 用 `--report-diff` 逐行比） |
| holdout `a_top1/b_top1` | 不比改动前少，`moved_out_of_top3=0` |
| 探针 | session 38/38、key 22/22、split 13/13、xrep 7/7、mixed 14/14 条数不减 |
| `avg_rank` | 不比改动前高 |
| p99 | `--repeat 3` 最差一轮贴原始行 + 同窗口 `origin/main` 对照行；本机 main 自身 8.93–9.92 ms `gate=0`，达不到就照实写「不达标」并给两侧数字，别为此烧时间 |
| VERSION | 开工时现读 `cat VERSION`，第三位 +1（不要抄本单写的数） |
| 构建 | `./scripts/build.sh` 退出 0；`./scripts/build.sh --deb` 出包 |

## 不许

- 不改 `tools/replay.cpp` 的 `--retype-audit` 口径与输出格式；不改 `tests/` 期望、`.github/`、`build/m9-weights/`。
- 不用仓库外一次性脚本、不用 `/tmp` python 分析日志；判因只用 `./build/huixin-probe`、`./build/huixin-replay`。
- 不按 `after` 反查日志凑名次；不针对具体键串/汉字加特判；不顺手改召回与 UI。
- 前 3 次 Bash 内先写文档骨架，第 10 次工具调用前必须改过 `src/core/`。

## 交付物

- `docs/verification/b98.md`：§3 贴改动前后 `retype_audit_savable` 两行、`--retype-audit` 样本前后名次、
  两份 `--report` 的 `--report-diff`、探针汇总、p99 三轮原始行。
- `VERSION` 第三位 +1。PR 正文 `Refs #496`（不带关闭关键字）。
