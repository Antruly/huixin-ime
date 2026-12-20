# 会心输入法 路线图（M11–M17）

版本号规则：第二位 = 阶段，第三位 = 每次打包递增。第二位与 tag 由人工拍板。

## 依赖与网络约束（全阶段适用）

- 默认零网络：核心与插件不链接任何网络库，也没有网络调用路径。
- 需要单实例/进程间通信时，只用 AF_UNIX 本地套接字（Qt 侧 `QLocalSocket`），不经网络栈。
- 将来若要联网（如局域网学习数据同步），统一用 libuvcpp / libuv；禁止 curl、httplib、Qt Network 等其它网络栈，服务端同样用 C++ + libuvcpp。
- 网络层要在 Windows / macOS / Android 上可编译，走 `platform::` 抽象，core 里不许直连 socket API。

## M11 · 0.3.x 稳定性收口

| 单 | 内容 | 验收 |
|---|---|---|
| b85 | nearby 召回 `located 41 → ≥55` | 逐行 `worse=0`，holdout 不掉 |
| b84 | 冷启动切分认单字母音节（`wrzs`/`wurzs` → 无人值守） | 两条前 5 命中 |
| b86 | 冷启动候选表补 7 个常用词 | 补词后位置 ≤3 |
| b87 | 性能干净基准（空闲机 3 轮 × 20 万事件，落 `perf/baseline.tsv`） | 数字可复现，忙机数据作废 |
| b88 | 长句解码超时保护（>16 键退增量解码） | 32 键连打 p99 ≤ 8ms |

## M12 · 0.4.x 语言能力

| 单 | 内容 | 状态 |
|---|---|---|
| b89 | 中英混输（`hello中国` 不分段） | 已完成；`huixin-mixed-probe` 14/14，遗留 `hello中国` 不分段未通过（见 `docs/verification/v0.4.x.md` §6） |
| b101 | 用户词库 txt 导入 + `huixin-dict` 工具（原 b90 编号已让给核心与宿主解耦） | 已完成；`huixin-dict --selftest` 12/12，导入候选命中（见 `docs/verification/v0.4.x.md` §2.2） |
| b91 | 简繁全局切换 | 已完成；`huixin-t2s-probe` 28/28 |
| b92 | 数字金额大写 | 已完成；`huixin-money-probe` 21/21、`huixin-money-key-probe` 21/21 |
| b93 | 专业词库包（编程 / 医学 / 法律） | 已完成；`huixin-profdict-probe` 41/41，三包各 2100 条 |

## M13 · 0.5.x 体验与外观

| 单 | 内容 |
|---|---|
| b94 | 自绘候选窗评估（路线 A，X11 先行、Wayland layer-shell 试验，只出报告 + 原型） |
| b95 | 短语编辑器 GUI |
| b96 | 学习可视化（哪些词被提权、来源、时间） |
| b97 | 多套主题（墨 / 象牙 / 高对比） |

## M14 · 0.6.x 多设备与运维

| 单 | 内容 |
|---|---|
| b98 | 学习数据局域网同步（手动配对码） |
| b99 | `huixin-doctor` 崩溃自助诊断 |
| b100 | 打包：PPA / 24.04 + 26.04 双轨 |

## M15 · 0.7.x Windows

目标：Windows 10/11，TSF（Text Services Framework）输入法。

- 核心复用：`pinyin_core` / `session_rank` / `global_learner` / `phrase_table` / `punctuation` / `smartset` 全部平台无关，编译为静态库
- 新增：`platform/win/tsf` 适配层（`ITfTextInputProcessor` + 候选窗），输入法与候选 UI 用 Win32/DirectWrite 自绘
- 数据目录：`%APPDATA%\huixin`，与 Linux 侧 `~/.local/share/huixin` 结构一致，可直接用 `learn export/import` 搬迁
- 验收：基本打字、学习闭环、候选窗、皮肤，与 Linux 侧同一批探针（探针本身跨平台编译）

## M16 · 0.8.x macOS

目标：macOS 13+，InputMethodKit。

- 新增：`platform/mac/imekit`（`IMKInputController` + 候选窗），ObjC++ 桥接同一套 C++ 核心
- 数据目录：`~/Library/Application Support/huixin`
- 特殊项：SecureInput 场景零记录（对应 Linux 的密码框规则）、触控板/键盘布局适配
- 验收：同上

## M17 · 0.9.x Android

目标：Android 8+，`InputMethodService`。

- 核心复用同一 C++ 库，经 JNI 暴露；UI 用 Kotlin + Compose 自绘候选栏与键盘
- 数据目录：应用私有目录 + 系统备份规则
- 特殊项：输入法必须离线、零网络；候选栏高度与手势冲突处理；多语言键位
- 验收：同上，另加「不申请网络权限」的硬性检查

## 架构前置要求（现在就要做，不能等到 0.7）

1. **核心与宿主解耦**：`src/core/` 只依赖标准库，不 include 任何 `fcitx5` 头文件；`src/fcitx5/` 是唯一适配层。
2. **构建切分**：`libhuixin_core`（静态）+ `huixin_fcitx5`（插件）两个 target，探针只链 core。
3. **平台抽象**：数据目录、配置读写、时间源、日志落盘走 `platform::` 接口，禁止在 core 里出现 POSIX 专有调用。
4. **探针跨平台**：`tools/*_probe.cpp` 只依赖 core，保证在 Windows/macOS/Android 上能直接跑同一套断言。

以上四条建议在 0.3.x 内完成拆分，否则 0.7 之后会变成重写。
