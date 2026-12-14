# 任务：换位补读在钩子挂着时也要跑——jdie / jiek / laingji 三条进前 10（b107-r3，Refs #527）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

插件每次按键都挂全局权重钩子（学习器没开时钩子返回 0，但 `hasGlobalLookup()` 恒真），
而冷启动的换位补读整段被这道钩子门挡着，真机上等于不存在。三条目标本来就是
同一段通道自己注释里点名的例子：`jiek→jike`（即可）、`jdie→jide`（记得）、
`laingji→liangji`（量级）。上一轮 b107（PR #667，`f2c9c47`）只动了落位段，
三条装到机器上一点没变；b107-r2 只盯 `jdie`，本单把同一段通道的三条一起收掉。

## 已核实事实

- `origin/main = fd3a1d6`（`VERSION` 0.3.22）。换位补读整段在
  `src/core/pinyin_core.cpp:2355-2391`，门就是这一行：

  ```cpp
  2356:        if (!ranker_.hasGlobalLookup() && !results.empty() &&
  ```

  同一文件 `:2348-2349` 的注释原文已把三条写出来：
  「换位补读：整个键串只差相邻两位的顺序（jiek→jike、jdie→jide、laingji→liangji），
  换位后正好整串切得成音节。」
- `:2397` 起另有一段「末尾补全的换位读法」，它不看钩子；但它只认
  「换位后严格切分不过、只差末尾半个音节」的读法（`:2396`），
  `jike` / `jide` / `liangji` 严格切得开，所以三条一个都进不去。
- 插件侧：`src/fcitx5/huixin.cpp:1218` 无条件 `setGlobalLookup`，学习器没开时钩子返回 0，
  但 `SessionRanker::hasGlobalLookup()` 仍为真（`src/core/session_rank.h:356`）。
- 冷启动口径（`XDG_DATA_HOME` 指空目录，只建出 `huixin/` 子目录）+ `--global-lookup`，
  `origin/main` 构建实测（名次 0 起算，前 6 条照抄）：

  ```text
  $ ./build/huixin-probe --keys jdie --global-lookup
  0	间谍	correction=false	rule=-	source=jdie
  1	金蝶	correction=false	rule=-	source=jdie
  2	急跌	correction=false	rule=-	source=jdie
  3	jdie	correction=false	rule=-	source=jdie
  4	交叠	correction=false	rule=-	source=jdie
  5	蛱蝶	correction=false	rule=-	source=jdie
  # 记得 absent，total=46

  $ ./build/huixin-probe --keys jiek --global-lookup
  0	接口	correction=true	rule=-	source=jiek
  1	节看	correction=true	rule=segment	source=jiek
  2	截开	correction=true	rule=segment	source=jiek
  3	jiek	correction=false	rule=-	source=jiek
  4	借口	correction=true	rule=-	source=jiek
  5	借款	correction=true	rule=-	source=jiek
  # 即可 absent，total=39

  $ ./build/huixin-probe --keys laingji --global-lookup
  0	来嗯及	correction=false	rule=-	source=laingji
  1	来	correction=false	rule=-	source=laingji
  2	赖	correction=false	rule=-	source=laingji
  3	莱	correction=false	rule=-	source=laingji
  4	赉	correction=false	rule=-	source=laingji
  5	疠	correction=false	rule=-	source=laingji
  # 量级 absent，total=52
  ```

- 同一口径下不许退的对照（`--global-lookup`，四条改前实测）：

  ```text
  dianda  颠倒  rank=1
  tuan    图案  rank=3
  suca    素材  rank=1
  qunju   全局  rank=1
  jide    记得  rank=0
  ```

- **不带钩子也不是「去掉门就成」**：同一空数据根下 `--keys jdie`（无 `--global-lookup`）
  前 10 是 `间谍/金蝶/急跌/交叠/蛱蝶/鹣鲽/戒牒/剧跌/就/将`，也没有「记得」。
  所以「只在钩子门上下手」不够，落位段（`:2729` 起、`:2784` 起）与裸串插入
  （`:3700` 起，落点 `kLiteralPosition = 3`，见 `:130`）都会把目标挤下去，
  要自己读代码把挡点找出来，别照这段文字下结论。
- `f2c9c47` 是 b107 上一轮的分支提交，**不在 main**（`git merge-base --is-ancestor` 为假）。
  它能接就接：`git show f2c9c47:src/core/pinyin_core.cpp` 只看它改的落位段，
  基线仍以本节 `origin/main` 的数字为准。

## 要做

1. `docs/verification/b107-r3.md` §1 写判因：三条各自死在哪一行——钩子门 `:2356`、
   末尾补全段 `:2396-2397` 的读法判定、落位段 `:2729` / `:2784`、裸串插入 `:3700`。
   每条给行号 + 关键行原文，写清「为什么严格切得开的换位串一条都进不去」。
2. 只改一处（同一段换位通道），让 `--keys jdie|jiek|laingji --global-lookup`
   的前 10 条里分别出现 `记得` / `即可` / `量级`。**不许按串特判**：`src/` 里不出现
   `jdie`、`jiek`、`laingji`、`记得`、`即可`、`量级` 字面量，不加串表，
   不动 `weights.tsv` 与 `data/`。
3. 每改一处就复跑三条目标 + 五条对照（`dianda`/`tuan`/`suca`/`qunju`/`jide`，
   全部带 `--global-lookup`），改前 / 改后各一次，原始前 12 条进 §3.2。
4. 报表要真跑：`--report-diff` 的 full 与 `--holdout 0.2` 两侧五段计数进 §3.3，
   要求 `moved_out_of_top3=0`、`moved=0`。**两份报表若仍与 `origin/main` 逐字节相同**，
   说明改动还是没走到插件口径，按未达标处理，不能拿「全等」当无回归证据。
5. 探针全表逐项 `exit/total/pass/fail` 进 §3.4，必须覆盖 26 项：
   `actions assemble assoc coexist context emoji fuzzy jianpin key mixed money-key money
   paging phrase punct retop selection session shuangpin smartpunct smartset split t2s undo
   unlearn xrep`；`config` / `learn` 需参数，写清两侧同样 `exit=1` 即可。
6. `./scripts/build.sh`、`./scripts/build.sh --deb` 末尾、`check-deb.sh` 的 `total=` 行
   与 deb sha256 进 §3.5；`VERSION` 开工时 `cat VERSION` 现读，第三位 +1。
7. §4 逐条核对本文「硬门槛」，不留「待填」。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`tests/`；不动 `weights.tsv`、不改 `input-log.jsonl`。
- 不换数据根、不挑子集、不放宽任何既有判据；不按串特判。
- **不许只用不带 `--global-lookup` 的探针输出结案**（b107 就是这样打回的）。
- 不在 `/tmp` 的副本工程里做多组试验（副本里跑整窗容易被信号杀掉）。
- 不在仓库外写一次性分析脚本（`/tmp/*.py`、`python3 -c`），分析用 `grep -n` 与探针。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/` 下的最小改动 + `VERSION` 第三位相对开工时 `origin/main` +1。
- `docs/verification/b107-r3.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - 钩子口径下改前 / 改后三条目标 `--keys` 各前 12 条，标出目标名次；
  - 五条对照（带 `--global-lookup`）改前 / 改后首条与目标名次，逐项；
  - full 与 holdout 的 `--report-diff` 五段计数；
  - 26 项探针逐项 `exit/total/pass/fail`；
  - `./scripts/build.sh` 末尾 8 行、`--deb` 出包名与 sha256、`check-deb.sh` 的 `total=` 行。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 45 轮，构建最多 8 次。

**硬节奏（按工具调用次数算，不按分钟）**：第 3 次 `Bash` 调用之前必须写出
`docs/verification/b107-r3.md` 骨架（七节标题 + 口径写满）；第 8 次 `Bash` 之前必须改过 `src/`。
到预算还没达标，就在 §4 写清卡在哪一条门槛、为什么，不许留「待填」。

参考：上一轮 b107-r2 实测 **118 次 Bash、Write 0 次、`src/` 零改动**，整窗判废
（`.cc/logs/cc-task-b107-r2.md-1214144717.log`）。所以「第 10 分钟前建骨架」这种写法对它没有约束力，
本单改成按调用次数。

**硬门槛：**

1. `--keys jdie|jiek|laingji --global-lookup` 前 10 条里分别含 `记得` / `即可` / `量级`；
2. 钩子口径下 `dianda`/`tuan`/`suca`/`qunju` 的名次不比 `1 / 3 / 1 / 1` 差，`jide` 第 0 条仍是「记得」；
3. `jiek` 首条仍是「接口」、`laingji` 首条仍是「来嗯及」（目标进前 10，不许靠换首条凑）；
4. full 与 holdout 两侧 `moved_out_of_top3=0`、`moved=0`，且报表相对 `origin/main` **不是**逐字节相同；
5. 26 项探针 `total/pass` 与 `origin/main` 逐项相同。
