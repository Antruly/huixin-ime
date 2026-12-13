# 任务：retype 少键串进前 3（b103 第 4 轮，Refs #496）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 3 轮（`980f9ff`，PR #642）方向对但两处不过：文档全占位；full 侧 `moved_out_of_top3=1`。
现在的写法是「只要 `completionPaths` 非空就直接 `return out`」，把长串原有的 DP/缩写读法一并掐掉，
于是 `duoguimk → 多轨模块` 从第 1 名掉到第 24 名。本轮只做一件事：把这道门收窄到「片段确实缺键」的串，
保住第 3 轮已经拿到的 `savable_top3 35 → 38`，同时把 full 侧位移归零。

## 已核实事实

`origin/main = 951b207`（`VERSION` = 0.3.17），下面都是审查侧两边各自 `./scripts/build.sh` 后在同一时间窗跑出来的原始输出。

- 冻结输入（两侧都要给）：`XDG_DATA_HOME` 指向一份 `huixin/learning/weights.tsv`（150664 字节）拷贝，
  `--weights-dir` 指向主工作区的 `build/m9-weights`，`--log` 同一份 `input-log.jsonl`：

  ```bash
  mkdir -p ~/.hermes/cache/scratch/w-b103r4/huixin/learning
  cp ~/.local/share/huixin/learning/weights.tsv ~/.hermes/cache/scratch/w-b103r4/huixin/learning/
  XDG_DATA_HOME=$HOME/.hermes/cache/scratch/w-b103r4 \
    ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --retype-audit --weights-dir ~/dev/huixin-ime/build/m9-weights
  ```

- main 基线：`retype_audit total=189 truncated=46 extended=8 typo=17 redo=118` /
  `retype_audit_savable audited=143 savable=61 savable_top3=35`。
- 第 3 轮分支（`980f9ff`）同一命令：`savable_top3=38`，逐条 191 行里只动 6 行且全变好：
  `ydao→引导` 5→1、`jping→简评` 4→1、`shru→输入` 5→2、`gdong→滚动` 7→4、`lduang→两段` 10→4、
  `xxibidui→详细` 10→4、`shji→是` 19→16。`savable` 61 不减。
- 第 3 轮分支的 full 报表与 main 的差异（这是本轮要消掉的）：

  ```text
  main   commits=2834 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=2
  branch commits=2833 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.133 miss=3
  moved_out_of_top3=1  moved=5
  keys=quge text=去个 a=21 b=-1
  keys=duoguimk text=多轨模块 a=1 b=24
  keys=github text=github a=0 b=1
  keys=zzengqiang text=在增强 a=0 b=1
  keys=ddeng text=等等 a=1 b=0
  ```

- 当前代码（`origin/main` 的 `src/core/correction.cpp`，`segments()` 尾部）：

  ```cpp
  std::vector<std::string> completionPaths;
  if (!isSingleKeySlip(input, neighbors)) {
      appendCompletionPaths(input, completionPaths, limit);
  }
  if (!completionPaths.empty()) {          // ← 本轮要收窄的就是这一句
      for (const auto &path : completionPaths) {
          out.push_back({path, CorrectionRule::Segment});
      }
      return out;
  }
  ```

  `appendCompletionPaths()` 在 `src/core/correction.cpp:606`，两个循环都在给片段补音节：
  尾部片段（`input.substr(n - tail)`）与首部片段（`input.substr(0, head)`），
  用 `completionChoices()` 取先验候选。它**不区分**「片段是音节的严格前缀（缺键）」
  与「片段本身已是完整音节 / 根本不是任何音节的开头（多键或乱按）」，两类都会产出路径。

- `--keys` 现状（冻结数据根）：

  ```text
  main   duoguimk 0 多股imk / 1 多鬼门开 / 2 多规模可      quge 0 区隔 / 1 去各 / 2 取个
  branch duoguimk 0 多股imk / 1 多鬼门开 / 2 多贵          quge 0 区隔 / 1 去各 / 2 取个
  branch shru 0 收入 / 1 深入 / 2 输入；jping 0 酒瓶 / 1 简评；ydao 0 遇到 / 1 引导
  ```

- 既有探针基线（改完必须逐项相同）：`session --cases tests/session/cases.tsv` 38/38、
  `money-key 18/18`、`smartset 13/13`、`retop 7/7`、`unlearn 12/12`、`undo 16/16`、
  `punct 75/75`、`paging 8/8`、`assemble 6/6`、`fuzzy 17/17`、`emoji 9/9`、`phrase 10/10`、
  `actions 31/31`、`assoc 14/14`、`shuangpin 92/92`、`key 22/22`、`money 21/21`、`mixed 14/14`、
  `context 4/4`、`jianpin 11/11`、`xrep 7/7`。

## 要做

1. 从第 3 轮的实现出发：`git show 980f9ff:src/core/correction.cpp` 里 `segments()` 那段已经写好，
   本轮**不要重写它**，只加过滤条件。
2. 在 `appendCompletionPaths()`（`:606`）里只保留「片段是某个音节的**严格前缀**」的路径：
   片段本身已是完整音节（`completionChoices()` 原样返回该片段、或 `isValidPinyin(片段)` 为真）、
   或片段不匹配任何音节开头的，都不产出路径。加一个常量或小判定函数写清这条口径。
3. 保持 `segments()` 里「有补全路径时跳过 DP 与缩写」的写法不变——收窄只发生在路径生成侧。
   若第 2 步做完 `completionPaths` 对某些串变为空，那些串自动回到原 DP/缩写路径。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `pinyin_core.cpp`、学习权重、`kLearnedNearTopSlots` 之类名额常量、`tests/`、`.github/`、`data/`。
- 不留调试残留：不许 `getenv` / `fprintf` / 环境变量开关进 `src/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名，不写本机绝对路径。
- 不做换位类、词库外类、首键缺失类（`shji` / `bnush`）改动。

## 交付物

- `src/core/correction.cpp` 的过滤改动 + `VERSION`（开工 `cat VERSION` 现读，第三位 +1）。
- `docs/verification/b103-r4.md`，`## 3. 原始输出` 必须有：
  - 冻结命令下的改前/改后 `retype_audit_savable` 两行（main 侧是 `savable=61 savable_top3=35`，改后侧给实测）；
  - 逐条对照：`ydao`/`jping`/`shru`/`gdong`/`lduang`/`xxibidui` 六条必须仍优于 main，
    `duoguimk`（多轨模块）与 `quge`（去个）必须与 main 同值；
  - `--report a.tsv`（main 侧同窗口跑）与 `--report b.tsv`（本分支）+ `--report-diff a.tsv b.tsv` 的
    `moved=` / `moved_out_of_top3=` / `a_top1` / `b_top1` / `a_top3` / `b_top3` 行，full 与 `--holdout 0.2` 各一组；
  - 21 个既有探针的 `total=` 行；`./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。
- `## 5. 口径` 写清「改前改后都用冻结权重、同一台机同一时间窗，两侧各自完整构建」。

**硬门槛（缺一条按未达标结案，写清卡在哪）**：

- `savable_top3` ≥ 38（第 3 轮已达，不许回退），目标 ≥ 40；
- full 侧 `moved_out_of_top3=0`，`duoguimk` 与 `quge` 名次与 main 相同；
- 第 3 轮已变好的六条一条都不许退回去。

## 预算

最多 6 轮，构建最多 4 次。

**第 3 次 Bash 之前先写出 `docs/verification/b103-r4.md` 骨架**（六节标题 + 口径写满），
第 8 次工具调用之前改过 `src/`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，
代码连同工作区一起丢。上一轮（第 3 轮）就是文档全「（待填）」被判废，别重演。数字边跑边填，
收尾必须给真实输出，不许只写「自动项全过」。
