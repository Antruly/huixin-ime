# 任务：复核 #507 两个症状并关闭（b114，Closes #507）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#507`（B81）开了很久，原报两条症状：`yigu`/`ygu` 选过「一股」后简拼 `yg` 里它仍排第 22；
`my` 选过「没有」后第一条仍是「密钥」。b81/b95 的会话级置顶与旧目标抑制落地后，
两条在**当前 main** 上都已经好了。本单只做一件事：把两条症状逐条复测，原始输出写成关闭证据。
不改实现。

## 已核实事实

- `origin/main = 2ebdc87`（`VERSION` 0.3.28，开工先 `cat VERSION` 现读）。
- 2026-12-14 在 `703c175` 的 detached worktree 上实测（二进制只用这棵树编出来的，
  主工作区 `build/` 可能残留别的分支产物）：

```text
$ ./build/huixin-xrep-probe
xrep: full=yigu pick=一股 then abbrev=yg rank_after=1 ok=1
xrep: abbrev=yg picked_rank=1 suppressed=一个 w_before=0.0000 w_after=0.1500 ok=1
xrep: full_key_unaffected keys=yigu rank=0 same_as_before=1 ok=1
xrep: no_cross_keys keys=zg rank=0 unchanged=1 ok=1
xrep: cold_start pick=yigu->一股 file=1 yg_rank=0 ok=1
xrep: cold_start_slot pick=yigu->一股 file=1 yg_rank=0 ok=1
xrep: cold_start_my my->没有 file=1 same=1 retype_row=1 miyao_rank=1 my_top=没有 ok=1
total=7 pass=7 fail=0
```

- 同一棵树、**默认数据根**（`~/.local/share/huixin`，即用户现网学习表
  `learning/weights.tsv` sha256 `82dd9e9b76807eadff8a9fdcd2281929e2d4bffd4884cecf3eb5a162881ba899`）实测：

```text
$ ./build/huixin-probe --keys yg | grep 一股
0	一股	correction=false	rule=-	source=yg
$ ./build/huixin-probe --keys my | head -3
0	密钥	correction=false	rule=-	source=my
1	没有	correction=false	rule=-	source=my
2	美元	correction=false	rule=-	source=my
```

- `huixin-xrep-probe` 会自己在临时根里预置 `my → 密钥 0.9000`（`tools/xrep_probe.cpp`
  `runColdStartRetype`），所以 `cold_start_my` 那条有区分度：纠正没生效时第一条会是「密钥」。
- 判定线（照 `#507` 原文）：
  A. 选过「一股」后，简拼 `yg` 必须置顶「一股」（同会话当场 + 新实例读回都算）；
  B. 上屏「密钥」→ 退格删掉 → 重打 `my` 选「没有」→ 再打 `my`，第一条必须是「没有」，
     且「密钥」仍在候选表内（只降位不删）。

## 要做

1. **第 10 分钟前**建 `docs/verification/b114.md` 骨架（七节标题 + 口径写满），再跑命令。
2. `git worktree add -q --detach $W origin/main`，在该树 `./scripts/build.sh`；
   二进制与输出全部来自这棵树。
3. 跑 `./build/huixin-xrep-probe`，原文贴 `total=` 行与 7 条逐行输出（含 `cold_start`、
   `cold_start_my`）。若某行与上面「已核实事实」不同，把实测行原样贴出，不许照抄。
4. 默认数据根跑 `--keys yg`（`grep 一股`，带行首名次）与 `--keys my` 前 3 行，贴原始输出；
   同时贴 `sha256sum ~/.local/share/huixin/learning/weights.tsv`，标明这与用户现网学习表同一份。
5. 补一条**冷启动**对照（空 `XDG_DATA_HOME`）的 `--keys yg | grep 一股`，说明没有学习表时
   它的名次（只作背景，不是判据）。
6. 结论逐条给 A/B 判定，并说明 `#507` 是否可关闭；不许写「应该可以」。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`VERSION`：本单只补证据，相关实现已在 main。
- 不动 `tools/xrep_probe.cpp` 的预置权重与夹具（改了就没有区分度）。
- 不用仓库外一次性脚本；只用 `build/huixin-*` 与 `grep`/`head`/`sha256sum`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b114.md`：
  - `## 1. 口径`：两套数据根（默认 / 空根）、名次 0 起算、命令；
  - `## 3. 原始输出`：`./scripts/build.sh` 末尾 8 行、`xrep-probe` 全部 8 行、
    默认根 `--keys yg` 的「一股」行、`--keys my` 前 3 行、两处 `sha256sum`、空根对照行；
  - `## 4. 结论`：A/B 逐条判定 + 与 `#507` 原文症状对照；
  - `## 5.` 写明关闭结论；若有任一条不成立，写明差在哪、交回哪张单。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 2 次。**第 3 次 Bash 之前必须写出 `docs/verification/b114.md` 骨架**，
第 8 次之前必须跑完三条命令并把原始行填进文档。本单没有 `src/` 改动要读，
命令跑完就收尾，不许在仓库里翻实现。

## 第 2 轮（判退 PR #693，2026-12-14）

判退原因只有一条：CI `lint` 的 docs 路径脱敏红（job 151632140173）。
`docs/verification/b114.md` 第 28/29/79/80 行写了家目录点目录绝对路径：

```text
28:- 默认根学习表：`/home/zwy/.local/share/huixin/learning/weights.tsv`，即用户现网这一份。
29:- 空根：`/home/zwy/.hermes/cache/scratch/tmp.dVz90jIXUo`（一次 `mktemp -d`，仅本次有效）。
79:sha_before=82dd9e9b…  /home/zwy/.local/share/huixin/learning/weights.tsv
80:sha_after=82dd9e9b…  /home/zwy/.local/share/huixin/learning/weights.tsv
```

lint 只放行 `~/.local/opt/huixin-deps/` 与 `~/.local/share/qingjian/`；b84-r6 也是因把 scratch
绝对路径写进 docs 被判退。

其余判据审查侧已在 detached 于 `c5910fc` 的 worktree 全部复核成立，不必重做：
`build_exit=0`、`huixin-ime_0.3.28_amd64.deb` 出包、`check-deb` `total=36 pass=36 fail=0`、
`xrep-probe` `total=7 pass=7 fail=0`、默认根 `--keys yg` = `0 一股`、空根 `40 一股`、
`--keys my` = `0 密钥 / 1 没有 / 2 美元`、`weights.tsv` 前后 sha256 均 `82dd9e9b…a899`。
A、B 两条判定成立。

### 第 2 轮要做

1. 只改上面 4 行：
   - 28 行路径写 `$HOME/.local/share/huixin/learning/weights.tsv`；
   - 29 行不写具体临时路径，写 `$(mktemp -d)` 即可；
   - 79/80 行 sha 值原样保留，路径写 `~/.local/share/huixin/learning/weights.tsv`，
     并在 §3.5 加一句「输出里的家目录已脱敏，sha 值原样」。
2. 提交前本地复现 lint，必须无输出：

   ```bash
   git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs | grep -vE '\.local/opt/huixin-deps/|\.local/share/qingjian/'
   ```

3. 不得重写 §3 其余输出、§4 结论、§5 关闭结论里的数字；不得改 `src/`、`data/`、`VERSION`。
