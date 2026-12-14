# 任务：复核 #496 的 99 条归因分桶与 located 41→65 并关闭（b116，Closes #496）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#496` 是 M10-D 的归因单：把 `retype_unlocated` 的 99 条 `target_missing` 按「目标词在哪儿」分桶
（系统词典有但没进候选 / 只在用户学习表 / 词库外），再挑最大可救桶落地一处通用召回改动，
硬判据是 `located` 由 41 提到 **≥45**。分桶表已由 b79 交（`docs/verification/b79.md` §2，99 行），
召回改动由 b97（`located 42→59`）、b110-r2 / b113（`savable_top3 49→53`）陆续落进 main。
本轮不改实现，只按 `#496` 原文逐条补证据：指标都过就写关闭结论。

## 已核实事实

- `origin/main = ccf7e1c`（`VERSION` 0.3.28）。以下数字均为审查侧在这棵树上用
  `git worktree add -q --detach` + `./scripts/build.sh` 编出的二进制实测。
- 冻结数据根 `R = $HOME/.local/share/huixin-frozen/b110`，
  `sha256sum $R/huixin/learning/weights.tsv` =
  `98eeffd172214aa510e62878f1507d6b3746b3881e18c76f410f7f7101ceaa88`
  （与 `docs/verification/b113.md` §3.1、`b115.md` §3.1 逐字相同，对不上就不是同一份数据）。
- 日志：`~/.local/share/qingjian/records/input-log.jsonl`（现网那份，1028831 字节，
  mtime 2026-12-13 20:11:17）。
- `XDG_DATA_HOME=$R ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl
  --retype-audit --retype-unlocated --weights-dir $R` 汇总三行（本轮实测）：

```text
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=65 savable_top3=53
retype_unlocated audited=143 located=65 invalid_keys=3 empty_decode=0 target_missing=75 other=0
```

  `located 41 → 65`，已越过 `#496` 的 `≥45`；`target_missing` 99 → 75；`audited=143` 未变。
- 新落位条目进前 5 的实例（`docs/verification/b115.md` §3.4 同一份审计输出）：
  `retype\tbucket=redo\tbefore=henxiang\tafter=hengxiang\tof=127\tkeys=hengxiang\ttext=横向\trank=1`、
  `...before=zhenyi\tafter=zhengyi\tof=637\tkeys=zhengyi\ttext=争议\trank=1`。
- 分桶表在 `docs/verification/b79.md` §2：桶计数 `user_only=95`、`dict_present=0`、`outside=4`，相加 99。
  本轮不重做分桶，只核这张表还在 main 上、行数没少。
- 本单不改实现：`src/`、`data/`、`VERSION`、`build/m9-weights/` 一行不动，二进制就是 main。

## 要做

1. 在 detached worktree（`git worktree add -q --detach <目录> origin/main`）里 `./scripts/build.sh`，
   确认 `VERSION` 读出 0.3.28、退出码 0。**不要用主工作区的 `build/`**，那里可能残留别的分支产物。
2. 同一棵树、同一份日志上跑 `--retype-audit --retype-unlocated`（两个开关一起给），把三行汇总原样抄进 §3。
3. 用同一份输出 `grep -E '\trank=([0-4])$'`，数出 `rank<=4` 的条数，并挑 2 条贴原文（证明「新落位里 ≥1 条进前 5」）。
4. 对 `$R` 跑 `--mode full --weights-dir $R` 与 `--mode full --weights-dir $R --holdout 0.2`，
   各贴 `commits=`/`events=`/`miss_parse=` 行，与 `docs/verification/m9f-r2.md` §3.4/§3.5 对照，
   说明 full / holdout 不比 main 差（两处都是 main 自己，属自证，但要有原始行）。
5. `git show origin/main:docs/verification/b79.md | grep -c '^|'` 与桶计数三行一起贴进 §3，核 99 行没少。
6. 逐条对照 `#496` 的判据写 `## 4. 结论`；`## 5. 关闭结论` 明写「可以关闭 #496」，
   并注明 `p99` 一项因本机常驻负载（`cat /proc/pressure/cpu`/`io` + `uptime`）只记录、不作判据。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`VERSION`、`build/m9-weights/`、`tests/`；本单是纯证据单，动了代码即判废。
- 文档里不写 `/home/<用户>/` 形式的家目录绝对路径（CI `lint` 会红），用 `$HOME/...` 或 `~/.local/...`。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 不按串特判、不改审计口径（`audited` / `savable` / `located` 的算法）；数字不达标就照实写不达标。
- 不重跑 b79 的分桶表，也不许改 `docs/verification/b79.md`。

## 交付物

- `docs/verification/b116.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `sha256sum $R/huixin/learning/weights.tsv` 的原文；
  - `./scripts/build.sh` 末尾 8 行 + `cat VERSION` 一行；
  - `retype_audit` / `retype_audit_savable` / `retype_unlocated` 三行；
  - `rank<=4` 的计数命令与两条明细原文；
  - full 与 holdout 的 `commits=`/`events=`/`miss_parse=` 行；
  - `b79.md` 的表格行数输出。
- `## 4. 结论` 逐条核对，`## 5. 关闭结论` 写清 `#496` 可关。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 2 次。第 3 次 Bash 之前先把 `docs/verification/b116.md` 的五节骨架与口径写出来，
第 8 次 Bash 之前必须跑完 `--retype-audit` 并把三行汇总落进 `## 3. 原始输出`；收尾必须给真实输出，
不许只写「自动项全过」。到预算没做完就照实写现状，不硬撑。
