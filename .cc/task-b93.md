# 任务：混输条目不再抢纠错首条（b93，Closes #578）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b91 中英混输（#577，`b709566`）把「最长合法拼音前缀 + 剩余字母当英文」的结果无条件插到第 1。
整串英文（`issue`、`antruly`）确实救回来了，但敲错串与半拼音串（`fabyu`、`fangjlai`、`yzbcha`、
`jeiduan`、`zuiyoi`）的中文首条被挤到后面，holdout `avg_rank` 0.542 → 0.658。
本单只收窄落位，混输能力保留：`vim` / `npm` / `hello` / `nihaovim` / `vimnihao` 必须继续通过。

## 已核实事实

- 混输判定自 `src/core/pinyin_core.cpp:2055` 的注释起，`bool mixedHit` 在 `:2058`；条件为
  `!Corrector::isValidPinyin(decodeKeys)`、串内无分隔符、`!corrector_->isExplicitTypo(keys_)`、
  `!hasSystemAbbrev(abbrevIndex_, keys_)`、`mixedSplit(decodeKeys, mixed)` 五者同时成立。
- `PinyinSession::mixedSplit()` 在 `src/core/pinyin_core.cpp:1513`，三条路：
  1) `:1535-1553` 最长拼音前缀 + 英文后缀（头 ≥3、尾 ≥3）；
  2) `:1555-1571` 英文前缀 + 拼音后缀；
  3) `:1573-1576` 整串英文（`len<=kMaxEnglishKeys` 且 `!pinyinWantsKeys`）。
- 常量：`kMinPinyinFragment=3`（`:1024`）、`kMinSplitEnglish=3`（`:1028`）、
  `kMaxMixedKeys=24`（`:1031`）、`kMaxEnglishKeys=7`（`:1035`）。
- 落位在 `src/core/pinyin_core.cpp:2349-2369`：`:2363` 的
  `kept.insert(kept.begin(), Candidate{…,"mixed",…})` 固定第 1；`frontLoad` 在 `:2070-2077`
  被 `!mixedHit` 关掉（混输命中时切分/宽松通道不前置）。
- 探针 `tools/mixed_probe.cpp:60-68` 现有 9 例：`vim` / `Vim` / `npm` / `hello` /
  `nihaovim` / `vimnihao` / `nihao` / `zhongguo` / `ji'an`，末行 `total=9 pass=9 fail=0`。
- `huixin-probe --keys` 列序：`序号 \t 文本 \t correction=<0|1> \t rule=<mixed|segment|-…> \t source=<keys>`。
- 本轮实测（`origin/main` = `b709566`，`/tmp` 独立 worktree 全量 `./scripts/build.sh` 退出码 0）：

  ```
  $ for k in fabyu fangjlai yzbcha jeiduan zuiyoi; do ./build/huixin-probe --keys "$k"; done | head -1
  0  fabyu      rule=mixed      （基线 2b8ca2b: 0 发表于）
  0  放jlai     rule=mixed      （基线: 0 放进来）
  0  yzb茶      rule=mixed      （基线: 0 一字不差）
  0  jei段      rule=mixed      （基线: 0 阶段）
  0  最yoi      rule=mixed      （基线: 0 最易哦）
  ```

  `huixin-mixed-probe` 仍 `total=9 pass=9 fail=0`。

- holdout（同一日志 `~/.local/share/qingjian/records/input-log.jsonl`，`--mode full --holdout 0.2`，
  不带 `--weights-dir`）：

  ```
  基线 2b8ca2b : commits=559 top1=0.889 top3=0.945 mrr=0.922 avg_rank=0.542 miss=2
  b709566      : commits=559 top1=0.889 top3=0.945 mrr=0.922 avg_rank=0.658 miss=2
  full_rank==0 行数 512 → 513；0<=full_rank<=2 行数 544 → 545（报表里 -1 表示 miss，不计入）
  --report-diff --col full_rank：moved=11，better=5（antruly、issue×2、jiaosm、zuiyoi），
  worse=6（fangjlai 7→44、fabyu 1→21、dygwei 50→61、zhidign 2→4、yzbcha 0→1、jeiduan 0→1）
  ```

- 现 `VERSION` = `0.3.2`，开工现读后第三位 +1。

## 要做

1. **收窄落位**（`src/core/pinyin_core.cpp:2349-2369`）：插第 1 之前先看候选表里是否已有
   「吃完全部按键的中文候选」（整串解码或纠错给出的条目）。有则不占第 1，把混输条目接在
   中文候选之后、保留 `rule=mixed`；没有才维持第 1。判据用实测定：先按「插入前 `cache_` 里有
   条目」这条最粗的试，若 `vim` / `npm` / `hello` 首条因此掉到后面，就收窄成「首条来自整串解码/纠错
   且 `originIndex_` 指向原串结果」；每一步的实测输出写进文档 §3。
2. **`frontLoad` 解耦**（`:2071`）：混输不再占第 1 时，`frontLoad` 应回到它自己的条件
   （`!Corrector::isValidPinyin` + 长度 + 无分隔符 + 无系统缩写），不要因为 `mixedHit` 继续被关掉。
   纯拼音、缩写、带分隔符串的候选一个字节不许变。
3. **`tools/mixed_probe.cpp` 补 5 条负例**，`want` 取基线首条：
   `fabyu→发表于`、`fangjlai→放进来`、`yzbcha→一字不差`、`jeiduan→阶段`、`zuiyoi→最易哦`；
   末行必须是 `total=14 pass=14 fail=0`。原有 9 例的 keys/want 不许改、不许删。
4. **`docs/verification/b93.md`** 五节齐全：第 1 节口径与工期、第 3 节原始输出、第 4 节逐条结论。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `Corrector` 的存量规则、简拼/缩写路径、标点判定、学习权重、排序打分；不动短语/表情层。
- 不改 `mixed_probe` 原有 9 例的期望值，不许为了让例过而放宽断言。
- 不写盘、不联网；不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 新文件必须注册进 `CMakeLists.txt`；`VERSION` 现读后第三位 +1。

## 交付物

- `src/core/pinyin_core.{h,cpp}`（按需）、`tools/mixed_probe.cpp`、`VERSION`、`CMakeLists.txt`（若加文件）。
- `docs/verification/b93.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `huixin-mixed-probe` 全部行（含 `total=`）；
  - 5 条负例 `./build/huixin-probe --keys <串> | head -3` 的原始行（首条不得含 ASCII 片段）；
  - holdout：基线 `2b8ca2b` 与本分支各一份 `commits/top1/top3/miss/avg_rank` 行，
    `full_rank==0`、`0<=full_rank<=2` 行数（写出 awk 口径），以及
    `huixin-replay --report-diff <a.tsv> <b.tsv> --col full_rank` 全文；
  - `session` / `correction` / `split` / `smartpunct` / `punct` / `fuzzy` 主探针末行；
  - `./scripts/build.sh`、`--deb`、`scripts/check-deb.sh`、`scripts/check-core-purity.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对验收点，未达标的写「未达标，差 X」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 200 轮，Bash 最多 40 次（一次一条命令），构建最多 4 次。

**第 10 分钟前先建 `docs/verification/b93.md` 骨架**（节标题 + 口径写满），再动 `src/`。
交付自检只认 `docs/verification/b93.md` 本轮有改动。

## 验收门槛（硬）

- holdout 同一日志同一分割：`full_rank==0` 绝对行数 ≥ 512、`0<=full_rank<=2` ≥ 544、
  `avg_rank` ≤ 0.542、逐行 `worse=0`（只允许 `rule=english` 命中的 better，即整串英文）；
- 5 条负例 `fabyu` / `fangjlai` / `yzbcha` / `jeiduan` / `zuiyoi` 首条不得含 ASCII 片段；
- 混输正例 `vim` / `Vim` / `npm` / `hello` / `nihaovim` / `vimnihao` 首条不变，
  `huixin-mixed-probe` `total=14 pass=14 fail=0`；
- 主探针 `session` / `correction` / `split` / `smartpunct` / `punct` / `fuzzy` 全绿，
  `./scripts/build.sh`、`--deb` + `check-deb.sh`、`check-core-purity.sh` 全过。
