# 任务：学过的词要能进候选——简拼表接学习数据（task-b73-r2，closes: no）

Refs #183 / #467。b73 判死「改切分代价」这一路（PR 已关，分析见下），本单换拆法：
**不动切分 DP、不动排序权重**，把学习数据里已有的词接进简拼（首字母）候选生成。
只做这一件；DP 剪枝重做、词库文本增删、其它 miss 都不在本单。

## 已核实事实（`origin/main = 6f9bce2`，`VERSION=0.2.47`，2026-12-12 06:4x 本机实跑）

从 `origin/main` 新建独立 worktree、`./scripts/build.sh` 通过后重跑：

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full \
    --holdout 0.2 --weights-dir build/m9-weights --miss-audit
commits=554 top1=0.883 top3=0.939 mrr=0.916 avg_rank=0.890 miss=7
events=561 top1_all=0.872 top3_all=0.927 mrr_all=0.904
avg_rank_located=0.890
miss_parse=6 miss_dict=1 miss_truncated=0
key=dyg	target=第一个	cat=parse	dict=miss	nbest=1	triple=-
key=xuxy	target=虚席以待	cat=parse	dict=miss	nbest=-1	triple=-
key=dyg	target=第一个	cat=parse	dict=miss	nbest=1	triple=-
key=zuiyo	target=最优	cat=rank	dict=hit	nbest=-1	triple=最优
key=tognc	target=通常	cat=parse	dict=hit	nbest=-1	triple=通常
key=wurzs	target=无人值守	cat=parse	dict=miss	nbest=-1	triple=-
key=wrzs	target=无人值守	cat=parse	dict=miss	nbest=-1	triple=-
```

`--report` 绝对数（判据用这些）：

```text
holdout: rows=588  full_rank==0=490  <=2=522  <0=8   avg_rank=0.890
full   : rows=2941 full_rank==0=2780 <=2=2828 <0=33  avg_rank=0.136
```

三条硬事实（b73 单已验、可直接当下限用）：

- `./build/huixin-probe --keys wrzs` 出 61 条候选，「无人值守」不在其中（`grep -c` = 0）；
  `--keys wurzs` 同样为 0。
- `--keys "wu'ren'zhi'shou"`、`--keys "w'ren'zhi'shou"`、`--keys "w'r'z'shou"` 第 0 条都是「无人值守」
  ——解码侧通，缺的是生成。
- 放开切分代价救不回来：`wrzs` 放开后有 3495 种整串切法、`wurzs` 3361 种，目标 rank=-1；
  代价降到 0 再按音节频次重排，切法 3794 / 3840，目标只到第 38 / 17 位，而
  `kMaxSegmentVariants = 8`（`src/pinyin_core.cpp:71`）；同时 `fabyu → 发布于` 从第 1 掉到第 5。

本轮新查到的缺口（本单就修这处）：

- `build/m9-weights/learning/weights.tsv` 里已经有这几行（同一批 `import`）：
  `wrzs → 无人值守 1.0000`、`wurenzhishou → 无人值守 1.0000`、`wurzs → 无人值守 1.0000`；
  `~/.local/share/qingjian/learning/user.tsv` 也有 `无人值守	2`。**词是学过的，权重也有，就是生成不出来。**
- `buildDictionaries()`（`src/pinyin_core.cpp:347` 起）的简拼表只遍历
  `dict->trie(libime::PinyinDictionary::SystemDict)`，收 2–4 字、音节数等于字数的词形；
  学习数据一条都没进来（同函数末尾注释留着「用户词库将来带词频时不用再改这里」）。
- `miss-audit` 里 `wrzs` / `wurzs` 都标 `dict=miss`，与上面两条一致：系统词库里没有这个词，
  简拼表自然没有它，候选表也就永远生成不出来。

## 要做

在 `buildDictionaries()` 之后（或之内）把**学过的词**并进简拼表 `AbbrevIndex`：

- 数据源：加载期从学习目录读 pattern→目标词（`weights.tsv` 同格式，主工作区在
  `build/m9-weights/learning/weights.tsv`，真机在 `~/.local/share/qingjian/learning/`）。
- 只有能确定读音的目标词才入表：同一次学习里同时存在**全拼 pattern**（如 `wurenzhishou`）时，
  用它切音节、生成首字母键（`wrzs`）；拿不到全拼的就跳过，不许猜读音。
- 同一个首字母键下的词条与系统词库的合并排序沿用现有规则（prob 降序、文本升序），
  学过的词带着它的学习权重进 `AbbrevForm.prob`。
- 只在构造/重载期建表，**不在 keyEvent 里做 IO 或大分配**（这是硬规则 6）。

三条硬要求：

1. 条数收口：`kMaxAbbrevSupplements = 128`、`kMaxAbbrevKeys = 6`、`kMinAbbrevKeys = 2` 这些上限先照用；
   实测命中暴涨就再收窄，不许让常用串的候选长度失控。
2. 合法拼音串的候选与顺序不许变（`splitValid()` 为真就不进这条路）。
3. 不许改 `--holdout` 比例、门槛数字、评测口径。

## 判据（绝对条数为主，逐条贴原始行）

1. `wrzs`、`wurzs` 两串的「无人值守」都出现在候选表，**≥1 条进第 1、两条都进前 5**。
2. holdout `--report`：`full_rank==0 ≥ 490`、`<=2 ≥ 522`、`<0 ≤ 8`。
3. full `--report`：`full_rank==0 ≥ 2780`、`<=2 ≥ 2828`、`<0 ≤ 33`、`avg_rank ≤ 0.136`；holdout `avg_rank ≤ 0.890`。
4. 逐行 worse = 0：`main` 上 `0 ≤ rank ≤ 2` 的同一 `keys+text`，改动后必须仍在 `≤ 2`；有位移就逐条列出。
5. `huixin-perf-probe --log ... --repeat 3` 最差一轮 p99 ≤ 8.00 ms；**测前 `uptime` 确认 load average < 1、
   无并行构建/回放**，并贴同机 `main` 的同一命令作对照。机器忙就别采信，换时间重测。
6. 常用串不回归：`nishi`、`nihao`、`womende`、`zhexie`、`ji'an`、`jian'`、`dal`、`dale` 等 20 条以上
   `--keys` 输出与改动前逐字节相同。

## 判死条件（省时间用）

两轮之内（每轮改码 + 重跑判据 1–4）判据 1 仍做不到，就**停手交判死文档**：写明学习词条的读取条数、
入表条数、目标在候选表的名次、卡在读音缺失还是条数截断，不再动 DP、不再动排序权重。

## 硬节奏

1. 第 1 次写文件在第 10 次 Bash 之前：先建 `docs/verification/b73-r2.md` 骨架
   （§1 口径、§2 机理、§3 原始输出、§4 改动与效果、§5 没做到的事）。
2. 先把 §3 的基线整行与 `--report` 绝对数贴进去，再动代码。
3. 改完立刻 `./scripts/build.sh`，再重跑两条探针、两份 `--report`、`--miss-audit`、perf。
4. 预算用完还没达标：数字落进文档，写清差多少、下一步该动哪里。

## 不许

- 不许改 `Corrector::segments()` 的代价函数或剪枝（b73 已判死）。
- 不许调排序权重、不许改词库文本内容、不许碰 `variants()`。
- 不许为凑数把事件从分母剔除，不许改 `--holdout` 比例或门槛。
- 不执行 `git push` / `gh pr create` / `gh pr merge` / `git switch main`；
  不跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/`。
- 不改 `~/.local/share/qingjian/records/input-log.jsonl`（真实语料，只读）。
- 文档、注释、提交信息里不出现任何代理 / IDE 工具名。

## 交付物

- `docs/verification/b73-r2.md`（五节齐全，§3 全是原始输出，不许用省略号截断目标附近）。
- `wrzs`、`wurzs` 改动前后的 `huixin-probe --keys` 完整输出的对应片段（目标那一行必须在）。
- `./scripts/build.sh` 与 `./scripts/build.sh --deb` 末 8 行；`./scripts/check-delivery.sh origin/main` 退出码。
- 动 `src/` 必须同时改 `VERSION`（`0.2.47` → `0.2.48`，第三位 +1）。

## 交付状态

closes: no
