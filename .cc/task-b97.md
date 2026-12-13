# b97 换位/多打一位的纠正召回：located 42 → ≥45

Refs #496（阶段 issue，保持 open）
closes: no

## 已核实事实（2026-12-13 20:21 在 `origin/main` = f582afa 上实测）

- `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --retype-unlocated | grep '^retype_unlocated '`：
  `retype_unlocated audited=143 located=42 invalid_keys=3 empty_decode=0 target_missing=98 other=0`
  → 现状 `located=42`，issue 要求 ≥45，缺口 3 条。
- `--retype-audit` 汇总：`total=189 truncated=46 extended=8 typo=17 redo=118`；
  `retype_audit_savable audited=143 savable=42 savable_top3=18`。
- `docs/verification/b79.md` §2 已把 98 条分完桶：`user_only=95 / dict_present=0 / outside=4`。
  95 条的共同点：目标文本在学习权重表里，但**用敲错的串 `before` 解不出目标**（95 个不同
  `before` 全部 `rank=-1`），差的是「敲错的串 → 学过的串」这一段召回。
- 抽样复现（冷启动 `./build/huixin-probe --keys <before>`）：
  `yguai` 解不出 应该（`--keys ygai` 时名次 0）、`tub` 解不出 图片、`hufi` 解不出 回复、
  `shanc` 解不出 上传、`rang` 解不出 让。**这批断言现在就是红的**，照抄到文档里当红基线。
- 现有通道：`vim` → `rule=delete`、`github` → `rule=-`，说明相邻键/删一位的纠正已有实现
  （`Corrector`），但对上面这些 `before` 不生效——先查清为什么，不要另写一套。

## 要做（只做这一件）

1. 先在 `docs/verification/b97.md` 建骨架，把上面三行汇总与 5 条抽样红基线原样贴进 §1/§2。
2. 从 98 条里挑**一个**通用成因落地：
   - 候选方向：多打一位/相邻换位后末尾半个音节（b96 已做换位末尾补全，本单可看「多打一位」这一路）；
   - 或：学习权重表里该 `before` 串没有目标、但目标在 `keys` 下有权重时，纠正候选没被召回。
   只许改 `src/core/` 下的通用判定，不许按具体键串/汉字/词加特判。
3. 改动后重跑同一条命令，`located` 必须 ≥45，且新落位条目里 ≥1 条 `rank<=4`。

## 判据（绝对条数）

| 判据 | 门槛 |
| --- | --- |
| `located` | 42 → ≥45（`--retype-unlocated` 汇总行） |
| 新落位条目进前 5 | ≥1 条（`rank<=4`） |
| full `full_rank==0` | 不比改动前少（两条报表 `--report` 逐行比） |
| holdout `a_top1/b_top1` | 不比改动前少，`moved_out_of_top3=0` |
| 探针 | session 38/38、key 22/22、split 13/13、xrep 7/7、mixed 14/14 条数不减 |
| VERSION | 开工时 `cat VERSION` 现读，第三位 +1（不要抄本单写的数，main 上会变） |
| 构建 | `./scripts/build.sh` 退出 0；`./scripts/build.sh --deb` 出包 |

`p99` 不作为本单门槛：本机 IO 压力 full 长期 9–10%，`origin/main` 自己也是 8.93–9.92 ms `gate=0`；
要在文档 §5 写一句「未验证 + 原因」，不要为此烧时间。

## 硬节奏

- 前 3 次 Bash 内先写 `docs/verification/b97.md` 骨架（含 §3 原始输出空节）。
- 第 10 次工具调用前必须已经改过 `src/core/` 下至少一个文件。
- 禁止仓库外一次性脚本、禁止 `grep` 词典二进制、禁止用 `/tmp` python 分析日志；判因命令只用
  `./build/huixin-probe`、`./build/huixin-replay`。
- 只改这一件事，不顺手改别的模块。

## 交付物

- `docs/verification/b97.md`：§3 贴改动前后两行 `retype_unlocated` 汇总、两条 `--report` 的
  `--report-diff` 输出、探针汇总、`--keys` 前后候选前 3 条。
- `VERSION` 第三位 +1。
- PR 正文 `Refs #496`（不带关闭关键字）。
