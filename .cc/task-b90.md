你在仓库 ~/dev/huixin-ime 里工作。先读 `CMakeLists.txt`、`src/` 目录结构、`docs/ROADMAP.md` 的「架构前置要求」一节。

# 任务：B90 核心与宿主解耦（跨平台前置，一次只做分层与构建，不改行为）

## 背景

路线图 0.7 Windows / 0.8 macOS / 0.9 Android 都要求同一套核心能换宿主。
现在 `src/` 里 fcitx5 类型（`fcitx::Key`、`fcitx::CandidateWord`、`fcitx::InputContext`）与 POSIX 路径、时间、日志混在业务代码里。
本单**只做物理分层与构建切分**，一行业务逻辑都不许改，所有探针输出必须与 main 逐字节一致。

## 要做的

1. **目录分层**（只移动文件与改 include，不改逻辑）
   - `src/core/`：`pinyin_core`、`session_rank`、`global_learner`、`phrase_table`、`punctuation`、`fuzzy`、`correction`、`shuangpin`、`smartset`、`config`（纯数据部分）
   - `src/fcitx5/`：`huixin.cpp`（插件主入口）、候选 Word 包装、addon 注册
   - 规则：`src/core/` 下任何文件**不许** `#include <fcitx*>`；用一个静态检查脚本证明
2. **构建切分**（`CMakeLists.txt`）
   - `libhuixin_core`（STATIC，只有 core）
   - `huixin`（SHARED，插件，链 `libhuixin_core`）
   - 所有 `tools/*_probe` 只链 `libhuixin_core`，不许链 fcitx5
3. **平台抽象（最小集，够 Android/Win 用即可）**
   - `src/core/platform.h`：`dataDir()`、`configDir()`、`nowMilliseconds()`、`appendLog(string_view)` 四个函数
   - Linux 实现在 `src/fcitx5/platform_posix.cpp`；core 只依赖头文件
   - 禁止在 core 里直接出现 `getenv("HOME")`、`/usr/share/`、`std::filesystem::path` 拼接系统路径
4. **静态检查脚本** `scripts/check-core-purity.sh`
   - 扫 `src/core/**`：出现 `#include <fcitx`、`getenv("HOME")`、`"/usr/`、`/home/` 即报错退出 1
   - 接入 CI 的一个新 job（或并入 lint）

## 验收（硬指标）

- `./scripts/build.sh` 通过，`libhuixin_core.a` 与 `libhuixin.so` 两个产物都在
- `./scripts/check-core-purity.sh` 输出 `core-purity: ok`
- **行为零变化**：`huixin-replay --mode full` 与 `--holdout 0.2` 的 `commits= top1= top3=` 逐项与 main 相同；六个主要探针（session / correction / split / smartpunct / paging / assemble）`total/pass` 与 main 相同
- `ldd build/tools/huixin-session-probe` 不含 `libFcitx5Core`
- `docs/verification/b90.md` 贴：purity 输出、两个产物 `ls -l`、replay 两侧对比、`ldd` 输出

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- **本单不许改任何业务逻辑**，只许移动文件、改 include、改 CMake、加脚本
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
