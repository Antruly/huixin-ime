## 背景

M9 达标后（`docs/verification/m9.md`）唯一没动的召回缺口是 `miss=20`：`miss_parse=11`、`miss_dict=9`。
`miss_parse` 的 11 条都是能看懂的真实敲错（缺元音、相邻键、重复键），却因为「严格切分不过就不解码」
被整条丢掉。用户在真机上打错一个字母就整句没有候选，比排序错更伤体验。

这一单只做这一条：让解析类 miss 进纠错通道。不动排序权重、不动 UI。

## 实测基线（2026-12-09，main `590171e`，VERSION `0.1.41`）

```
$ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
commits=2811 top1=0.967 top3=0.995 mrr=0.982 avg_rank=0.052 miss=20
miss_parse=11 miss_dict=9 miss_truncated=0
raw=97 hit=97
other=8 hit=3
retype=189 retract=17
```

`HUIXIN_DEBUG_MISS=1` 打出的 11 条 `miss_parse`（键 → 目标）：

```
lje → 了巨额      sigjiao → 四个角   smde → 说明的
doujais → 都就爱上  tiaoydian → 挑一点  duoguimk → 多轨模块
gogntogn → 个哦概念图哦功能  jaingquang → 景区昂
fangjlai → 放假来   dygwei → 第一个为   fabyu → 发布于
```

## 已核实事实

- 严格切分在 `src/correction.cpp:171` `Corrector::isValidPinyin()`，实现是 `splitValid()`
  （`src/correction.cpp:188`，逐音节可达性 DP，syllables() 查表）。过不了就 `false`。
- 解码入口 `src/pinyin_core.cpp:459` `PinyinSession::decodeInto()`：
  `if (requireSyllables && !Corrector::isValidPinyin(keys)) return;`——整串直接不解码。
  同文件 `:494` `decodeFuzzy()` 也对变体做同样检查。
- 纠错变体在 `src/correction.cpp:229` `Corrector::variants()`：规则有 delete / insert /
  neighbor，`kMaxVariants=3`，且要求变体自己 `isValidPinyin`。`shouldRepair()`（`:214`）
  在串长 <3 时禁用规则。
- `splitValid()` 只做「真实音节拼起来」的判定，不含任何容错：缺一个字母（`sigjiao` 缺 `e`）、
  多一个字母（`doujais`）、邻键（`jaingquang` 的 `a/i`）都判 false。
- 修完必须不回退 M9 的硬指标，阈值见下。

## 要做

1. 让解析类的串也能解码，而不是整条丢弃。至少覆盖三类敲错：漏打一个元音、多打一个字母、
   相邻键替换。做法自选（放宽 `splitValid` 的可达性、或在 `decodeInto` 里用 `variants()`
   的结果代替直接 return），但必须满足：
   - 合法拼音串的解码路径与现在逐字节相同（`variants()` 已有「合法就不动」的底线，别破坏）；
   - 命中纠错通道的候选要带现有标记，用户能看出这是补出来的；
   - 单条按键的额外开销仍要满足 p99 ≤ 8 ms。
2. 给纠错层补用例：在 `tests/correction/cases.tsv` 里追加行，覆盖上面 11 条中至少 6 条
   （含 `sigjiao`、`doujais`、`jaingquang`），要求目标文本出现在候选里；再加 3 条
   **故意不可能**的随机串，断言不崩、不只给逐字结果。已有行一行都不许改。
3. 不改任何现有用例的期望值（`tests/` 下已有断言一律保持原样，只能新增）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不针对评测集调参：不许把上面 11 条的具体键值写进权重表、typo 表或特判分支。
  只许改通用的切分/纠错规则。
- 不改 与本题无关的文件；不动 UI（`panel`、`settings`）。
- 不降低任何现有阈值、不删用例。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 验收（原始输出贴进 `docs/verification/m9g.md` 的 `## 3. 原始输出`）

```bash
./scripts/build.sh
./build/huixin-probe --cases tests/correction/cases.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights --holdout 0.2
./build/huixin-session-probe --cases tests/session/cases.tsv
./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3
```

门槛（相对上面基线，只许更好）：

| 指标 | 要求 |
|---|---|
| full `miss` | ≤ 14（基线 20，至少要救回 6 条解析类） |
| full `miss_parse` | ≤ 5（基线 11） |
| full `top1` | ≥ 0.967（不许回退） |
| full `top3` | ≥ 0.995 |
| holdout `top1` | ≥ 0.881（不许回退） |
| session-probe | 15/15 |
| p99 | ≤ 8 ms |

`miss_dict`（词库缺口，如 `dinshi` → 但是）不在本单范围，数字不许变差即可。

## 预算

- 最多 200 轮、`./scripts/build.sh` 最多 3 次（第 3 次仍不过就交半成品）。
- 前 20 轮只读：`src/correction.cpp`、`src/correction.h`、`src/pinyin_core.cpp`
  （只看 `decodeInto` / `decodeFuzzy` / 候选拼装），不要全仓乱翻。
- 一单一个指标：只动召回，不顺手改排序打分。

