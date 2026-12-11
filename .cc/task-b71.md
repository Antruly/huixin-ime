# 任务：解析类 miss 6 条逐条判因 + 落地一处容错切分（task-b71，closes: no）

Refs #183。`#183` 的门禁是 `miss_parse+miss_dict ≤ 5`。本单量到 `miss_parse=6 miss_dict=1`，
先把这 6 条判清，再只动**一处**解析容错，让 `miss_parse` 至少 −2。不改排序、不改评测口径。

## 已核实事实（本机 `origin/main` = `e23e473`，`VERSION=0.2.46`，2026-12-12 03:4x）

基线命令与整行输出（原样贴进文档 §3）：

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full \
    --holdout 0.2 --weights-dir build/m9-weights --miss-audit
key=dyg	target=第一个	cat=parse	dict=miss	nbest=1	triple=-
key=xuxy	target=虚席以待	cat=parse	dict=miss	nbest=-1	triple=-
key=dyg	target=第一个	cat=parse	dict=miss	nbest=1	triple=-
key=tognc	target=通常	cat=parse	dict=hit	nbest=-1	triple=通常
key=wurzs	target=无人值守	cat=parse	dict=miss	nbest=-1	triple=-
key=wrzs	target=无人值守	cat=parse	dict=miss	nbest=-1	triple=-
miss_parse=6 miss_dict=1 miss_truncated=0
```

再看整行尾部：`commits=554 top1=0.865 top3=0.933 mrr=0.904 avg_rank=0.939 miss=7`、
`miss_parse=6 miss_dict=1 miss_truncated=0`。日志会随打字增长，重跑后以实跑为准并注明差异。

六条可归成三类，别当成六个独立 bug：

- **纯首字母**：`dyg` → `第一个`（`d i y i g e` 的首字母），出现 2 次，`nbest=1` 说明宽解能解到，
  只是严格切分不通、且纠错通道没把它捞回来。
- **缺 / 多一个 `u`**：`wrzs`、`wurzs` → `无人值守`（`wu ren zhi shou`）。一个是省了 `u`，
  一个是多打了一个 `u`，两条打的是同一个词。
- **相邻字母换位**：`tognc` → `通常`（`tong` 的后两个字母打成 `og`，后面 `c` 是 `chang` 的简拼），
  `dict=hit` 说明词条在库，纯粹是切分没容错。
- `xuxy` → `虚席以待` 单独看：`nbest=-1`、`dict=miss`，宽解也解不到，落在词库外，见 §5。

工具现成：`tools/replay.cpp:476` 的 `--miss-audit` 只打判因、不进按键路径；`cat` 判定在
`tools/replay.cpp:1102` 附近，四类互斥。改解析前先读 `src/` 里现有的纠错/宽解入口，别另起一套。

## 硬节奏（违反即停）

1. **第 1 次写文件必须在第 10 次 Bash 之前**：先 `Write` 建 `docs/verification/b71.md`，
   含标题、基线命令与整行输出、6 条表空表头、§5 空节。
2. 每判清 2 条就 `Edit` 填进表，不许攒到最后一次写。
3. 判因表填完再动代码；代码只改一处，改完立刻 `./scripts/build.sh` + 重跑基线，两次整行输出都贴。
4. 预算用完还在分析 → 立刻把已有判因落进文档，写清「哪几条没判清、缺什么证据」。

## 要做

1. 文档 §2 给一张 6 行表，列固定：`key` / `目标` / `全拼读音` / `首字母串` / `差在哪一步`
   （`严格切分 | 纠错通道 | 词库外`）/ 一行判语。
2. 文档 §3 贴：基线命令 + 整行输出、`--miss-audit` 原始 6 行、`./scripts/build.sh` 末 8 行。
3. 选**一处**最小改动落地（只挑 §2 里能救回 ≥2 条的那一类）：
   - 纯首字母：让严格切分后再走一次「全首字母 → 全拼候选」，
   - 或换位容错：相邻两字母互换一次的候选重切（只试 1 次互换，不排列组合）。
   改动必须写明「改了哪个函数、哪一行、为什么只救这一类」。
4. 改完重跑基线，贴改动后的整行输出，写明 `miss_parse` 从 6 变成几、`top1` 有没有掉。
   **掉了就回退并在文档里写明回退原因**，不许带着退化提交。
5. 动 `src/` 必须同时改 `VERSION`（第三位 +1）。结尾写「本单没做到的事」。

## 不许

- 不许改评测口径、不许改门槛数字、不许为凑数把这 6 条从分母里剔掉。
- 不许一次动两处以上逻辑；不许调排序权重（那是 b70 的范围）。
- 不执行 `git push`、`gh pr create`、`gh pr merge`、`git switch main`；
  不许跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不许动 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名。
- 不改 `~/.local/share/qingjian/records/input-log.jsonl`（那是真实语料，只读）。

## 交付物

- `docs/verification/b71.md`：§1 口径、§2 6 行判因表、§3 原始输出、§4 改动与效果、§5 没做到的事。
- 一处解析改动（若判定不值得改，就只交文档并写明为什么六条都不可救——这也是合格结论）。
- `./scripts/build.sh` 与 `./scripts/build.sh --deb` 的末 8 行。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**
