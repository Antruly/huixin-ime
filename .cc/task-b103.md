# 任务：retype 审计里「键串少键」这一类进前 3（b103，Refs #496）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。`##` 七节不增减。

## 背景

`--retype-audit` 在冻结数据根上是 `audited=143 savable=61 savable_top3=34`：
61 条能把目标解出来，但只有 34 条落在前 3。剩下的 27 条里，形态最集中的一类是
**`before` 串比目标拼音少一两个键**（`shanc→上传`、`tiez→贴纸`、`shijk→时间`、`bejing→背景` …）。
本单只做这一类，不做换位、不做词库外、不改学习权重。

## 已核实事实

`origin/main = 37d503a`（`VERSION` = 0.3.14），独立 worktree `./scripts/build.sh` 通过，以下都是原始输出。

- 审计口径：`tools/replay.cpp:1966` 用 `rank = retypeRank(core, event.before, text)`
  ——量的是「用**打错的 `before` 串**去解，目标 `text` 排第几」，不是 `--keys after` 的名次。
  `rank <= 2` 计入 `savable_top3`。
- 冻结输入（两侧都要给，缺一数字就漂）：

  ```bash
  mkdir -p ~/.hermes/cache/scratch/w-b103/learning
  cp ~/.local/share/huixin/learning/weights.tsv ~/.hermes/cache/scratch/w-b103/learning/
  XDG_DATA_HOME=$HOME/.hermes/cache/scratch/w-b103 \
    ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --retype-audit --weights-dir $HOME/dev/huixin-ime/build/m9-weights
  ```

  2026-12-14 实测末两行：`retype_audit total=189 truncated=46 extended=8 typo=17 redo=118` /
  `retype_audit_savable audited=143 savable=61 savable_top3=34`。
- 27 条 `rank > 2` 的明细（`before → text @rank`，按名次排）：

  ```text
  henxiang→横向@4  jping→简评@4     shanc→上传@4    tiez→贴纸@4    yixiea→一下@4
  zhenyi→争议@4    shru→输入@5      ydao→引导@5     yxji→优先级@5  gdong→滚动@7
  bjiqi→编辑@8     jianc→检测@8     kaifjiad→开发@8 lje→连接@9     gztai→工作@10
  lduang→两段@10   xxibidui→详细@10 shijk→时间@11   anzn→按住@12   jai→家@16
  bfarw→并发@17    tjai→添加@18     shji→是@19      xiaojaui→小家@22
  bnush→部署@27    dadap→达到@28    bejing→背景@30
  ```

- 其中「`before` 是目标拼音的前缀截断」这一桶（`shanc`/`tiez`/`shru`/`jianc`/`shijk`/`anzn`/`lje`/`ydao`/`jping`/`bejing` 等）
  是唯一可能用一条规则收掉的；换位类（`ljie`/`henxiang`）与首键缺失类（`shji`/`shji`/`bnush`）不在本单。
- 现有宿主路径探针基线（改完必须逐项相同）：`session --cases tests/session/cases.tsv` 38/38、
  `money-key 18/18`、`smartset 13/13`、`retop 7/7`、`unlearn 12/12`、`undo 16/16`、
  `punct 75/75`、`paging 8/8`、`assemble 6/6`、`fuzzy 17/17`、`emoji 9/9`、`phrase 10/10`、
  `actions 31/31`、`assoc 14/14`、`shuangpin 92/92`、`key 22/22`、`money 21/21`、`mixed 14/14`、
  `context 4/4`、`jianpin 11/11`、`xrep 7/7`。

## 要做

1. **先证明能生效**：在冻结表上挑 3 条上面列出的截断串，改一处规则（例如纠错里对
   「末音节缺元音/缺首字母」给一个受约束的补全候选，按音节先验排序），把改前/改后的
   `--retype-audit` 对应行原样贴进文档。**一条都动不了就按「未达标」交卷并写清卡在哪**，不许继续堆总量。
2. 规则只许落在纠错通道（`src/core/correction.cpp` 的 `segments()` / 代价模型一侧），
   不许动 `pinyin_core.cpp` 的候选表拼接顺序、不许动学习权重、不许改 `kLearnedNearTopSlots` 之类名额常量。
3. 无调试残留：不许把环境变量开关或 `fprintf` 留在 `src/`（上一轮 `HUIXIN_B99_DEBUG` 被判废就是因为这个）。

## 不许

- 不执行 `git commit` / `git push` / `gh pr create` / `gh pr merge` / `git switch main`。
- 不做换位类、词库外类、学习权重类改动；不动 `tests/`、`.github/`、`data/`。
- 文档里不写本机绝对路径，不出现 AI/代理/IDE 工具名，不把任务编号写进生产代码。

## 交付物

- `src/core/` 的纠错改动 + `VERSION`（开工 `cat VERSION` 现读，第三位 +1）。
- `docs/verification/b103.md`，`## 3. 原始输出` 必须有：
  - 冻结命令下的改前/改后 `retype_audit_savable` 两行（`34` → 实测值）；
  - 至少 3 条逐串对照（`before` 行改前/改后 `rank=`）；
  - `--report a.tsv`（main）与 `--report b.tsv`（分支）各一份 + `--report-diff a.tsv b.tsv` 的
    `moved=` / `moved_out_of_top3=` / `a_top3` / `b_top3` / `avg_rank` 行（full 与 `--holdout 0.2` 各一组）；
  - 21 个既有探针的 `total=` 行；`./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对；`## 5. 口径` 写清「改前改后都用冻结权重、同一台机同一时间窗」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 200 轮，构建最多 6 次。

**第 3 次 Bash 之前先建 `docs/verification/b103.md` 骨架**，**第 8 次 Bash 之前必须改过 `src/`**。
第 20 分钟前必须贴出「至少 1 条串的名次变了」的前后两行；贴不出就转成判死文档交卷，别再试新想法。
