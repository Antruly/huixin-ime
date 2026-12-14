# 任务：冷启动少键串提位——记得 8→≤3、量级 4→≤3（b111，Refs #527）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#527` 的七条冷启动目标现在都已进前 10，但三条排在后面：`jdie→记得` 8、`laingji→量级` 4、
`tuan→图案` 3。前两轮（b107 系列）只把冷启动「根本不出现」的目标捞回来，没管落位。
本单挑一类落位缺口落地，让其中两条进前 3。

## 已核实事实

- `origin/main = 8a42605`（`VERSION` 0.3.26，开工以 `cat VERSION` 现读为准）。冷启动数据根用空目录（别读 `~/.local/share/huixin`
  的现网学习数据，那种名次不算冷启动）：

```bash
D=$(mktemp -d)
XDG_DATA_HOME=$D ./build/huixin-probe --keys <串> | head -10
```

- 实测前 10（`rank` 是行首 0 起算名次）：

```text
jdie    0 间谍 1 金蝶 2 急跌 3 交叠 4 蛱蝶 5 鹣鲽 6 戒牒 7 剧跌 8 记得 9 级的
tuan    0 团   1 揣   2 鏄   3 图案 4 彖   5 抟   6 疃   7 湪   8 湍   9 団
laingji 0 来嗯及 1 两级 2 良机 3 两极 4 量级 5 疠 6 铼 7 癞 8 籁 9 唻
```

- 三条通道各不相同：`--keys jdie` 目标 `remember` 走 `rule=swap`（`jdie`↔`jide` 换位），
  `laingji` 也走 `swap`（`liangji`），`tuan` 走 `rule=segment`（`tu'an` 切分缺撇号）。
  `src/core/pinyin_core.cpp` 里已有换位补读（`rule=swap`）与少键形状门
  （`containsAsSubsequence`）两条通路。
- `savable_top3` 现在是 51（b109 合入后，`--retype-audit` 冻结根口径），本单不许把它拉回 49。

## 要做

1. 先在当前 `origin/main` 上按上面命令重测这三条的名次，把实测写进验收文档 `## 3. 原始输出`。
   若 b110 合入后已有两条 ≤3，按实测挑还没进前 3 的那几条，判据改「剩者至少一条进前 3」。
2. 只挑一处落位逻辑改：让换位 / 切分类的少键目标在冷启动（无学习权重）下也能提到第 3 名以内，
   不许按具体键串特判。改在 `src/core/pinyin_core.cpp`，阈值给成常量并写注释说明形状条件。
3. `VERSION` 第三位 +1：开工 `cat VERSION` 现读，在其上 +1（别写死数字，b110 合入后基数会变）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/core/pinyin_core.cpp` 与 `VERSION`、`docs/verification/b111.md` 之外的文件。
- 不按键串/词条写分支（`if (keys == "jdie")` 这类一律不行）；判据必须落在形状或通道上。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户>/.*` 绝对路径。

## 交付物

- `src/core/pinyin_core.cpp` 一处改动 + `VERSION` 第三位 +1（开工现读）。
- `docs/verification/b111.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - 改前/改后 `XDG_DATA_HOME=$(mktemp -d) ./build/huixin-probe --keys jdie|tuan|laingji` 的前 10 条；
  - 冻结根口径 `--retype-audit` 尾两行（`savable_top3` 不得低于 51）；
  - `--report-diff` full 与 `--holdout 0.2` 的 `moved_out_of_top3`、`moved` 行；
  - 29 个 `huixin-*-probe` 的 `total/pass` 与 `origin/main` 对照；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 产物名。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 3 次。第 6 轮之前必须有一处改动落地并能复现新名次；做不到就停，
把现状写进验收文档，不硬撑。
