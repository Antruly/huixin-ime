# 任务：M9-f 七项门禁对账与 holdout 口径核算（task-b62，closes: no）

Refs #183。本单只做测量与对账：不改 `src/`、不改 `tests/`、不改 `VERSION`、不动词库与权重表。

## 背景

b60 补了切法串宽解与宽解名额，b61 收口剩余解析类召回。两单之后，`#183` 的七项指标需要一份能直接判
「能不能关单」的实测台账：现在数字散在各单验收文档里，口径不一（full 基线、holdout 门槛、b58 之后的排序变化），
`#183` 正文里的 `holdout top1 ≥ 0.881` 也可能与当前语料条数对不上。

## 开工先核（不许省）

```bash
git fetch origin && git log --oneline -6 origin/main
git show origin/main:VERSION
git log --oneline origin/main -3 -- src/pinyin_core.cpp
```

- 先确认 b60 / b61 是否都已合入。任何一单没合入，就在文档开头写明「本次基线含 b60 不含 b61」这类事实，
  不要假装全都在，也不要把没合入的改动算进数字。
- `build/m9-weights` 必须存在（`ls build/m9-weights/learning`）；没有就先
  `./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights`。

## 要做

1. 按 `#183` 正文的命令逐条跑，原始输出落文件，不手抄：
   `--mode base`、`--mode full --weights-dir build/m9-weights`、同命令加 `--holdout 0.2`、
   `huixin-session-probe --cases tests/session/cases.tsv`、`huixin-probe --cases tests/correction/cases.tsv`、
   `huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3`。
2. 填七项门槛表（`full miss` / `full miss_parse` / `full top1` / `full top3` / `holdout top1` /
   session / p99），每行「门槛、实测、差、达标」四列，实测一律来自第 1 步的原始行。
3. **对未达标项做分母算术**：写出分母条数、要达标需要几条第 1 名、实测几条。
   用 `--report` 的 tsv 数 `rank==0`（top1）、`rank<=2`（top3）、`rank<0`（定位不到），不要用比率反推条数。
4. **holdout 0.881 单独核算**：它在当前 holdout 条数上要几条进第 1 名才成立、实测几条、差值几条。
   不可达就写清「需 X 条、实 Y 条、差 Z 条」，并给出两种可选口径（按现语料下调门槛 / 扩语料后重测）交人定；
   不许自己改门槛数字，不许针对 holdout 调参。
5. 结论段用一句话回答：按现口径 `#183` 能否关闭；不能则列出缺哪几项、各差多少。

## 不许

- 不改 `src/`、`tests/`、`VERSION`、`data/`、权重表、词库。
- 不写死键值，不针对 holdout 调参，不做头部插入或前置占位。
- 不写仓库外一次性脚本；数字只来自 `./build/huixin-*`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许新增或修改 `docs/verification/b62.md`。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

`docs/verification/b62.md`，`## 3. 原始输出` 逐条贴完整输出行：

- `./scripts/build.sh` 末尾 6 行；
- base / full / holdout 三组各自的 `events=`、`commits=`、`top1`、`top3`、`avg_rank`、`miss`、`miss_parse` 行；
- 两份 `--report` tsv 的统计行（`awk` 数 `rank==0` / `rank<=2` / `rank<0` 的命令与输出一起贴）；
- session-probe、correction-probe、perf-probe 三次的整行；
- `## 4. 结论` 放七项门槛表与 holdout 算术，数字必须与 §3 对得上。

## 验收

| 项 | 要求 |
|---|---|
| 七项门槛表 | 七项齐全，每项有门槛 / 实测 / 差值 |
| 分母算术 | 至少覆盖 holdout 与 full top1 两项，含分母条数 |
| holdout 核算 | 明确写「需 X 条 / 实 Y 条 / 差 Z 条」或给出达标证明 |
| 原始输出 | 三组回放、三个探针的整行都在 §3 |
| 代码冻结 | `git status --porcelain -- . ':(exclude).cc' ':(exclude)docs'` 为空 |

## 预算

最多 6 轮：第 3 轮前跑完六条命令并把原始输出落进文档，第 5 轮前写完。跑不动就把已测到的数字和卡点写清，不硬撑。
