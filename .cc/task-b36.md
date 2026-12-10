# 任务：撇号 preedit 显示原串、回车按候选上屏（b36，Closes #311）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

0.2.15 打 `jian` 再按 `'`：preedit 由 libime 的渲染决定，实测是 `jian '`——撇号和字母之间被塞了空格，
末尾还多一截，用户看起来像「撇号不在刚打的位置」；接着按回车走的仍是「原始按键串上屏」，
把 `jian` 原样写进应用，候选里的「见」一次都没用上。#311 的要求就两条：preedit 显示敲进去的串
（`jian'`），回车按当前 1 号候选上屏。

## 已核实事实

- `origin/main` = `55e01db`，`VERSION` = `0.2.15`（写单时；开工以 `cat VERSION` 为准）。
- preedit 来源：`src/pinyin_core.cpp:1595` `return context_->preedit();`，即 libime 的渲染。
  本机直调 `PinyinSession`（main 构建）实测：
  `jian'` → `jian '`，`jian'a` → `jian ' a`，`ji'an` → `ji ' an`，`chang'e` → `chang ' e`。
- 候选：`jian'` 第 1 条是「见」（`./build/huixin-probe --keys "jian'"` → `0 见 / 1 件 / 2 间`），
  `jian'a` 第 1 条是「见啊」。**不是「吉安」**：`jian'` 切出来是 `jian` + 空段，`ji'an` 才出吉安。
  验收断言照「见」写，别写吉安。
- 回车：`src/huixin.cpp:1239` `const std::string raw = session->keys();` 之后 `commitString(raw)`，
  日志 `source=raw`；`tools/replay.cpp:703` 把 `source=raw` 单独当一条通道计数。
- 回归锁：`tests/session/cases.tsv:128` 的 `case 回车原样上屏`（`type nihao` + `enter` → 上屏 `nihao`），
  必须仍然绿；`huixin-key-probe` 里的回车只用于换行/复位，缓冲区为空。
- 全拼 preedit 没有任何探针断言（只有 `tools/shuangpin_probe.cpp` 断言双拼的 `preedit=`），
  改全拼分支不撞现有断言；双拼分支的两种显示别动。
- 现有数字（main `55e01db` 本机构建）：`split 8/8`、`punct 75/75`、`smartpunct 93/93`、`key 22/22`、
  `session 35/35`、`jianpin 8/8`、`paging 8/8`、`assemble 6/6`、`check-deb 31/31`；
  replay full `commits=2727 top1=0.799 top3=0.950 miss=104`，holdout `commits=545 top1=0.883`。

## 要做

1. **全拼 preedit 显示原始键串**：`PinyinSession::preedit()`（`src/pinyin_core.cpp:1593` 之后）
   在 `shuangpin_ == Scheme::None` 时返回 `keys_`，不再走 `context_->preedit()`。
   撇号因此原位显示：`jian'`、`jian'a`、`ji'an`；退格删字符后串跟着变。双拼分支一行不改。
2. **回车只对含分隔符的串改行为**：`src/huixin.cpp` 回车分支（`:1225` 起）先看 `session->keys()`
   里有没有 `'`。有且候选非空 → 走 `commitCandidate(inputContext, state, 0)`（正常候选上屏，
   `index=0`，日志不是 `raw`）；有分隔符但候选为空 → 照旧原样上屏。
   **不含 `'` 的串行为完全不变**（`nihao` + 回车仍上屏 `nihao`）。
3. **撇号不上屏**：任何路径都不许把 `'` 写进应用文本；退格顺序保持「先删字符、再删分隔符」。
4. **探针**：`tools/split_probe.cpp` 追加 4 条，已有 8 条一行不改：
   - `split: preedit keys=jian' preedit=jian'`
   - `split: preedit keys=ji'an preedit=ji'an`
   - `split: enter keys=jian' first=见 committed=见`（用文件里已有的 `press()` + `FakeInputContext`）
   - `split: enter keys=nihao committed=nihao`（无分隔符仍原样上屏，锁住旧行为）
5. `VERSION` 第三位 +1（开工时按 `cat VERSION` 的实际值加一；写单时是 `0.2.15`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 libime 的切分与解码、不改候选排序/权重/`rerank()`、不改标点与学习写入侧。
- 不改 `tests/session/cases.tsv` 的 `回车原样上屏` 用例，也不许为了让它绿改它的期望值。
- 不按键值特判（不许 `if (keys == "'")` 这一类写法）；不把撇号写进上屏文本。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/pinyin_core.cpp` 的 preedit 改动、`src/huixin.cpp` 的回车分支、`tools/split_probe.cpp` 四条断言、`VERSION`。
- `docs/verification/b36.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./build/huixin-split-probe` 的末行与四条新增 `ok=` 行；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=` 行（`回车原样上屏` 仍绿）；
  - main 与分支各一次 `--mode full` 的 `commits= top1=` 行（raw 通道条数会变，要写明差多少、为什么）；
  - `--mode full --holdout 0.2` 的 `commits= top1=` 行；
  - 其余八项探针与 `./scripts/check-deb.sh build/*.deb` 的 `total=` 末行；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：两条 preedit 实测串、两条回车实测上屏文本、`nihao` 回归、replay 与 holdout 数值。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 100 轮，构建最多 5 次。第 40 轮之前 `## 3. 原始输出` 里 `huixin-split-probe` 的四条新断言必须已落地；
否则停手，只交判死结论（写清是 preedit 拦截不住 libime 渲染，还是回车分支没走到候选通道）。
