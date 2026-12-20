你在仓库 ~/dev/huixin-ime 里工作。先读 `docs/ROADMAP.md` 的「M15 Windows / M16 macOS / M17 Android」与「架构前置要求」四节，以及根 `CMakeLists.txt`（`huixin_core` / `huixin_platform` / `huixin_host` / `huixin` 四个 target）。

# 任务：B274 架构前置——平台层去掉 Fcitx5 依赖（为 0.7 Windows / 0.8 macOS / 0.9 Android 铺路）

## 背景

0.4.0 已发布。下一阶段（0.6.x → 0.7.x）要出 Windows TSF / macOS InputMethodKit / Android IME，核心必须是纯 C++ 能独立编译。现状：

- `huixin_core` 已是静态库、`src/core/` 里没有 include fcitx5 头（这点已达标，保持）
- **但 `huixin_platform` 仍 `target_link_libraries(... Fcitx5::Utils)`** —— 这是平台层对 fcitx5 的硬绑定，Windows/macOS/Android 上没法直接用

## 要做的

1. 把 `huixin_platform` 里用到 `Fcitx5::Utils` 的地方（日志、路径、字符串工具等）逐个替换为 core 自己的一份最小实现（放在 `src/core/platform.h` 已有接口下，或新增 `src/platform/posix/`），使 `huixin_platform` **不再链接任何 Fcitx5 目标**
2. 把「数据目录 / 配置读写 / 时间源 / 日志落盘」收敛到 `platform::` 接口，`src/core/` 里**禁止出现 POSIX 专有调用**（`getenv`、`getpwuid`、`mkdir`、`unistd.h` 等一律走 platform）；用 `grep -rn` 做一次审计，审计结果写进验证文档
3. 探针（`tools/*_probe.cpp`）必须只依赖 `huixin_core` + `huixin_platform`，**不许链接 `huixin_host`/`huixin`**；把 `CMakeLists.txt` 里探针的依赖写成显式声明
4. 加一个「跨平台编译闸门」：在 `CMakeLists.txt` 里提供 `-DHUIXIN_CORE_ONLY=ON` 的选项，只构建 core + platform + 探针（不构建 fcitx5 宿主、不找 Fcitx5 依赖），并在 CI 里加一条 job（或本机脚本 `scripts/check-core-only.sh`）跑通它
5. 文档：`docs/ARCHITECTURE.md`（或现有设计文档）补一节「平台层边界」，写明四个 target 的依赖方向图，以及新增平台（win/mac/android）时的接入点

## 验收（硬指标，贴原始输出）

- `grep -rn "Fcitx5::" CMakeLists.txt` 里 **`huixin_platform` 与 `huixin_core` 的目标下不得再出现 Fcitx5 链接**（贴 grep 输出）
- `grep -rn "unistd.h\|getenv\|system(" src/core/` 结果为空（贴输出）
- `cmake -DHUIXIN_CORE_ONLY=ON -B build-core && cmake --build build-core` 成功，且构建产物里**没有** `libhuixin.so`（贴末几行 + `ls build-core/*.so` 结果）
- `./scripts/check-core-only.sh`（新脚本）退出码 0
- 常规 `./scripts/build.sh` 仍通过、`check-deb` 全过、`check-cli-selftest` 全过，所有现有探针断言不倒退（贴关键探针输出）
- `docs/verification/b274.md` 贴上述全部原始输出

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
