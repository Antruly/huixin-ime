# 任务：探针接真实学习权重表——`--keys wrzs` 按插件同一条件判首条（B127-r2，Refs #467）

`closes: no`

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

上一轮（b127 第 1 轮）交了 PR #734，只有 `docs/verification/b127.md` 的空骨架、`src/` 零改动，已判废关闭。
更关键的问题在判据本身：`huixin-probe --global-lookup` 挂的是**恒返回 0 的桩钩子**，不是真实权重表，
所以「`wrzs` 第 0 条是 `污染指数`」这个结论只代表**没有学习数据**的冷启动口径；
而 `~/.local/share/huixin/learning/weights.tsv` 里两条串都有 `无人值守 1.0000`（第 1429、1438 行）。
用户装的那份权重表在插件里是会被 `GlobalLearner` 接上的，探针却看不到——本轮先把这条量清，再决定 #467 还要不要改引擎。

## 已核实事实

全部在本轮 `origin/main = 43de7b9`（`VERSION = 0.3.34`）、新编 detached worktree、
默认数据根 `~/.local/share/huixin` 上实测。

- `./build/huixin-probe --keys wrzs`：
  ```text
  0	污染指数	correction=true	rule=-	source=wrzs
  1	无人值守	correction=true	rule=segment	source=wrzs
  2	污染知识	correction=true	rule=-	source=wrzs
  3	我日杂	correction=true	rule=segment	source=wrzs
  ```
- `--keys wurzs` 前四条：`污染指数 / 无人值守 / 污染知识 / 污染四`。
- `--keys wrzs --global-lookup`（现有开关）前三条与不带开关时**逐字相同**——因为桩钩子恒返回 0 权重，
  根本没有读 `learning/weights.tsv`。`huixin-probe --help` 里自己写着「挂一个恒返回 0 的全局权重钩子」。
- 学习表里确有目标：`weights.tsv` 第 1429 行 `wrzs→无人值守 1.0000`、第 1438 行 `wurzs→无人值守 1.0000`
  （`awk 'NR==1429||NR==1438'` 可复核，字段序 `keys/target/weight`）。
- 回放侧本来就走真表：`huixin-replay --mode full --weights-dir ~/.local/share/huixin` 的
  `commits=2828 top1=0.899 top3=0.965 mrr=0.934 avg_rank=0.666 miss=8`；`--report` 逐行数第 7 列 `rank0=2566 neg=37`。
  也就是说 `GlobalLearner` 的读表逻辑已经现成，本轮只是把它接到 `--keys` 这条路径上。
- `tools/probe.cpp` 里 `--global-lookup` 的分支只塞了一个返回 0 的 lambda；`huixin-replay` 侧用
  `GlobalLearner` + `--weights-dir` 的做法可直接照搬。
- 21 条常用串 `--keys` 前三条基线（不带任何新开关时必须逐字保持）：
  ```text
  nihao	你好,拟好,你
  shi	是,时,使
  yig	一个,一根,一共
  zg	中国,这个,资格
  sm	什么,生命,说明
  sj	时间,世界,设计
  yg	一个,应该,有关
  yigu	一股,一句,已故
  jian	见,件,间
  ji'an	吉安,积案,几案
  dinshi	但是,电视,胆识
  soudao	都到,都倒,窦道
  zuiyo	最有,最要,最优
  gdong	广东,股东,感动
  lduang	路段个,路段,芦荡
  xxibidui	信息比对,信息,学习
  fangjlai	放进来,方剂来,防具来
  duoguimk	多股imk,多鬼门开,多规模可
  wrzs	污染指数,无人值守,污染知识
  wurzs	污染指数,无人值守,污染知识
  chul	出来,畜力,出老
  shiy	使用,食欲,是要
  ```

## 要做

1. 给 `huixin-probe` 加一个开关（名字自定，建议 `--weights-table <dir>`）：从 `<dir>` 读 `learning/weights.tsv`
   （与 `huixin-replay --weights-dir` 同一份实现），把它作为**真实**的全局权重钩子（不再返回 0）。
   只影响 `--keys`，不带这个开关时输出必须与现在逐字节一致。
2. 用它量两条串：`--keys wrzs --weights-table ~/.local/share/huixin`、`--keys wurzs --weights-table …`，
   把前 5 条原始输出贴进文档 §3。
3. 按实测在 §4 给出结论，二选一，并写明依据：
   - 若第 0 条变成 `无人值守`：说明 #467 在**装了学习数据的真机上已达标**，探针冷启动口径误导了前几轮；
     本单只交这条结论 + 工具开关，不动 `src/`。
   - 若第 0 条仍是 `污染指数`：把两条候选在真表下的得分（`huixin-probe` 现有输出若有分值就贴，没有就补一行打印）
     贴出来，指出是哪一侧压过了谁，作为下一轮引擎改动的依据。**这一轮不许改 `src/`**。
4. 只碰 `tools/probe.cpp`（必要时加 `tools/` 下别的文件）。`VERSION` **不抬**——本轮不动 `src/`、`data/`。

## 不许

- 不改 `src/`、`data/`、`assets/`、`.cc/`。
- 不许为了让目标上前三去调权重、加抑制、删候选。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增仓库外一次性脚本（`/tmp/*.py` 一律不许）；文档里不写 `/home/<user>/` 绝对路径（用 `~/`，输出里的家目录改写成 `~/` 并注明「已脱敏，sha 原样」）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tools/probe.cpp` 的开关实现。
- `docs/verification/b127-r2.md`，五节 `## 1. 口径` / `## 2. 改动` / `## 3. 原始输出` / `## 4. 结论` / `## 5. 遗留`；
  §3 必须有：
  - 两条串带新开关的前 5 条原始输出；
  - 21 行基线（不带开关）的输出；
  - 不带开关时输出与改前逐字节一致的证据（`md5sum` 同一批串的 stdout）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 出包行、`./scripts/check-deb.sh` 汇总。
- §4 按上面第 3 条二选一给出结论，逐条对上验收：

  1. 新开关存在且只对 `--keys` 生效；不带开关时 21 行基线逐字不变。
  2. 两条串带开关的前 5 条原始输出齐备，且**第 0 条是什么就写什么**，不许挑一条好看的说。
  3. `./scripts/build.sh` 通过、`--deb` 出包、`check-deb.sh` ≥ 35/35。
  4. 若结论是「引擎仍不达标」，列出两条候选的得分对比与主导项，供下一轮使用。

## 预算

最多 20 轮，构建最多 4 次。

**第 3 次 Bash 之前先写出 `docs/verification/b127-r2.md` 骨架**（五节标题 + 口径写满），第 6 次 Bash 之前必须已改过
`tools/probe.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
上一轮的实际浪费是 105 次 Bash、1 次 Write、`src/` 零改动——本轮不许重演：先读 `tools/probe.cpp` 里
`--global-lookup` 那段，照着 `huixin-replay` 的 `GlobalLearner` 初始化写，不要先去翻 libime 头文件。
