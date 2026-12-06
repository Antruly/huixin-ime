你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/PLAN.md（§4.2 模块、§4.3 打分、§3.3 信号分级、§3.4 会话的定义、§3.5 拆字拼装）、.github/issues/M4.md。对应 issue：https://github.com/Antruly/huixin-ime/issues/19

# 任务：会话学习（M4）

把「这一次的改法」留在会话里，下一次按键体现；会话结束即丢弃，不写盘。

## 允许改动的文件

- `src/session_rank.{h,cpp}`（新增）
- `src/huixin.{h,cpp}`
- `src/pinyin_core.{h,cpp}`
- `tools/session_probe.cpp`（新增，可执行 `huixin-session-probe`）
- `tests/session/cases.tsv`（新增）
- `CMakeLists.txt`、`VERSION`（改成 `0.1.4`）

**不要**动 `docs/`、`assets/`、`.github/`、`scripts/`、`tests/replay/`、`data/`。

## 步骤

1. 先跑 `./scripts/build.sh` 确认基线能编译。当前 `src/` 有 huixin、pinyin_core、correction、log 四组，
   M3 的 `Corrector` 在 `PinyinCore` 里，候选合并见 `src/pinyin_core.cpp` 的 `candidates()`。
2. `src/session_rank.{h,cpp}`：
   - 会话键 = (app_id, InputContext*, 空闲 < 5 min)，一个 InputContext 一份；
   - 会话证据表：候选文本 → 累积权重与最近时间，`w_ev = Σ exp(-(t-t_i)/180s)`；
   - 打分 `S = s_norm + 0.20·B_src + 0.60·B_sess - 0.50·B_pen`，`B_sess = 1-exp(-w_ev/60)`；
   - 对外只暴露：`observe(信号)`、`rank(基础列表)`、`evidenceCount()`、`reset()`。
3. `src/huixin.cpp`：采集四类信号（前缀截断只记不学、retype、retract、split），
   维护 run 与 `abandoned`，整句删除 > 8 字直接丢。时间用 `steady_clock`。
4. `src/pinyin_core.cpp`：`PinyinSession` 拿到重排后的列表；没有证据时返回原列表，
   **逐条与关闭学习一致**（硬条件）。同分保持原顺序。
5. `tools/session_probe.cpp` → `huixin-session-probe`，按 `.github/issues/M4.md` 第 4 条实现
   `--trace` / `--cases`，带可注入的虚拟时钟（`idle`），退出码 0/1/3。
   走插件同一套代码，不要在 probe 里另写判定。写 `tests/session/cases.tsv`：
   issue 里三条用例 + 四条 baseline（`nihao`、`zhongguo`、`de`、`shi`）。
6. `VERSION` 改 `0.1.4`。

## 硬规则

- C++20，4 空格缩进，不用制表符，行尾不留空白；中文注释，句子短。
- libime / fcitx5 接口先读头文件（`~/.local/opt/huixin-deps/usr/include/`），不凭记忆写。
- `keyEvent` 里不做文件 IO、不做网络、不做大分配；会话状态只在内存。
- 会话证据不写盘（落盘属于 M5），进程退出即消失。
- 不要 `git commit`、不要 `git push`、不要开 PR、不要关 issue —— 由调度器做。
- 代码、注释、提交信息里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. `./build/huixin-session-probe --trace tests/session/cases.tsv` 的原始输出（可截取到每条用例的前若干步）
4. `./build/huixin-session-probe --cases tests/session/cases.tsv` 的原始输出与 `echo $?`
5. `./scripts/build.sh --deb` 后 `dpkg-deb -c` 里与 libhuixin.so、两个 conf、huixin-session-probe 相关的行
6. 取舍说明（20 行以内）：各信号权重怎么定、哪些信号故意不收、为什么同分不换序
