你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/PLAN.md（§4.3 打分里的全局学习公式、§4.4 存储）、.github/issues/M5.md。对应 issue：https://github.com/Antruly/huixin-ime/issues/30

# 任务：全局学习（M5）

把跨会话的强信号沉淀成 `weights.tsv`：多会话才学、熵门控、30 天半衰期、2000 条上限、可撤销、重启仍在。默认关。本轮**不接候选排序**。

## 允许改动的文件

- `src/global_learner.{h,cpp}`（新增）
- `src/session_rank.{h,cpp}`（强信号带 `pattern`，加待取队列）
- `src/huixin.{h,cpp}`
- `tools/learn_probe.cpp`（新增，可执行 `huixin-learn-probe`）
- `tests/global/cases.tsv`（新增）
- `CMakeLists.txt`、`VERSION`（改成 `0.1.5`）

**不要**动 `docs/`、`assets/`、`.github/`、`scripts/`、`tests/replay/`、`tests/session/`、`data/`。

## 执行预算（硬性）

这一单 200 轮。先接线后写逻辑，骨架没进构建之前不要写第二块逻辑。

- **第 1–20 轮：只读** `src/log.{h,cpp}`（异步落盘的现成写法）、`src/correction.cpp:110-135`（数据目录算法）、
  `src/session_rank.{h,cpp}` 的 `SessionTracker::noteCommit`、`src/huixin.cpp` 的 `reset` / `commitCandidate`。
  不要通读 LibIME 头文件，不要读 `~/.local/opt` 下的库源码。
- **禁止在 `/tmp` 写原型**。要试行为就写进 `src/`，用 `./scripts/build.sh` 加
  `./build/huixin-learn-probe` 看结果。
- 顺序固定：
  1. 建 `src/global_learner.h` 与 `src/global_learner.cpp`（类声明 + 空实现，能编译）；
  2. 立刻把 `src/global_learner.cpp` 加进 `CMakeLists.txt` 的 `huixin-core` 源文件列表；
  3. 跑 `./scripts/build.sh` 变绿，`grep -n global_learner CMakeLists.txt` 有输出；
  4. 之后才填逻辑，每加一段重新构建一次。
- 每 20 轮 `git status --porcelain` 自查：出现新 `.cpp` 而 `CMakeLists.txt` 没改就是漏注册，立刻补。
- 第 150 轮起停止加功能，只跑文末「交付检查表」；第 190 轮前必须全过。连续两轮无文件改动就停下写卡点，不要空转。

## 已核实的事实（本机实测，直接用，别再探）

- 构建走 `~/.local/opt/huixin-deps/usr`，`./scripts/build.sh` 与 `--deb` 都已验证可用。
- `SessionTracker::noteCommit(const std::string &text, const std::string &keys, SourceKind kind)`
  已经拿到当次解码用的 `keys`，直接把 `pattern = keys` 塞进 `SessionSignal` 即可，不用再猜。
- `SessionSignal` 现有字段：`kind` / `target` / `rejected` / `confidence` / `source`（`src/session_rank.h`）。
  加 `pattern` 即可；`retract` 用 `keys`、`split` 用 `abandoned_.keys`、`retype` 用 `keys`。
- 数据目录算法照 `src/correction.cpp:122-126`：先 `XDG_DATA_HOME`，再 `HOME/.local/share`。
- 异步落盘照 `src/log.{h,cpp}`：后台线程 + 队列 + 条件变量，`keyEvent` 只入队。
  `EventLog` 的开关是 `HUIXIN_LOG`（`log.cpp:130`），学习开关照这个写法用 `HUIXIN_LEARN`。
- `PinyinSession::select` 在 `src/pinyin_core.cpp`，会话层的上屏进 `tracker_.noteCommit(...)`；
  `Engine::reset`（`src/huixin.cpp:133` 起）已经调 `resetSession()`，会话结束的挂点就在这里。
- 现有 `tests/session/cases.tsv` 9 条全 PASS，别动。

## 步骤

1. 跑 `./scripts/build.sh` 确认基线能编译。
2. `src/global_learner.h` 定接口（对外只暴露这几件事）：
   ```cpp
   struct LearnConfig { bool enabled; std::string dir; std::size_t maxEntries; double wMax;
                        double etaStrong; double etaWeak; std::size_t strongN, strongSessions;
                        std::size_t weakN, weakSessions; double minConfidence; double halfLifeDays; };
   struct LearnedEdge { std::string pattern, target, source; };   // 一条会话信号
   class GlobalLearner {
   public:
       explicit GlobalLearner(LearnConfig config);
       ~GlobalLearner();
       void endSession(const std::vector<LearnedEdge> &edges);   // 结算本会话
       void noteCommit();                                        // 上屏计数，50 次置脏
       void flush();                                             // 后台线程刷盘
       bool reload();                                            // 读盘，模拟重启
       bool undo(const std::string &pattern, const std::string &target);
       void decay(std::chrono::system_clock::time_point now);    // 半衰期
       std::size_t size() const;
       std::string path() const;
   };
   ```
   实现要点：每会话每 `(pattern,target)` 只计 1；`n_eff`/`sessions` 跨会话累加；熵按 target 的会话数分布算；
   `Δ = η·conf·(1 − w/w_max)`；`w *= 0.5^(Δdays/30)`；`conf < 0.6` 不写；超 2000 按 `last` 升序淘汰。
3. `src/session_rank.{h,cpp}`：`SessionSignal` 加 `pattern`；`SessionTracker` 累计门控通过的强信号
   （`retract` / `split` / `retype`），提供 `takeStrongSignals()`（取走后清空）。不在学习者里重判。
4. `src/huixin.cpp`：
   - 构造时读 `HUIXIN_LEARN`，建 `GlobalLearner`；关的时候不建目录、不起线程；
   - `Engine::reset` 与会话超时处把 `takeStrongSignals()` 交给 `endSession`；
   - `logCommit` 成功后 `noteCommit()`；析构时 `flush()`；
   - 密码框（`loggable()` 为假）不进队列。
5. `tools/learn_probe.cpp` → `huixin-learn-probe`，按 issue §7 实现指令与退出码，
   `--dir` 必须指到 `build/` 下的目录，绝不用用户目录。虚拟时钟用可注入的 `now`。
6. `tests/global/cases.tsv` 按 issue §7 的 10 条写全，制表符分隔，`#` 开头是注释。
7. `VERSION` 改 `0.1.5`；`CMakeLists.txt` 里 `huixin-learn-probe` 链接 `huixin-core`，
   随 deb 装到 `/usr/bin`（照 `huixin-probe` 的写法）。

## 交付检查表（缺一条就算没做完，提交前逐条跑）

```bash
# 0. 自检：新文件注册、版本号变化（无输出且 exit=0 才算过）
./scripts/check-delivery.sh origin/main; echo "exit=$?"
# 1. 新代码真的进了构建
grep -n 'global_learner\|learn_probe' CMakeLists.txt
# 2. 信号真的接上了
grep -rn 'takeStrongSignals\|endSession\|HUIXIN_LEARN' src/huixin.cpp src/session_rank.cpp
# 3. 版本
cat VERSION                      # 必须是 0.1.5
# 4. 用例：两组都 fail=0、退出码 0
./scripts/build.sh
./build/huixin-learn-probe --cases tests/global/cases.tsv --dir build/learn-db; echo "exit=$?"
./build/huixin-learn-probe --cases tests/global/cases.tsv --dir build/learn-db --max-entries 5; echo "exit=$?"
# 5. 落盘内容与原子写
find build/learn-db -name weights.tsv -exec cat {} \;
find build/learn-db -name '*.tmp'      # 必须无输出
# 6. 包里有东西
./scripts/build.sh --deb && dpkg-deb -c build/huixin-ime_0.1.5_*.deb | grep -E 'libhuixin\.so|huixin-addon\.conf|huixin\.conf|huixin-learn-probe'
```

任何一条没有预期输出，就继续改，不要提交。

## 明确禁止

- 不接候选排序、不改 `session_rank` 的 `rank()` 公式、不碰 `tests/session/`；
- 不在 `keyEvent` 里做文件 IO 或建目录（后台线程做）；
- 不在 probe 里另写一套门控/衰减；
- 不读 `.cc/` 下的队列、状态、日志；
- 不执行 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl` —— 会打断用户正在用的输入法。

## 硬规则

- C++20，4 空格缩进，不用制表符，行尾不留空白；中文注释，句子短。
- libime / fcitx5 接口先读头文件（`~/.local/opt/huixin-deps/usr/include/`），不凭记忆写。
- 会话证据不写盘；只有门控通过的跨会话权重才落盘，且默认关。
- 密码框永不记录。
- 不要 `git commit`、不要 `git push`、不要开 PR、不要关 issue —— 由调度器做。
- 代码、注释、提交信息里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. 两组 `--cases` 的原始输出与 `echo $?`
4. `weights.tsv` 原文（`cat`）与 `find ... -name '*.tmp'` 的空输出
5. `dpkg-deb -c` 里与 `libhuixin.so`、两个 conf、`huixin-learn-probe` 相关的行
6. 取舍说明（20 行以内）：熵怎么算、阈值为什么这样取、刷盘为什么放后台、撤销为什么立即写
