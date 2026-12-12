# 会心输入法 路线图

版本号：第二位 = 阶段（人工拍板），第三位 = 每次打包递增。

## 依赖与网络约束（全阶段适用）

- **默认零网络**：核心与插件不链接任何网络库，也没有网络调用路径。
- 唯一的本地通信是面板单实例用的 `QLocalSocket`（AF_UNIX，不经网络栈）。
- 将来若需网络/Web 能力（如局域网同步），**统一用 libuvcpp / libuv**；禁止 curl、httplib、Qt Network 等其它网络栈。服务端同样用 C++ + libuvcpp。
- 网络层也要能在 Windows/macOS/Android 编译，必须走 `platform::` 抽象，core 里不许直连 socket API。

## M11 · 0.3.x 稳定性与架构

| 单 | 内容 | 验收 |
|---|---|---|
| b90 | 核心与宿主解耦：`src/core` 纯标准库、`src/fcitx5` 唯一适配层、`libhuixin_core` 静态库、探针只链 core、`platform::` 四函数、`check-core-purity.sh` | 行为零变化，`ldd` 探针无 libFcitx5Core |
| b85 | nearby 召回 `located 41→≥55` | 逐行 `worse=0` |
| b84 | 冷启动切分认单字母音节（`wrzs`/`wurzs`） | 前 5 命中 |
| b86 | 冷启动候选表补 7 个常用词 | ≥3 条进前 10 |
| b87 | 空闲机性能基准（3 轮 × 20 万事件，`perf/baseline.tsv`） | 数字可复现 |
| b88 | 长句解码超时保护（>16 键退增量解码） | 32 键连打 p99 ≤ 8ms |

## M12 · 0.4.x 语言能力

中英混输（`hello中国`）、用户词库 txt 导入 + `huixin-dict`、简繁全局切换、数字金额大写、专业词库包（编程/医学/法律）。

## M13 · 0.5.x 体验与外观

自绘候选窗评估（X11 先行、Wayland layer-shell 试验，只出报告与原型）、短语编辑器 GUI、学习可视化、多套主题。

## M14 · 0.6.x 多设备与运维

局域网学习数据同步（**libuvcpp 实现**，手动配对码）、`huixin-doctor` 诊断、PPA 与 24.04/26.04 双轨打包。

## M15 · 0.7.x Windows

TSF 适配层 + Win32/DirectWrite 候选窗；数据目录 `%APPDATA%\huixin`；复用同一套 core 与探针。

## M16 · 0.8.x macOS

InputMethodKit + ObjC++ 桥接；数据目录 `~/Library/Application Support/huixin`；SecureInput 场景零记录。

## M17 · 0.9.x Android

`InputMethodService` + Kotlin/Compose 候选栏，JNI 复用同一 C++ core；**不申请网络权限**（硬性检查）。

## 架构前置要求（0.3.x 内必须完成）

1. `src/core/` 只依赖标准库，不 include 任何 fcitx5 头文件；`src/fcitx5/` 是唯一适配层。
2. 构建切分为 `libhuixin_core`（静态）+ 插件两个 target，探针只链 core。
3. 数据目录、配置、时间源、日志走 `platform::` 接口，core 内禁止 POSIX 专有调用。
4. `tools/*_probe.cpp` 只依赖 core，保证 Windows/macOS/Android 上能跑同一套断言。

不完成这四条，0.7 之后会变成重写而不是适配。
