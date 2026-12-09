# 任务：上文感知排序，真实 user-ngram 下修「然后 + dal / dl」（task-b17，Closes #207）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本轮是第 2 轮，上一轮 PR #211（提交 `ca8c6fe`）打回。

## 背景

上一轮的构建、回归、回放、打包都过，但验收探针用的是自造夹具，夹具里写了
「然后→打了 8」这条用户数据里不存在的搭配。把真实 user-ngram 换进同一个探针后，
`then-dal` 第一条是「大量」，`then-dl` 第一条是「带来」，issue 描述的场景没有修好。
本轮先让真实数据过，再谈权重与文档。

## 已核实事实

- 真实 user-ngram：`~/.local/share/qingjian/learning/user-ngram.tsv`，4241 行；
  导入命令 `./build/huixin-import --from ~/.local/share/qingjian/learning --to <根> --replace`
  生成 `<根>/learning/ngram.tsv`（评审实测同为 4241 行）。
- 「然后」之后共 37 个后词，最高次数 16（还有）。`打` 4 次，排第 25；
  `打了`、`大量` 都没有直接搭配。
- 用真实 ngram、其余代码不动跑上一轮的 `huixin-context-probe`：

```
case: name=then-dal ctx=然后 keys=dal first=大量 ok=0
case: name=then-dl ctx=然后 keys=dl first=带来 ok=0
case: name=no-ctx keys=dal first=大量 base=大量 ok=1
total=3 pass=1 fail=2
```

- `BigramModel::score()` 按「该前文最高次数」归一：`打了` 对 `然后` 只有 4/16=0.25，
  映射成 0.625，`kContextWeight=1.20` 只补 0.15，压不过语言模型加来源的 0.45 差。
- `predict(previous, 6)` 先按次数取前 6，再由 `injectContext()` 按声母过滤。真实前 6 是
  还有 / 帮我 / 这个 / 通过 / 需要 / 你，`打` 排第 25；单字都拿不到，更拼不出「打了」。
- 上一轮回放基线（同一份日志与权重）：base 0.772、session 0.796、
  full top1=0.972 top3=0.996 avg_rank=0.047 miss=20、holdout 0.881；
  deb 0.1.45、check-deb 28/28；perf p99=2.50ms。
- 上一轮代码在 `ca8c6fe`（分支 `task/task-b17-1209203048`），可复用，先核对再改。

## 要做

1. **真实数据进探针**：`huixin-context-probe` 增加 `--ngram <path>`（默认仍走自造夹具），
   直接读该文件当 ngram。用第 1 条的真实文件跑时，`then-dal` 与 `then-dl` 都必须
   `first=打了`，`no-ctx` 仍须与不接钩子的会话逐字相同。
2. **简拼补词先过滤后截断**：不要先 `predict(..., 6)` 再按声母筛。按 `(上文, keys)`
   直接枚举该前文的后词，先按声母与字数匹配，再按次数排序取前 N。
   真实数据里 `打` 排第 25，先截断就永远拿不到。
3. **单字预测补全**：真实数据只有 `然后→打`。允许从预测单字 `打` 扩到词表里的 `打了`：
   剩余字的声母逐位等于剩余按键，词表用词库或用户词表都行；仍走同一个 `rerank()`，
   不许为 `dal` / `dl` 写特判。
4. **重做归一化**：4/16 这种按前文最高次数的归一压不过语言模型。改成能在真实数据下翻盘的
   映射（例如候选搭配次数 / 当前参与排序候选里的最高次数，或对 ≥2 次的搭配给足分值）。
   `docs/verification/b17.md` 要给出 `然后+dal` 的逐项算例：基础分、来源分、上下文分、最终名次。
5. **不做跨句**：上下文仍只读 `lastCommittedText`；失焦、切应用、换输入框清空。这条不变。
6. **文档**：`docs/verification/b17.md` 的 §3.2 分「自造夹具 / 真实 ngram」两栏并写明来源；
   补 `## 4. 结论` 逐条核对验收点；`## 5. 留给人工` 保留。
7. `VERSION` 第三位 +1（按 main 当前值 +1；第二位不动）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不许只拿自造夹具结案：真实 ngram 的 `then-dal`、`then-dl` 各至少一条原始行。
- 不许用特判、写死词表或改夹具计数来让用例变绿；做不到就在文档写清机制缺口。
- 不许把 `~/.local/share/qingjian/` 下的原始数据或日志提交进仓库；文档路径只写相对路径或 `~`。
- `keyEvent` 里不许文件 IO、不许建表；声母表与词表仍在 `PinyinCore` 构造时建。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- 代码与 `tools/context_probe.cpp` 的 `--ngram`。
- `docs/verification/b17.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./build/huixin-context-probe --ngram ~/.local/share/qingjian/learning/user-ngram.tsv` 全文；
  - 自造夹具的 `./build/huixin-context-probe` 全文；
  - `./build/huixin-probe --keys dal`、`dl`、`dale` 各前 6 行；
  - replay base / session / full / holdout 的 stats 行；
  - `./scripts/build.sh` 末尾 8 行；`./scripts/build.sh --deb` 与 `check-deb` 的 `total=` 行；
  - `./build/huixin-perf-probe --log ~/.local/share/qingjian/records/input-log.jsonl`。
- 数字门槛：真实 ngram 两条 case 全过；full top1 ≥ 0.967、top3 ≥ 0.995；holdout ≥ 0.881；
  check-deb 28/28；p99 ≤ 8ms；assoc 14/14、session 24/24、scenario 3/3、learn 13/13、config 13/13 不回退。
- `## 4. 结论` 逐条核对上面每一项。

## 预算

最多 150 轮，构建最多 8 次。第 40 轮前 `--ngram` 与真实数据两条 case 必须落地；
第 100 轮前文档 `## 4. 结论` 写完；到预算没做完就停，把现状写进文档。
