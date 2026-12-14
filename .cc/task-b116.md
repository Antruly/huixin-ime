# 任务：复核 #496 的 located 41 → ≥45 并关闭（b116，Refs #496）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#496` 要求把 retype 的「目标缺失」桶从 `located=41` 提到 `located ≥ 45`，并给逐条证据。
b77 做过归因（99 条 `target_missing`），后续 b100（补丁合并 `a7c61e7`）与 b110-r2 / b113 / b115
一路把落位数抬上去；审查侧在 `origin/main = 0bffbbb` 实测 `located=65`，已过门槛，但 `#496`
本身一直没留复核文档。本单只补证据、写关闭结论，不改实现。

## 已核实事实

- `origin/main = 0bffbbb`（`VERSION` 0.3.28）。以下数字是审查侧在这棵树上用
  `git worktree add -q --detach` + `./scripts/build.sh` 编出的二进制实测，构建 `build_exit=0`。
- 冻结数据根 `R = $HOME/.local/share/huixin-frozen/b110`；
  `sha256sum $R/huixin/learning/weights.tsv` =
  `98eeffd172214aa510e62878f1507d6b3746b3881e18c76f410f7f7101ceaa88`（与 `docs/verification/b115.md` §3.1 相同）。
- `XDG_DATA_HOME=$R ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --retype-unlocated --weights-dir $R`
  末行（本单的核心判据）：

```text
retype_unlocated audited=143 located=65 invalid_keys=3 empty_decode=0 target_missing=75 other=0
```

  b77 基线是 `audited=143 located=41 invalid_keys=3 empty_decode=0 target_missing=99 other=0`。
- 同一次构建的 `--retype-audit` 汇总两行：

```text
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=65 savable_top3=53
```

- 全量回放（`--mode full --weights-dir build/m9-weights`，权重现生成 `weights=2172 ngram=4248 bad_lines=0`）：

```text
commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=2
miss_parse=1 miss_dict=1 miss_truncated=0
```

- holdout（`--holdout 0.2`）：`events=561 top1_all=0.891 top3_all=0.964`，`miss_parse=1 miss_dict=0`。
- 探针：`huixin-session-probe` 38/38；`huixin-perf-probe --repeat 3` 最差 p99 7.74 ms（门 8.00 ms）。
- 本单不改实现，二进制与 `origin/main` 同一 commit，`--report-diff` 的 `moved_out_of_top3`
  属自证（两侧同一 commit）。

## 要做

1. 在 detached worktree（`git worktree add -q --detach <目录> origin/main`）里 `./scripts/build.sh`，
   记 `cat VERSION`、`git log --oneline -1`、构建末尾 8 行与退出码。**不要用主工作区的 `build/`**。
2. 跑 `--retype-unlocated` 与 `--retype-audit`（同一条命令加两个开关跑一次即可），把末两行原样抄进
   `docs/verification/b116.md` §3；再 `grep` 出 3 条本轮落位且 `rank ≤4` 的明细行原样贴（不许手抄、不许改字段顺序）。
3. 跑 `--mode full`（现生成权重）与 `--holdout 0.2`，贴 `commits=` 与 `events=` 行；跑
   `huixin-session-probe --cases tests/session/cases.tsv`、`huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3`
   贴汇总行。
4. `./scripts/build.sh --deb` + `./scripts/check-deb.sh build/huixin-ime_0.3.28_amd64.deb`，贴包名行与 `total=` 行。
5. `## 4. 结论` 逐条对 `#496` 判据：`located` 41 → ≥45（实测值）、新落位条目里 ≥1 条 `rank ≤4`（贴哪条）、
   full/holdout `moved_out_of_top3=0`、`avg_rank` 不升、p99 ≤8.00 ms；`## 5. 关闭结论` 写清 `#496` 可关，
   并注明真机打字仍由人做。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`VERSION`、`tests/`、`tools/`；本单是纯证据单，动了代码即判废。
- 不改 `--retype-audit` / `--retype-unlocated` 的口径与输出格式。
- 文档里不写 `/home/<用户>/` 形式的家目录绝对路径（CI `lint` 会红），用 `$HOME/...` 或 `~/.local/...`。
- 不按串特判、不改口径凑数；数字不达标就照实写，并停在那里。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b116.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `sha256sum $R/huixin/learning/weights.tsv` 原文；
  - `cat VERSION`、`git log --oneline -1`、构建末尾 8 行；
  - `retype_unlocated` 与 `retype_audit_savable` 汇总各一行；
  - 3 条 `rank ≤4` 的落位明细行；
  - full / holdout 的 `commits=` / `events=` 行；
  - session / perf 汇总行；deb 包名行与 `check-deb` 的 `total=` 行。
- `## 4. 结论` 一节逐条核对验收点，`## 5. 关闭结论` 写清 `#496` 可关。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 2 次。第 3 次 Bash 之前先把 `docs/verification/b116.md` 的五节骨架（节标题 + 口径）写出来，
第 8 次 Bash 之前必须跑完 `--retype-audit --retype-unlocated` 并把汇总行落进 `## 3. 原始输出`；
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
