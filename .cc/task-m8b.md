你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、.github/issues/M8.md（本单做 §2「全局权重进排序」）、docs/PLAN.md §4.3。对应 issue：https://github.com/Antruly/huixin-ime/issues/45

# 任务：M8-b 全局权重进排序

closes: no

M5 把权重落到了 `weights.tsv`，但没有任何消费方：`SessionRanker::rank()` 只有 `base + 0.20·source + 0.60·session − 0.50·penalty`。本单把全局权重接进候选顺序，并用回放数字证明「加进去比不加好」。**证据来自 M8-a 的回放三模式。**

## 上一轮打回的三条（必须先看）

上一版实现（PR #48，已关）能让 `--mode full` 跑起来，但拿不出「加进去比不加好」的证据，本单按下面三条重做：

1. `huixin-learn-probe --dir build/m8b-db` 是按用例写 `build/m8b-db/case-N/learning/weights.tsv` 的，根目录没有 `weights.tsv`；`full.jsonl` 里也没有 `外检` 这类目标，所以用 `build/m8b-db` 跑 `full` 与 `session` 完全相同（都是 `top1=0.667`）。**改为入库夹具** `tests/replay/full-weights/learning/weights.tsv`：给 `full.jsonl` 里那几个被压到第二位的目标（如 `shijian→实践`、`tubiao→图标`）写合成权重，`--mode full --weights-dir tests/replay/full-weights` 的 top1 必须严格高于 session，`--report` 里至少 3 条名次前移。夹具只用通用词，不抄真实用户文本。
2. PR 正文要贴检查表每条命令的原始输出（三档 `--global-weight`、`cmp`、`check-deb`、session/full 对比），只有构建尾巴不算。
3. 阶段 issue 由 M8-c 收口，本单的 PR 正文与 commit 正文一律写 `Refs #45`，不写 `Closes #45`。

## 允许改动的文件

- `src/session_rank.{h,cpp}`（新增全局权重项）
- `src/pinyin_core.{h,cpp}`（把查询函数传给排序器；`keys_` 就是 pattern）
- `src/huixin.cpp`（引擎里注入查询函数，只读学习器内存）
- `tools/replay.cpp`（`--mode full`、`--weights-dir`、`--global-weight`）
- `tests/replay/full.jsonl`（新增合成样本）
- `tests/replay/full-weights/learning/weights.tsv`（新增：与样本配套的合成权重夹具，字段同 `weights.tsv`）
- `CMakeLists.txt`（新样本不参与安装时可不动；确需改动就只动 replay 目标）
- `VERSION`（改成 `0.1.10`）

**不要**动 `tests/session/`、`tests/global/`、`data/`、`docs/`、`scripts/`、`.github/`、`.cc/`。

## 执行预算（硬性）

140 轮。顺序固定：

1. 读 `src/session_rank.h` 全文、`src/pinyin_core.cpp` 的 `rerank()`、`src/global_learner.h` 的 `find()`；不要通读 libime 头文件。
2. 先在 ranker 里加全局项与常量，`./scripts/build.sh` 绿，`huixin-session-probe --cases tests/session/cases.tsv` 仍 13/13。
3. 再把查询函数从 `PinyinSession` 透传到 ranker，构建绿。
4. 再接引擎（`src/huixin.cpp`），构建绿；学习关着时行为必须与现在逐条一致。
5. 最后做 replay 的 `--mode full` 与 `--weights-dir`、`--global-weight`。

- 禁止在 `/tmp` 写原型；临时文件一律 `build/` 下。
- 每 20 轮 `git status --porcelain` 自查。
- 连续两轮无改动就停，写卡点。

## 已核实的事实（本机实测，直接用）

- `src/session_rank.cpp:16-18` 三个常量：`kSourceWeight = 0.20`、`kSessionWeight = 0.60`、`kPenaltyWeight = 0.50`；`rank()` 里 `score = base + 0.20·source + 0.60·session − 0.50·penalty`。
- `SessionRanker::rank(const std::vector<RankItem> &items) const` 的签名没有 pattern；调用点只有一个：`src/pinyin_core.cpp:325` 的 `ranked_ = ranker_.rank(items);`，在 `PinyinSession::rerank() const` 里，`base_` 每项都带 `keys_`，pattern 直接可取 `keys_`。
- `rank()` 有个「没有任何会话证据就原样返回」的短路（`anyEvidence` 循环 + 末尾 `if (!anyEvidence) return out;`）。只加全局权重而不改这个短路，全局权重永远不会生效。
- `PinyinSession::rerank()` 开头有 `if (!learning_ || base_.empty()) return;`，`setLearningEnabled(false)` 时完全不重排。`--mode base` 依赖这一点。
- `GlobalLearner::find(std::string pattern, std::string target) const` 返回 `std::optional<LearnedRecord>`，`LearnedRecord` 含 `w`（log10 量级，`wMax=1.0`）、`nEff`、`sessions`、`source`。`LearnConfig` 有 `std::string dir`，权重在 `<dir>/learning/weights.tsv`；`huixin-learn-probe --dir` 已经是这个用法，可照抄构造方式。
- 引擎侧 `learner_` 是 `std::unique_ptr<GlobalLearner>`（`src/huixin.h:111`），只有 `HUIXIN_LEARN=1` 时才构造并 `setEnabled(true)`（`src/huixin.cpp:135`、`197-205`），默认关闭。
- 回放基线（M8-a 已提供）：`--mode logged` 在真实日志上是 `commits=2867 top1=0.896 mrr=0.940`。`tests/replay/sample.jsonl` 是 3 条合成样本。
- `tests/replay/full.jsonl` 不存在，本单新建。

## 实现要求

### 1. 排序器

- `rank()` 增加第二个参数 `std::string_view pattern`。
- 新增常量 `kGlobalWeight`，默认 `0.35`（取值依据：介于来源 0.20 与会话 0.60 之间，长期习惯比单次改选弱）。
- 新增 `void setGlobalLookup(std::function<double(std::string_view pattern, std::string_view target)> lookup)`；空函数时全局项为 0。
- 分数变成 `base + 0.20·source + 0.60·session − 0.50·penalty + kGlobalWeight·global`，`global` 由查询函数给出，调用方保证在 `[0,1]`；ranker 里再 `std::clamp` 一次。
- 把 `anyEvidence` 改成 `anySignal`：会话证据**或**任一候选的全局值 > 0 才排序；两者都没有时仍原样返回，保证「学习关 / 空权重」与新功能上线前逐条一致。

### 2. 会话与引擎

- `PinyinSession::setGlobalLookup(...)` 透传给 ranker；默认空。
- `Engine` 在会话就绪后设 `setGlobalLookup`：`learner_->find(pattern, target)` 命中时返回 `min(1.0, w / wMax)`，否则 0。`learner_` 为空或 `enabled()` 为 false 时直接返回 0，不做 IO。
- `keyEvent` 的约束不变：不做文件 IO、不做大分配。`find()` 只查内存表（持有一把 mutex），可以在 `rerank()` 里调用；不要在 `keyEvent` 里调 `flush()` / `reload()`。

### 3. 回放

- `--mode full`：在 `session` 基础上叠加全局权重。
- `--weights-dir <dir>`：用 `GlobalLearner` 读 `<dir>/learning/weights.tsv`（`LearnConfig{enabled=true, dir=...}`），不写库；不给这个参数时按空权重跑（`full` 与 `session` 必须逐字节一致）；`<dir>` 不存在时报错退出 `2`；`<dir>` 存在但没有 `weights.tsv` 时也当空表正常跑。
- `--global-weight <x>`：覆盖 `kGlobalWeight`，0 ≤ x ≤ 1，越界退出 `2`。用于扫档，不进引擎默认值以外的任何地方。
- `--sample`、`--report`、`--by-keys` 在 `full` 下照常可用，`--report` 的列在 full 下追加 `full_rank`。

### 4. 合成样本 `tests/replay/full.jsonl`

- 至少 24 条 `commit`，字段与真实日志一致（`t`/`event`/`keys`/`pinyin`/`text`/`index`/`top`/`source`）。
- 覆盖：同一 `keys` 在 3 个不同时段（间隔 > 5 分钟）出现，目标文本稳定；另有两组「同一 keys、目标不同」的干扰项，权重不该被它们带偏。
- 不抄真实用户文本：用「图标 / 图表 / 你好 / 世界 / 输入 / 候选」这类通用词自己拼。

## 交付检查表（缺一条就算没做完）

```bash
./scripts/build.sh
./build/huixin-session-probe --cases tests/session/cases.tsv; echo "exit=$?"        # 13/13
./build/huixin-session-probe --cases tests/session/cases.tsv --dual 1; echo "exit=$?"
./build/huixin-config-probe --cases tests/config/cases.tsv; echo "exit=$?"
./build/huixin-replay --log tests/replay/full.jsonl --mode full --weights-dir build/empty-weights; echo "exit=$?"   # 期望 2
mkdir -p build/empty-weights && ./build/huixin-replay --log tests/replay/full.jsonl --mode session > build/s.txt
./build/huixin-replay --log tests/replay/full.jsonl --mode full --weights-dir build/empty-weights > build/f.txt; echo "exit=$?"
cmp build/s.txt build/f.txt; echo "cmp=$?"                                          # 期望 0
./build/huixin-learn-probe --cases tests/global/cases.tsv --dir build/m8b-db; echo $?   # 学习器自身 10/10（它按 case 分目录写，不是本单的回放夹具）
./build/huixin-replay --log tests/replay/full.jsonl --mode session
./build/huixin-replay --log tests/replay/full.jsonl --mode full --weights-dir tests/replay/full-weights --report build/full-rank.tsv
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode session
./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --weights-dir tests/replay/full-weights
for w in 0.20 0.35 0.50; do ./build/huixin-replay --log tests/replay/full.jsonl --mode full --weights-dir tests/replay/full-weights --global-weight $w; done
./scripts/build.sh --deb
scripts/check-deb.sh build/huixin-ime_0.1.10_amd64.deb; echo "exit=$?"
```

- `tests/session` 与 `tests/config` 的用例全 PASS、退出码 `0`（引擎改动不回归）；
- 空权重下 `full` 与 `session` 的 `cmp` 返回 `0`；
- 用 `tests/replay/full-weights` 夹具时，`full.jsonl` 上 `full` 的 top1 严格高于 `session`，`--report` 里能指出至少 3 条名次前移（把两行数字和 `--report` 摘录贴出来）；
- 真实日志上 `full` 的 top1 ≥ `session`；若低于，调 `kGlobalWeight` 并说明理由，不许靠「样本太小」搪塞；
- 三档 `--global-weight` 的数字都贴，写清选了哪档及依据；
- `check-deb.sh` 全 PASS、退出码 `0`。

真机（人工，合并后做，不阻塞合并）：

1. `HUIXIN_LEARN=1` 重启 fcitx5（人做），撤回重选 3 次后重启，`weights.tsv` 出现条目；
2. 再打同一个 `keys`，目标词排到首位，`journalctl --user -u fcitx5 | grep huixin` 能看到重排行。

## 明确禁止

- 不执行 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`sudo`、`systemctl`、`fcitx5-configtool`。
- 不写 `~/.config/fcitx5/`、不写 `~/.local/share/huixin/`；学习数据一律 `build/` 下。
- 不 `git commit`、不 `git push`、不开 PR、不关 issue、不建/切分支：改动只留在工作区交给 supervisor。
- 代码、注释、提交信息、脚本输出里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. 交付检查表每条命令的原始输出与 `echo $?`
4. 三档权重的对比表（top1/top3/mrr），以及最终常量的取值理由
5. 取舍说明（10 行以内）：为什么放在候选排序而不是解码里、为什么用 `find()` 而不是把整张表塞进 ranker、空权重逐字节一致是怎么保证的
