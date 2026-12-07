你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md、`.github/issues/M9.md`（issue #53 全文）与 `docs/verification/m9c.md`。

# 任务：M9-d 二轮：修 miss 口径、补验收文件、收口 miss_dict

closes: no

上一版 PR #83（commit `844cb54`）的「按 pattern 补已学目标」方向保留，不要推倒。审查在独立 worktree
里重跑（`huixin-import` 导到 `build/m9-weights` 后跑）：

```
base    commits=2797 top1=0.754 top3=0.925 avg_rank=0.965 miss=139
full    commits=2881 top1=0.944 top3=0.972 avg_rank=0.239 miss=55
        miss_parse=19 miss_dict=36 miss_truncated=0
holdout 0.2         top1=0.847
holdout+excl-known  top1=0.676  skipped_known=388（0.661）evaluated=199
session-probe total=15 pass=15 fail=0      perf p99=2.03ms
```

打回原因：

1. `miss` 55 > 54，`miss_dict` 36 > 10（任务单硬指标，两条都不达标）；
2. `docs/verification/m9d.md`、`m9d-miss.md` 没写，分桶计数与原始输出全缺；
3. miss 的统计口径有一处系统性错判，不先修，剩下那 1 行永远修不到。

## 一、先修口径（审查已核实）

55 行 miss 里有 30 行的日志是 `"source":"raw"`、`index` 为 null，即**回车原样上屏**：
`api→api`、`qingjian→qingjian`、`ci→ci`、`linux→linux`、`waijian→waijian`。这些字符串本来就不会
出现在候选里（`Corrector::isValidPinyin(keys)` 为真时连裸串候选都不加），而引擎的回车路径
`commitString(session->keys())` 恰好就是对的行为。replay 现在把「候选里找不到」一律记 miss，
等于让 `miss_dict` 永远压不下去。

按日志里的 `source` 分档，`tools/replay.cpp` 里改：

- `raw`：判 `text == keys`；相等记 `raw_hit`，不等记 `raw_miss`。**不计入 `commits` 分母，不计 miss。**
- `english` / `emoji` / `word`：单列 `other_hit` / `other_miss`，同样不进 `commits` 与 miss；
  文档里写明「这些路径不经过候选列表」。
- 其余（`sentence` 及没有 source 的老行）：保持现状，进 `commits` / `miss`。

输出里新增 `raw=N hit=N` 与 `other=N hit=N` 两段计数，并在 `docs/verification/m9d.md` 同时给出
**新旧两套数字**（旧口径 miss=55、miss_dict=36、miss_parse=19；新口径各是多少、分母各是多少）。
阶段 issue #53 的门槛数字由人工按新口径确认，你只报数字，不要改 issue。

## 二、剩下的真实缺口

剥离 `raw` / `other` 后未命中的应只剩 19 行 `miss_parse`（整句解码出的句子与用户选的不一致），
例如 `lje→了巨额`、`sigjiao→四个角`、`doujais→都就爱上`、`ui→UI`、`token→token`。逐条看：
能归到纠错规则（`Corrector::isValidPinyin` 判死的串）就补规则并给出改前/改后的候选或解码差异；
归不进去的写进文档，别假装修好。

`miss_dict` 剥离 raw 后剩 12 行左右（`weilianjie→为连接`、`dinshi→但是`、`nio→你噢`、
`soudao→都到`、`jiuma→就吗`、`zuiyoujiu→最悠久`、`xuanbudao→选不到`、`quge→去个`、
`zhutiyem→主题也没` 等）。只允许用 `~/.local/share/qingjian/learning/user-words.tsv` 与
`user.tsv` 补词，不许手写词表，不许把评测段的 `(keys,text)` 灌进词库。每补一个词给出
补词前后 `./build/huixin-probe --keys <串>` 的候选列表 diff。

## 三、硬指标（按新口径重算后报告，旧口径照旧列）

`miss_dict ≤ 10`、三桶加总等于 miss；top1 绝对行数 ≥2653、avg_rank ≤0.240；
`--holdout 0.2` top1 ≥0.847、`--exclude-known` ≥0.676；探针 15/15；p99 ≤8ms。

## 四、当前 55 行明细（审查重跑 `HUIXIN_DEBUG_MISS=1` 的原始输出，别重新导一遍再猜）

| 桶 | keys | text |
|---|---|---|
| miss_parse | lje | 了巨额 |
| miss_dict | weilianjie | 为连接 |
| miss_dict | dinshi | 但是 |
| miss_parse | sigjiao | 四个角 |
| miss_parse | ui | UI |
| miss_dict | api | api |
| miss_dict | zhutiyem | 主题也没 |
| miss_parse | aip | aip |
| miss_dict | pi | pi |
| miss_dict | yum | yum |
| miss_dict | api | api |
| miss_parse | smde | 说明的 |
| miss_parse | doujais | 都就爱上 |
| miss_parse | tiaoydian | 挑一点 |
| miss_parse | token | token |
| miss_dict | api | api |
| miss_dict | ai | ai |
| miss_dict | tam | tam |
| miss_dict | ai | ai |
| miss_dict | tam | tam |
| miss_dict | ai | ai |
| miss_dict | api | api |
| miss_dict | env | env |
| miss_dict | ci | ci |
| miss_dict | lu | lu |
| miss_dict | li | li |
| miss_parse | duoguimk | 多轨模块 |
| miss_dict | rea | rea |
| miss_dict | shijianjingguo | shijianjingguo |
| miss_parse | gogntogn | 个哦概念图哦功能 |
| miss_dict | soudao | 都到 |
| miss_dict | jiuma | 就吗 |
| miss_dict | ci | ci |
| miss_parse | fangs | 🧛‍♂ |
| miss_dict | nio | 你噢 |
| miss_parse | linux | linux |
| miss_dict | qingjian | qingjian |
| miss_dict | zuiyoujiu | 最悠久 |
| miss_dict | qingjian | qingjian |
| miss_dict | waijian | waijian |
| miss_dict | wai | wai |
| miss_dict | jian | jian |
| miss_dict | xuanbudao | 选不到 |
| miss_parse | jaince | jaince |
| miss_dict | waijian | waijian |
| miss_parse | jaingquang | 景区昂 |
| miss_dict | bushi | bushi |
| miss_parse | fangjlai | 放假来 |
| miss_dict | qingjian | qingjian |
| miss_dict | quge | 去个 |
| miss_parse | dygwei | 第一个为 |
| miss_parse | fabyu | 发布于 |
| miss_dict | ci | ci |
| miss_parse | deb | deb |
| miss_parse | linux | linux |

## 允许改动的文件

`src/**`、`tools/**`、`tests/replay/**`、`docs/verification/m9d*.md`、`CMakeLists.txt`、
`VERSION`（第三位 +1，读文件确认，当前 main 是 0.1.16）

**不要**动 `tests/session/cases.tsv`、`data/`、`scripts/`、`.cc/`、`.github/`；
不要推倒 `GlobalLearner::targets` / `PinyinSession::setGlobalTargets` 这条路线；
不要调大 `kMaxTotalCandidates`；留出段的权重语义（只从切分点之前的 commit 重算）不许改。

## 预算

120 轮。前 20 轮内先落一处改动并跑一次 `./scripts/build.sh`；单条输出超过 100 行就重定向到文件。

## 验收（原始输出写进 `docs/verification/m9d.md`，PR 正文贴摘要）

```bash
./scripts/build.sh
./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights --holdout 0.2 --exclude-known
HUIXIN_DEBUG_MISS=1 ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir build/m9-weights 2> build/m9d-miss.tsv
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_*.deb
```

## 硬规则

C++20、4 空格、无制表符；禁止 `fcitx5` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`；
不要 commit/push/开 PR/关 issue；不改已有用例的期望值。
