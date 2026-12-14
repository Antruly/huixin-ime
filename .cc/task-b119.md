# 任务：复核 #451 的 miss_dict 门槛并出处置结论（b119，Refs #451，closes: no）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#451`（B67 合法串宽解回捞）的验收线是 `miss_dict 9 → ≤4`、`full miss 10 → ≤5`、
绝对 top1 不减、`avg_rank ≤ 0.106`、holdout `top1 ≥ 0.866 / top3 ≥ 0.935`、`p99 ≤ 8.00 ms`。
b67 已落地并留档，但 issue 一直没关。审查侧在 `aad9ae8` 上实测功能面已远超门槛，
本轮只补证据与结论，**不改实现**。八条验收线里 `avg_rank ≤ 0.106` 与 `p99 ≤ 8.00 ms`
两条按现网数据达不到（见下），所以本单**不关闭 issue**（`closes: no`），
关闭与否交人按实测决定。

## 已核实事实

- `origin/main = aad9ae8`（`VERSION` 0.3.28）。以下数字是审查侧在 detached worktree
  里 `./scripts/build.sh`（退出码 0）后实测，主工作区 `build/` 不采用。
- 回放日志：`~/.local/share/qingjian/records/input-log.jsonl`（1028831 字节）。
- 权重：`./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights`
  现场生成，输出 `weights=2172 weights_skipped=0 bad_lines=0 ngram=4248 ngram_bad_lines=0`。
- `--mode full --weights-dir build/m9-weights`，当前实测：

```text
session_signals retype=170 retract=14 split=0 evidence_peak=119
commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=2
events=2836 top1_all=0.977 top3_all=0.995 mrr_all=0.986
avg_rank_located=0.132
miss_parse=1 miss_dict=1 miss_truncated=0
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

- 同一次 `--report` 报表（第 7 列 `full_rank`，`awk -F'\t'` 数）：`rows=2941 rank0=2792 <=2=2843 <0=31`。
- `--mode full --holdout 0.2`，当前实测：

```text
commits=560 top1=0.893 top3=0.966 mrr=0.929 avg_rank=0.416 miss=1
events=561 top1_all=0.891 top3_all=0.964 mrr_all=0.927
miss_parse=1 miss_dict=0 miss_truncated=0
raw=27 hit=27
retype=35 retract=3
```

- holdout 报表实测 `rows=588 rank0=516 <=2=558 <0=2`（`commits=560`，分母与 b118 一致）。
- `--miss-audit` 只剩 2 条：`sigjiao → 四个角`（`cat=parse dict=miss nbest=-1`）、
  `nio → 你噢`（`cat=dict dict=miss nbest=2 triple=你哦`）。
- b67 文档列的历史 9 条 `miss_dict` 目标，在 `aad9ae8` 上 `--keys` 实测全部第 0 条：
  `weilianjie→未连接`、`dinshi→但是`、`zhutiyem→主题页面`、`soudao→都到`、`jiuma→舅妈`、
  `zuiyoujiu→最优就`、`xuanbudao→宣布到`、`quge→区隔`；只有 `nio` 的目标是「你噢」，
  第 0 条是「你哦」，目标仍不在候选表。

- p99：本机常驻 Windows VM 与数据库容器，审查侧取数时 `cat /proc/pressure/io` 是
  `full avg10=33.25 avg60=21.62`、`load average: 3.25`；b117 同源码 `main` 实测三次最差 9.34 ms，
  本机 `main` 历史值 9.3–10.6 ms（`docs/verification/b117.md` §3.8）。8.00 ms 线在本机当前负载下
  不成立，必须先贴 `cat /proc/pressure/cpu /proc/pressure/io` 再下结论。
- `avg_rank`：issue 写「不高于 0.106」，当前实测 `avg_rank=0.132`（`avg_rank_located=0.132`、
  `commits=2834`）。0.106 是立项时 `commits=2826` 的旧口径，**这条现在不达**。
  本单只记录实测、不改判据，结论写「未达」。

## 要做

1. detached worktree（建在 `~/.cache/hx-rev-b119/`，别用 `/tmp`——会被清理）里 `./scripts/build.sh`，
   记 `git log --oneline -1`、`cat VERSION`、末尾 8 行与退出码。
2. `huixin-import` 现生成 `build/m9-weights`，跑 `--mode full --weights-dir build/m9-weights` 与
   `--mode full --holdout 0.2`，两条命令各贴整段输出；两份报表用 `awk -F'\t'` 数第 7 列
   （`==0`、`<=2 && >=0`、`<0`），贴 `rows=/rank0=/<=2=/<0=` 四个数。
3. 跑 `--miss-audit` 贴全部行；再对 b67 的 9 条历史目标串逐条 `./build/huixin-probe --keys <串> | head -1`，
   贴 9 行原文，并单独说明 `nio → 你噢` 的现状（第 0 条是什么、目标名次是多少）。
4. 跑 `./build/huixin-perf-probe --log ~/.local/share/qingjian/records/input-log.jsonl --repeat 3` 三次，
   每次整行原样贴；**前面附 `cat /proc/pressure/cpu /proc/pressure/io` 与 `uptime`**。
   超 8.00 ms 时不要写「通过」，写明「功能达标、p99 待空闲窗口」，并给出同机 `main` 的背景值来源。
5. `./scripts/build.sh --deb` + `./scripts/check-deb.sh build/huixin-ime_*.deb`，贴尾行（期望 ≥35/35）。
6. 写 `docs/verification/b119.md`，`## 4. 结论` 里逐条核对 `#451` 的八条验收线（哪几条达、哪条未达、原因）。
   已知两条达不到：`p99 ≤ 8.00 ms`、`avg_rank ≤ 0.106`（现网 0.132）。结论固定写
   「功能面达标（`miss_dict` 1、`full miss` 2、绝对 top1 2792 不减）、`p99` 与 `avg_rank` 未达，
   **不关闭**，交人决定改判据还是等空闲窗口复测」，不许写「可关闭」「已达标」，也不许拿
   「自动项全过」当结论。`逐行 worse=0` 那条不用重跑 b67 前的基线：记录当前报表
   `rows=2941 rank0=2792 <=2=2843 <0=31` 即可。实测与上面任何一个数字不同时，以实测为准并在结论里点明差异。

## 不许

- 不改 `src/`、`data/`、`VERSION`、`.cc/queue.txt`；本单是纯证据单。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`dpkg -i`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不在仓库外写一次性分析脚本；文档、注释、提交信息里不出现代理/IDE 工具名。
- `docs/` 里不写 `/home/<user>/...` 绝对路径（CI `lint` 会红），一律 `~/...` 或 `$HOME/...`。

## 交付物

- `docs/verification/b119.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 构建末尾 8 行 + 退出码；
  - full 与 holdout 两条命令的完整输出；
  - 两份报表的 `rows/rank0/<=2/<0`；
  - `--miss-audit` 全部行 + 9 条 `--keys` 首行；
  - 三次 perf 输出 + `pressure`/`uptime`；
  - `check-deb` 尾行。
- `## 4. 结论` 一节逐条核对验收点，并写处置建议。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 2 次。第 3 次 Bash 调用之前必须写出 `docs/verification/b119.md` 骨架
（节标题 + 命令口径写满），第 8 次之前必须跑完 full 与 holdout 两条命令并把输出填进 §3。

**第 10 分钟前先建 `docs/verification/b119.md` 骨架**，交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
