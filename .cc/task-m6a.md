你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/PLAN.md §3.2（候选窗口、双轨）、.github/issues/M6.md（本单只做第 1 节）。对应 issue：https://github.com/Antruly/huixin-ime/issues/33

# 任务：M6-a 双轨展示与候选标记

候选 0 来自本会话时挂 `●`；打开双轨后候选 0 = 本会话最优（`●`）、候选 1 = 通用最优（`○`）。默认单轨，默认行为与 M4 一致。本轮**不接配置面板**（M6-b 再做），临时用 `HUIXIN_DUAL=1` 开关。

## 允许改动的文件

- `src/session_rank.{h,cpp}`
- `src/pinyin_core.{h,cpp}`
- `src/huixin.{h,cpp}`
- `tools/session_probe.cpp`
- `tests/session/cases.tsv`
- `CMakeLists.txt`（只在新增源文件时）
- `VERSION`（改成 `0.1.6`；若 main 已高于此值，就再 +1）

**不要**动 `src/config.*`（还不存在）、`src/global_learner.*`、`tools/learn_probe.cpp`、`tests/global/`、`tests/replay/`、`docs/`、`data/`、`.github/`、`scripts/`。

## 执行预算（硬性）

120 轮。顺序固定，别跳：

1. 只读这些：`src/session_rank.{h,cpp}`（`rank()` 与 `RankedIndex`）、`src/pinyin_core.{h,cpp}`（`Candidate` 结构、`rerank()`、`candidates()`）、`src/huixin.cpp` 的 `updateUI()`、`tools/session_probe.cpp` 的输出格式。
2. 先给 `Candidate` 加标记字段、`PinyinSession` 加双轨开关，能编译；
3. 再写调序与标记规则，每加一段跑一次 `./scripts/build.sh`；
4. 用例最后写。

- 禁止在 `/tmp` 写原型。
- 每 20 轮 `git status --porcelain` 自查，出现新 `.cpp` 而 `CMakeLists.txt` 没改就立刻补。
- 连续两轮无文件改动就停下写卡点，不要空转。

## 已核实的事实（本机实测，直接用）

- `SessionRanker::rank(items)` 返回 `std::vector<RankedIndex>`，每项含 `baseIndex / score / base / source / session / penalty`，`session` 就是 `B_sess`。同分保持基础顺序。
- 重排已经生效：`PinyinSession::rerank()` 用 `ranked_` 重排 `cache_`，`candidates()` 返回的就是重排后的列表。本轮只在这之后加标记与双轨调序，不碰 libime。
- `Candidate` 结构在 `src/pinyin_core.h`：`text / correction / sentence / rule / source`。
- 标记走 `setCustomLabel(fcitx::Text)`：上游 5.0.14 与 5.1.7 的 `src/lib/fcitx/candidatelist.h` 都有它。
  **不要用 `setComment`**：那是 5.1.9 才加的，Ubuntu 22.04（5.0.14）与 24.04（5.1.7）都编不过（第 1 轮已因此打回）。
  本机 `~/.local/opt/huixin-deps` 是 5.1.22，本地绿不代表 CI 绿；新增接口一律先查 5.0.14 的同一头文件。
  `updateUI()` 里 `list->append<HuixinCandidateWord>(...)` 是现有写法。
- `HUIXIN_DUAL` 读取照 `src/log.cpp:130` 的 `getenv` 写法；未设或不是 `1` 一律单轨。
- 现有 `tests/session/cases.tsv` 9 条全 PASS，改完必须仍全 PASS。probe 的时间用虚拟时钟，不要引入真实等待。

## 规则（照 issue §1 抄，不要自行发挥）

- **通用最优** = 基础列表第 1 条（`baseIndex == 0` 的那条）；**会话最优** = 重排后第 1 条。
- 单轨：重排后第 1 条且其 `session > 0` → 标记 `●`；其余无标记。
- 双轨（`HUIXIN_DUAL=1`）：会话最优 ≠ 通用最优，且会话最优 `session > 0.25` 时，顺序为 `[会话最优(●), 通用最优(○), 其余按基础顺序去重]`；否则退回单轨。
- 标记字段由 `PinyinSession` 产出（例如 `Candidate::badge`，值 `""` / `●` / `○`），插件与 probe 都直接读它，**禁止在 `updateUI` 或 probe 里各判一次**。
- 双轨只在同一 base 列表内调序，不新增候选、不改文本、不改 `s_norm` 公式。
- 不做淡出动画（fcitx5 无定时装饰接口），`●` 常显；PR 描述里写明这条与 `docs/PLAN.md` §3.2 的偏差。

## 步骤

1. `./scripts/build.sh` 确认基线绿。
2. `src/session_rank.h`：需要时给 `RankedIndex` 补字段（如 `isBaseBest`），不改 `rank()` 的打分公式。
3. `src/pinyin_core.h`：`Candidate` 加 `badge`（`std::string`，默认空）；`PinyinSession` 加 `setDualTrack(bool)`（默认关）。
4. `src/pinyin_core.cpp` 的 `rerank()`：先算出 `ranked_`，再按上面规则定顺序与 `badge`；双轨关闭时只给第 1 条挂 `●`，其余不动。
5. `src/huixin.cpp`：构造时读 `HUIXIN_DUAL`，每次新建会话时传给 `PinyinSession`；`updateUI()` 用 `badge` 调 `setCustomLabel`（空串不设置）。
6. `tools/session_probe.cpp`：加 `--dual 0|1`（默认 0），每步输出补 `cand0=<文本>|mark0=<badge>`、`cand1=<文本>|mark1=<badge>`；现有 `candN` 行格式不动，新字段追加在行尾或新起一行，别破坏旧断言。
7. `tests/session/cases.tsv` 追加 4 条用例（用现有指令拼，不新增指令也行）：
   - 单轨：退格重打后候选 0 `●`、候选 1 空标记；
   - 双轨开：会话最优与通用最优不同 → 候选 0 `●`、候选 1 `○`；
   - 双轨开但 `B_sess ≤ 0.25` → 无 `○`；
   - 双轨开但两个最优相同 → 无 `○`。
8. `VERSION` 改 `0.1.6`。

## 交付检查表（缺一条就算没做完）

```bash
./scripts/build.sh
cat VERSION                                   # 0.1.6
./build/huixin-session-probe --cases tests/session/cases.tsv; echo "exit=$?"      # 13 条全 PASS
./build/huixin-session-probe --cases tests/session/cases.tsv --dual 1; echo "exit=$?"
./build/huixin-learn-probe --cases tests/global/cases.tsv --dir build/learn-db; echo "exit=$?"
./scripts/build.sh --deb
dpkg-deb -c build/huixin-ime_0.1.6_*.deb | grep -E 'libhuixin\.so|huixin-addon\.conf|huixin\.conf|huixin-session-probe'
```

- 两组会话用例 `fail=0`、退出码 `0`；全局 10 条不回归。
- 双轨输出里能看到 `mark0=● mark1=○` 的实际行，贴进 PR。

## 明确禁止

- 不接配置面板、不读 `~/.config/fcitx5/`、不写任何用户配置或用户数据目录。
- 不改 `rank()` 的打分公式（`0.20/0.60/−0.50` 那套），只调序与标记。
- 不做淡出动画、不加 Qt/GTK 依赖。
- 不执行 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`。
- 不 `git commit`、不 `git push`、不开 PR、不关 issue —— 由调度器做。
- 代码、注释、提交信息里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. 上表每条命令的原始输出与 `echo $?`
4. 双轨输出中带 `mark0=●` 与 `mark1=○` 的原始行
5. 取舍说明（10 行以内）：为什么用 `Candidate::badge` 一处产出、双轨去重怎么保证不重复、为什么不动 `rank()`

## 第 1 轮审查意见（PR #35 已关，按此重做）

1. **构建阻塞**：`setComment` 是 fcitx5 5.1.9 才有的接口，CI 的 22.04（5.0.14）与 24.04（5.1.7）
   都报 `error: 'setComment' was not declared in this scope`。本地 `~/.local/opt/huixin-deps` 是 5.1.22，
   所以本地构建绿是假绿。改用 `setCustomLabel`（两版都有），标记显示在候选序号位置；
   PR 描述里写明与 issue §1「走 comment」的偏差与原因。
2. **交付证据**：上一版 PR 正文只有一句「构建通过」，交付检查表第 3、4 条没做。这次正文必须贴：
   - `./scripts/build.sh` 末 5 行；
   - `--cases`（不带 `--dual`）与 `--cases --dual 1` 两次的 `total=13 pass=13 fail=0`；
   - `huixin-learn-probe --cases tests/global/cases.tsv` 的 `total=10 pass=10 fail=0`；
   - `--trace` 或 `--dual 1` 里 `mark0=● mark1=○` 的原始行；
   - `./scripts/build.sh --deb` 末尾与 `dpkg-deb -c build/huixin-ime_0.1.6_*.deb | grep -E ...` 的输出。
3. 22.04 的 gcc 会报 `warning: missing initializer for member 'huixin::Candidate::badge'`
   （`pinyin_core.cpp:244`、`:295`）。给这两处聚合初始化补 `{}`，别留新告警。
4. 其余部分上一版已核对通过，照原样保留：范围和 VERSION（0.1.6）、双轨规则、13 条用例、
   `badge` 单点产出、未碰 `rank()` 公式。
