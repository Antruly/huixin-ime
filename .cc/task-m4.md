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
   - **`CMakeLists.txt` 里把 `src/session_rank.cpp` 加进 `huixin-core` 的源文件列表**。
     新文件不注册就不会被编译，构建照样「通过」——这种通过不算数，见文末检查表。
3. `src/huixin.cpp`：采集四类信号（前缀截断只记不学、retype、retract、split），
   维护 run 与 `abandoned`，整句删除 > 8 字直接丢。时间用 `steady_clock`。
   `SessionRanker` 挂到每个 `InputContext` 的会话状态上，`reset` / 失焦 / 切应用 / 空闲 5 分钟清空。
4. `src/pinyin_core.cpp`：`SessionRanker` 作为 `PinyinSession` 的成员，在 `candidates()`
   返回前调用 `rank()`；没有证据时返回原列表，**逐条与关闭学习一致**（硬条件）。同分保持原顺序。
   这个文件只允许动 `candidates()` 及其新增的成员，**不许改任何常量值**。
5. `tools/session_probe.cpp` → `huixin-session-probe`，按 `.github/issues/M4.md` 第 4 条实现
   `--trace` / `--cases`，带可注入的虚拟时钟（`idle`），退出码 0/1/3。
   走插件同一套代码，不要在 probe 里另写判定。写 `tests/session/cases.tsv`：
   issue 里三条用例 + 四条 baseline（`nihao`、`zhongguo`、`de`、`shi`）。
   **`CMakeLists.txt` 里 `add_executable(huixin-session-probe tools/session_probe.cpp)`，
   链接 `huixin-core` 与 LibIME 的 Pinyin 目标，并随 deb 安装到 `/usr/bin`**（看现有 `huixin-probe` 怎么写的，照着来）。
6. `VERSION` 改 `0.1.4`。

## 交付检查表（缺一条就算没做完，提交前自己逐条跑）

```bash
# 1. 新代码真的进了构建：两个符号都要有输出
grep -n 'session_rank\|session_probe' CMakeLists.txt
# 2. 重排真的接上了：results 不能为空
grep -rn 'SessionRanker' src/pinyin_core.cpp src/huixin.cpp
# 3. 版本真的改了
cat VERSION                      # 必须是 0.1.4
# 4. 产物真的存在
./scripts/build.sh && ls -l build/huixin-session-probe
# 5. 用例真的跑过
./build/huixin-session-probe --cases tests/session/cases.tsv; echo "exit=$?"   # 必须 exit=0，输出无 FAIL
# 6. 包里有东西
./scripts/build.sh --deb && dpkg-deb -c build/huixin-ime_0.1.4_*.deb | grep -E 'libhuixin\.so|huixin-addon\.conf|huixin\.conf|huixin-session-probe'
```

任何一条没有预期输出，就继续改，不要提交。

## 明确禁止

- 不要改 `kMaxCandidates`、`kMaxDecodedVariants` 这类与本任务无关的常量。
- 不要只新增文件而不接进 `CMakeLists.txt`；没编译的代码等于没写。
- 不要用「构建通过」当完成证据——构建通过不代表新代码被编译。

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
