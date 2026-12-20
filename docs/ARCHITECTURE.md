# 会心输入法架构

## 1. 四个 target

| target | 类型 | 依赖 | 职责 |
|---|---|---|---|
| `huixin_platform` | 静态库 | 无 Fcitx5、无 Qt | 数据目录、配置/日志文件读写、时间源、环境开关、进程拉起、系统词库/模型路径 |
| `huixin_core` | 静态库 | `huixin_platform`、`LibIME::Pinyin`、`Threads` | 解码、排序、会话学习、全局学习、短语、标点、双拼、配置模型、事件日志、动作表、翻页模型 |
| `huixin_host` | 静态库 | `huixin_core`、`Fcitx5::Core`、`Fcitx5::Config`、`LibIME::Pinyin` | fcitx5 适配公共件：配置描述、事件日志接线、状态栏动作包装、面板通知 |
| `huixin` | 共享库 | `huixin_host`、`Fcitx5::Core`、`Fcitx5::Config` | fcitx5 插件入口 `Engine`，把按键与候选窗接到 core |

依赖方向（箭头指向被依赖方）：

```text
huixin (SHARED, fcitx5 插件)
  └── huixin_host (STATIC)
        ├── Fcitx5::Core / Fcitx5::Config
        ├── LibIME::Pinyin
        └── huixin_core (STATIC)
              ├── LibIME::Pinyin
              └── huixin_platform (STATIC)

探针 huixin-*-probe / 用户态工具
  └── huixin_core + huixin_platform（探针显式只声明这两个，不链 host / 插件）
```

规则：

- `huixin_platform` 与 `huixin_core` 不链接任何 `Fcitx5::*` 目标。
- `src/core/` 不 include fcitx5 头文件，也不直接调用 POSIX 专有接口。
  `scripts/check-core-purity.sh` 与 `scripts/check-core-only.sh` 把关。
- `tools/*_probe.cpp` 只链 `huixin_core` + `huixin_platform`，
  在 `CMakeLists.txt` 里逐个显式写出。
- `-DHUIXIN_CORE_ONLY=ON` 只构建 core、platform 与探针，不找 Fcitx5 / Qt5。

## 2. 平台层边界

`src/core/platform.h`（与 `src/core/system_data.h`）是 core 与平台实现之间唯一的契约。
core 只认这些函数，不认操作系统；Linux 实现放在 `src/platform/posix/platform_posix.cpp`。

| 能力 | 接口 | 说明 |
|---|---|---|
| 数据目录 | `platform::dataDir()` | Linux 为 `$XDG_DATA_HOME/huixin`，缺省 `~/.local/share/huixin` |
| 配置目录 | `platform::configDir()` | Linux 为 `$XDG_CONFIG_HOME/huixin`，缺省 `~/.config/huixin` |
| 日志目录 | `platform::logDir()` | 数据根下的 `logs`；事件日志按天落盘 |
| 时间源 | `nowMilliseconds()`、`systemNow()`、`formatLocalIso()`、`parseLocalIso()` | core 不直接读系统时钟，也不调用 `localtime_r` / `mktime` |
| 文件读写 | `fileStamp()`、`pathExists()`、`isRegularFile()`、`readTextFile()`、`writeTextFile()`、`appendTextFile()`、`createDirectories()` | 配置、日志与动作文件走这里；其余数据文件读写用标准库里跨平台文件流 |
| 配置读写 | `core/config.cpp` 的 `readConfigFile()` / `writeConfigFile()` / `loadConfig(CoreConfig&, …)` / `saveConfig(CoreConfig&, …)` | 底层文件 IO 走 `platform::`，宿主只做描述与桥接 |
| 日志 | `appendLog()`、`setLogLevel()` | core 不再调 fcitx5 日志；探针用 `setLogLevel(Error)` 保持输出干净 |
| 环境开关 | `envFlag()` | 只认值为 `1` 的布尔开关 |
| 进程 | `spawnDetached()` | 状态栏动作拉起外部程序；POSIX 实现在平台层 |
| 系统拼音资源 | `systemDictionaryPaths()`、`systemModelPaths()` | 按平台列候选路径，core 不拼系统路径 |

`src/core/event_log.{h,cpp}` 已下沉到 core：时间戳取 `platform::formatLocalIso(platform::systemNow())`，
落盘走 `platform::appendTextFile()`，不再依赖 fcitx5 事件循环或标准路径库。
`src/core/actions.{h,cpp}` 只保留动作表、快捷键匹配与回调分发；
`src/fcitx5/actions.cpp` 只负责把动作注册到 fcitx5 状态栏。
`src/core/paged_candidates.{h,cpp}` 给候选窗提供与工具包无关的翻页/光标口径。

## 3. 新增平台接入点

### 3.1 Windows TSF（0.7.x）

1. 新增 `src/platform/win/platform_win.cpp`，实现 `src/core/platform.h` 与
   `src/core/system_data.h` 的全部函数：数据目录 `%APPDATA%\huixin`、
   配置目录、日志目录、UTF-8 文件读写、Win32 时间、`CreateProcess` 版
   `spawnDetached`、系统词库/模型候选路径。
2. 在 `CMakeLists.txt` 里把 `huixin_platform` 的源文件换成 win 实现，
   保持目标名不变；`huixin_core` 与所有探针不改一行。
3. 新增 `src/platform/win/tsf/`：`ITfTextInputProcessor`、候选窗
   （Win32 / DirectWrite），按键处理复用 core 的 `PinyinSession`、
   `ActionsCore`、`PagedCandidates`、`EventLog`、`GlobalLearner`。
4. 用同一批 `tools/*_probe.cpp` 在 Windows 上跑断言。

### 3.2 macOS InputMethodKit（0.8.x）

1. 新增 `src/platform/mac/platform_mac.mm`（或纯 C++ `.cpp` 加平台 API），
   数据目录 `~/Library/Application Support/huixin`，SecureInput 场景由宿主
   映射为 `ActionContext::password = true` / `PinyinSession::setLearningEnabled(false)`。
2. 新增 `src/platform/mac/imekit/`：`IMKInputController` 包装 core；
   候选窗与按键适配只依赖 core 接口。
3. 平台 target 仍叫 `huixin_platform`；探针继续只链 core + platform。

### 3.3 Android IME（0.9.x）

1. 新增 `src/platform/android/platform_android.cpp`：应用私有目录来自
   JNI 传入的 `Context.getFilesDir()`，实现数据/配置/日志目录、文件读写、
   时间与 `spawnDetached`（不适用时返回 false）。
2. 新增 `src/platform/android/jni/`：JNI 桥接把 core 的候选、上屏文本、
   preedit 暴露给 Kotlin；UI 用 Compose 自绘候选栏与键盘。
3. 保持零网络权限；`huixin_platform` 不引入任何 Fcitx5 或 Qt 依赖。

### 3.4 通用验收

- 新平台先跑 `cmake -DHUIXIN_CORE_ONLY=ON -B build-core && cmake --build build-core`，
  确认产物里没有 `libhuixin.so`，且 `scripts/check-core-only.sh` 退出码 0。
- 再在宿主里走 `tools/*_probe.cpp` 同一套断言；真机打字验收由人在自己的会话里做。
