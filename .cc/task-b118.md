# 任务：复核 #455 的 holdout 首选补条是否仍达标并关闭（b118，Closes #455）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#455`（M9-f 首选补条）要求从 b68 的分桶里做一处最小改动，把 holdout `rank==0` 至少 +3。
b70 已落地并留档（`docs/verification/b70.md` §5：holdout `479 → 489`、full `2752 → 2768`、
逐行 `worse=0`），但 `#455` 本身一直没关。本轮只补证据、写关闭结论，不改实现。

## 已核实事实

- `origin/main = 01c4445`（`VERSION` 0.3.28）。以下数字是审查侧在 detached worktree 里
  `./scripts/build.sh`（退出码 0）后实测，主工作区 `build/` 不采用。
- 回放日志：`~/.local/share/qingjian/records/input-log.jsonl`（现网那份，1028831 字节）。
- 权重：`./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights`
  现场生成，输出 `weights=2172 weights_skipped=0 bad_lines=0 ngram=4248 ngram_bad_lines=0`。
- `--mode full --weights-dir build/m9-weights` 当前实测：

```text
session_signals retype=170 retract=14 split=0 evidence_peak=119
commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=2
miss_parse=1 miss_dict=1 miss_truncated=0
```

- `--mode full --holdout 0.2` 当前实测：

```text
holdout_from=2026-12-07T02:06:13+08:00 learning_commits=2353 holdout_commits=588 learning_events=2923 holdout_events=747
commits=560 top1=0.893 top3=0.966 mrr=0.929 avg_rank=0.416 miss=1
events=561 top1_all=0.891 top3_all=0.964 mrr_all=0.927
miss_parse=1 miss_dict=0 miss_truncated=0
```

- `--holdout 0.2 --report` 报表（第 7 列 `full_rank`，`awk -F'\t'` 数）当前实测：
  `rows=588 rank0=516 <=2=558 <0=2`。b70 当时是 `479 → 489`（holdout `commits=554`），
  本轮 `commits=560`，分母变了，绝对条数必须与比例一起贴，不能只挑一个说。
- `#455` 的门槛来自 issue 原文：holdout `rank==0` 至少 +3、full `rank==0` 不比改动前少、
  full `avg_rank` 不高于改动前（+0.005 内视作持平）、full 侧逐行 `worse=0`。

## 要做

1. detached worktree 里 `./scripts/build.sh`，记 `git log --oneline -1`、`cat VERSION`、
   末尾 8 行与退出码。
2. `huixin-import` 现生成权重，跑 `--mode full --weights-dir build/m9-weights` 与
   `--mode full --holdout 0.2`，贴 `commits=`／`events=`／`miss_parse=` 整行。
3. 跑 `--mode full --holdout 0.2 --report build/holdout.tsv`，用
   `awk -F'\t' 'NR>1{r=$7; if(r==0)a++; if(r<=2&&r>=0)b++; if(r<0)c++} END{print "rows="NR-1" rank0="a" <=2="b" <0="c}'`
   数一次并贴原始行；同时贴 `head -1 build/holdout.tsv` 表头，证明第 7 列是 `full_rank`。
4. 与 `docs/verification/b70.md` §5 的 `479 → 489`、`2752 → 2768` 并列比较，写清分母变化
   （holdout `554 → 560`，full `2832 → 2834`），下结论时用当前 `rank0` 条数与该比例两条一起判。
5. `./scripts/build.sh --deb` + `./scripts/check-deb.sh build/huixin-ime_0.3.28_amd64.deb`，
   贴包名行与 `total=` 行。
6. `## 4. 结论` 逐条对 `#455` 的四条判据给「是/否 + 实测」；`## 5. 关闭结论` 明写
   「可以关闭 #455」，真机打字仍由人做，`p99` 一条按仓库口径只记未在本机验证，不当门槛用。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`VERSION`、`tests/`、`tools/`；本单是纯证据单，动了代码即判废。
- 不按串特判、不重新调参、不生成新的 holdout 分割点；数字不达标就照实写不达标。
- 文档里不写 `/home/<用户>/` 形式的家目录绝对路径（CI `lint` 会红），用 `$HOME/...` 或 `~/.local/...`。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b118.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  `git log --oneline -1` / `cat VERSION` / 构建末尾 8 行、full 与 holdout 汇总行、
  `--report` 表头与 `awk` 计数行、与 b70 并列的比较表、deb 包名与 `total=` 行。
- `## 4. 结论` 逐条核对 `#455` 四条的实证，`## 5. 关闭结论` 写清 `#455` 可关。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 2 次。第 3 次 Bash 之前先把 `docs/verification/b118.md` 的五节骨架与口径写出来，
第 8 次 Bash 之前必须跑完 full 与 holdout 并把原始行落进 `## 3. 原始输出`；
收尾必须给真实输出，不许只写「自动项全过」。
