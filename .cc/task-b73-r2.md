# 任务：学过的词要能进候选——简拼表接学习数据（task-b73-r2 第 2 轮，closes: no）

Refs #183 / #467。第 1 轮（PR #481，已打回）只加了 `AbbrevForm::learned` / `promote` 两个字段，
`src/*.cpp` 零改动，验收文档 §3/§4/§5 全是「（待填）」，判据 1 实测仍是 0 条。
本轮**只做这一处落位**，代码与原始输出一起交；做不到就按「判死」交文档，不许只交字段和空文档。

## 已核实事实（`origin/main = 8039d30`，`VERSION=0.2.48`，2026-12-12 09:0x 本机实跑）

- 缺口在生成侧，不在解码侧。`wrzs` / `wurzs` 的「无人值守」在候选表里 0 条：

  ```text
  $ ./build/huixin-probe --keys wrzs | grep -c 无人值守
  0
  $ ./build/huixin-probe --keys wurzs | grep -c 无人值守
  0
  $ ./build/huixin-probe --keys wrzs | tail -2
  59	温柔只是	correction=false	rule=-	source=wrzs
  60	我日照市	correction=false	rule=-	source=wrzs
  ```

- 词是学过的，权重也在。本机 `~/.local/share/huixin/learning/weights.tsv`（`huixin-probe` 用的默认数据根）
  第 1449 行 `wrzs → 无人值守 1.0000`、第 1456 行 `wurzs → 无人值守 1.0000`；同文件另有全拼 pattern
  `wurenzhishou → 无人值守 1.0000`。`build/m9-weights/learning/weights.tsv` 第 1589 / 1597 行同款。
- 数据根与读取口都在 `PinyinCore` 里：`dataHome()`＝`$XDG_DATA_HOME/huixin` 或 `~/.local/share/huixin`
  （`src/pinyin_core.cpp:283`），构造末尾的 `loadBigram()` 已经在读 `<数据根>/learning/ngram.tsv`
  （`pinyin_core.cpp:720-738`）。`huixin-probe` 用默认数据根构造 `PinyinCore`（`tools/probe.cpp:205`），
  表建对了探针当场就能看到，不用另加开关。
- 简拼表：`buildDictionaries()` 在 `src/pinyin_core.cpp:349`，只遍历 `dict->trie(SystemDict)`；
  入表在 `:408`（`AbbrevForm{word, prob}` 两参构造），排定在 `:420-434`（prob 降序、文本升序、按文本去重）。
- 补档追加在 `pinyin_core.cpp:1538-1580`：**只往 `cache_` 尾部追加，从不插到已有候选之前**，
  上限 `kMaxAbbrevSupplements=128`（`:266`）、`kMinAbbrevKeys=2` / `kMaxAbbrevKeys=6`（`:269-270`）。
  光把词并进表，目标只能落在尾部，进不了第 1——前置规则必须在这里显式写。
- 上一轮留下的两个字段在 main 上没人用（`grep -rn promote src/` 只有 `pinyin_core.h:52` 那条声明）。
  本轮要么填上并读起来，要么删掉，不留死字段。

基线（本机 `origin/main` 干净 worktree 构建后实跑，判据按它写）：

```text
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full \
    --weights-dir <主工作区>/build/m9-weights --report
full   : rows=2941 rank0=2780 <=2=2828 <0=33  avg_rank_located=0.136  top1_all=0.976 top3_all=0.993

$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full \
    --holdout 0.2 --weights-dir <主工作区>/build/m9-weights --report
holdout: rows=588  rank0=490  <=2=522  <0=8   commits=554 top1=0.883 top3=0.939 avg_rank=0.890
```

`--keys` 常用串基线（同一份 main 构建 `| md5sum` 取前 12 位，改完必须逐条相同）：

```text
nishi 1de1ffffc700   nihao 0c43262a9841   womende f5c8fa0d96e4   zhexie 73127f3b3fba
ji'an 02e7c461fbdf   jian' 46b262bff5fc   dal d7cfcf60fabb       dale c6f4d1f3e3ca
zg e35a685fad33      smde 93c51c9997a6    yigu 3cc9e01596d9      chul f475bec0f735
haiy 42a642a03f5c    jius 470a3619498c    gztai 5e2173aba7fb     zuijin f3e6f40b9f9f
women 74649482ec76   zhege d2bf0b88acab   shenme a3ab20b1b7d0    shangci 827afb651890
fabyu 2b8bbd39abb9
```

## 要做

1. 构造期把学过的词并进简拼表：`PinyinCore` 构造里、`buildDictionaries()` 之后读
   `<数据根>/learning/weights.tsv`（与 `loadBigram()` 同一个根、同一个时机），只取正权重行。
   同一个目标词必须**同时**有一条全拼 pattern（如 `wurenzhishou`）能按音节切开、音节数等于字数，
   才按首字母生成简拼键（`wrzs`）入表；拿不到全拼的跳过，不许猜读音、不许按单字表拼。
2. 入表词形 `prob` 带学习权重（> 0）、`learned = true`；同键内继续 prob 降序、文本升序，
   与系统词形混排，按文本去重（学过的词形优先保留）。
3. 前置规则：允许把学过的词形放到候选表最前面，但只在「该键下这条学习词形权重最高且 ≥ 0.5」
   「候选表原本没有它」时前置；每键最多前置 1 条，其余仍走尾部补档。前置之后
   `wrzs` / `wurzs` 第 1 条都必须是「无人值守」。
4. 只在构造/重载期建表，`keyEvent` 路径只查内存（硬规则 6）。读盘失败、文件缺失、坏行都只记数，
   不影响启动。条数收口：沿用 `kMaxAbbrevSupplements=128` / `kMinAbbrevKeys=2` / `kMaxAbbrevKeys=6`，
   学习词形另设硬上限（每键前置 ≤ 1、非前置 ≤ 8）；实测常用串候选暴涨就再收窄。
5. 不许压掉已有逻辑：合法拼音串（`Corrector::isValidPinyin()` 为真）不进这条路，
   已在候选表里的不重复追加，`cache_` 与 `ranked_` 必须继续同长。
6. 启动日志加一行计数（读了几条权重、入表几个键几条词形、跳过几条缺全拼），供验收贴原始行。

## 判据（逐条贴原始行，缺一条就判否）

1. `wrzs`、`wurzs` 两串里「无人值守」都在候选表，两条都进**前 5**、≥ 1 条第 1；
   贴完整 `--keys` 输出里目标那一行及前后各 3 行原文。
2. holdout `--report`：`rank0 ≥ 490`、`<=2 ≥ 522`、`<0 ≤ 8`、`avg_rank ≤ 0.890`。
3. full `--report`：`rank0 ≥ 2780`、`<=2 ≥ 2828`、`<0 ≤ 33`、`avg_rank_located ≤ 0.136`。
4. 逐行 worse = 0：main 上 `0 ≤ full_rank ≤ 2` 的同一 `keys+text`，改后仍 `≤ 2`；
   有位移逐条列出（keys / text / 前 → 后）。两份 `--report` tsv 按行比，贴 `--report-diff` 原始输出。
5. 上面 21 条常用串 `--keys` 输出与 main 逐条 md5 相同，两份对照表一起贴。
6. `huixin-perf-probe --log ... --repeat 3` 最差一轮 p99 ≤ 8.00 ms；测前 `uptime` 确认
   load average < 1、无并行构建/回放，并贴同机 main 的同一条命令作对照。机器忙就换时间重测，忙机数字不采信。
7. `./scripts/build.sh`、`./scripts/build.sh --deb`、`./scripts/check-deb.sh build/huixin-ime_*.deb`、
   `./scripts/check-delivery.sh origin/main` 全过，退出码 0。

## 判死条件（省时间用）

实现落地后第 3 次 `--keys wrzs` 仍看不到「无人值守」，或判据 1 的前 5 做不到，就停手交判死文档：
写清读到的权重条数、入表的键数/词形数、跳过原因分布（缺全拼 / 音节数不符 / 键超长 / 超上限）、
目标实际名次、卡在生成还是前置。不再动 DP、不再动排序权重。

## 硬节奏

1. 第 1 次写文件在第 10 次 Bash 之前：先建 `docs/verification/b73-r2.md`，把上面基线整行与
   `--report` 绝对数贴进 §3，再动代码。
2. 第 15 轮前 `src/pinyin_core.cpp` 必须已有改动（新增读取/入表函数 + 调用点），并用 `grep -n` 贴出来。
3. 第 25 轮前 `./build/huixin-probe --keys wrzs | head -3` 必须出现「无人值守」；做不到按判死条件走。
4. 第 60 轮前判据 1–3 的数字必须落地。交单前文档五节全部填满，出现「（待填）」视为没交。
5. 预算用完还没达标：数字落进文档，写清差多少、下一步该动哪里。

## 不许

- 不许改 `Corrector::segments()` 的代价函数或剪枝（b73 已判死：放开后 3495 / 3361 种切法，
  目标只到第 38 / 17 位，且 `fabyu → 发布于` 从第 1 掉到第 5）。
- 不许调排序权重、不许改词库文本、不许碰 `variants()`、不许改 `--holdout` 比例与门槛。
- 不许把事件从分母剔除，不许为了让比率好看跳样本。
- 不许在验收文档里用省略号截断目标附近的输出。
- 不执行 `git push` / `gh pr create` / `gh pr merge` / `git switch main`；
  不跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不动 `~/.config/fcitx5/`。
- 不改 `~/.local/share/qingjian/records/input-log.jsonl`（真实语料，只读）。
- 文档、注释、提交信息里不出现任何代理 / IDE 工具名。

## 交付物

- `src/pinyin_core.cpp`（必要时 `pinyin_core.h`）改动 + `VERSION` 第三位 +1（`0.2.48` → `0.2.49`）。
- `docs/verification/b73-r2.md` 五节齐全（§1 口径、§2 机理、§3 原始输出、§4 改动与效果、§5 没做到的事）。
- PR 正文带 `total=` 或 `commits=` 原始行。

## 预算

最多 120 轮，构建最多 4 次。第 15 轮前改过 `src/`，第 25 轮前 `--keys wrzs` 见目标，
第 60 轮前判据 1–3 数字落地；到预算还没做到就交文档，不硬撑。

## 交付状态

closes: no
