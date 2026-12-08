你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B8.md`。

# 任务：B8 悬浮工具条 `huixin-panel`

一单一件事：**一个独立进程的无边框小条**，能拖、能藏、切到会心时自动出现。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。真机拖动由人做。
- **不许 git commit / push / 开 PR / 合 PR**。
- 不许常驻轮询、不许网络、不许新依赖（Qt5 Widgets + D-Bus 是系统已有的）。
- 面板进程崩了不能影响 fcitx5：两者只通过 D-Bus 通信。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须把 `VERSION` 第三位 +1。

## 实现要点

### 0. 构建依赖（先做，否则后面全白搭）

- `CMakeLists.txt`：`find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets DBus)`，
  `huixin-panel` 目标开 `CMAKE_AUTOMOC ON`、链 `Qt5::Widgets` `Qt5::DBus`，`install()` 到 `/usr/bin`。
  主 addon、探针都不许链 Qt；Qt 缺了只在 configure 阶段报错，不许静默跳过 panel。
- CI（`.github/workflows/ci.yml`）：`apt-get install` 那行加 `qtbase5-dev`（22.04/24.04 都有）。
- 本机已把 Qt 5.15 的头文件、cmake 配置、qmake/moc/uic 放进
  `~/.local/opt/huixin-deps/usr`，`scripts/build.sh` 的本地前缀会自动带上；
  **不要** `apt install`，不要改 `/usr`。
- CPack：deb 的 `Depends` 补 `libqt5widgets5`、`libqt5dbus5`（22.04/24.04 包名一致）。

### 1. 新程序 `tools/panel/` → 安装为 `/usr/bin/huixin-panel`

- `main.cpp`：解析 `--toggle` / `--show` / `--hide` / `--selftest` / `--reset-position`
- 单实例：`QLockFile`（`~/.cache/huixin/panel.lock`）；第二个实例通过本地 socket 发 `toggle` 后退出
- 首次启动 `qputenv("QT_QPA_PLATFORM", "xcb")`，必须在 `QApplication` 构造前

### 2. 窗口

- `Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint`
- `setAttribute(Qt::WA_ShowWithoutActivating)`，点击不抢焦点
- 鼠标按下在非按钮区 → 记录偏移，`mouseMoveEvent` 里 `move()`；松开时写配置
- 位置存 `~/.config/huixin/panel.conf`（`QSettings`，键 `pos/x`、`pos/y`、`visible`）
- 超出屏幕时回到默认右下角

### 3. 按钮

七个圆角小按钮，图标用文字（设置/符号/表情/全半/键盘/短语/×），点击时：

- 调 `QDBusInterface("org.fcitx.Fcitx5", "/controller", "org.fcitx.Fcitx5.Controller1")`
  的 `SetCurrentIM` / 或直接 `QProcess::startDetached("fcitx5-remote", {"-s","huixin"})` 兜底
- 动作名与 B7 一致：`huixin-settings`、`huixin-symbols`、`huixin-emoji`、`huixin-fullwidth`、
  `huixin-vkeyboard`、`huixin-phrases`（`huixin-hide` 是面板自己的，不注册到引擎）

### 4. 自动显隐

订阅 `org.fcitx.Fcitx5.Controller1.InputMethodChanged`（没有就退化为 `QDBusConnection::sessionBus().connect` 到属性变化）；
当前是 `huixin` 就 `show()`，否则 `hide()`。配置项 `AutoShow=true`。

### 5. 自启

`data/huixin-panel.desktop` 装到 `/etc/xdg/autostart/`，`Exec=huixin-panel --autostart`。

### 6. 自检

`huixin-panel --selftest`：不建窗，验证四项并打印
`selftest: config=ok lock=ok dbus=<ok|na> map=ok`，全过才 0。

### 7. 文档

`docs/verification/b8.md`：命令、`--selftest` 原始输出、deb 内文件清单（含 `/usr/bin/huixin-panel`、
autostart、两个 tsv）、`check-deb` 的 `total=` 行；`docs/PLAN.md` 与 `README.md` 各加一行。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-panel --selftest` 全过（贴原始输出）
3. `huixin-replay` 与 `docs/verification/m9d.md` 逐项相同
4. `./scripts/check-deb.sh <deb>` 25/25，且 deb 内含 panel 与 autostart
5. `VERSION` 第三位已 +1
6. PR 正文含上述原始输出与 `docs/verification/b8.md`
7. CI 四项绿（22.04/24.04 都要装 `qtbase5-dev` 后编过、deb 里有 panel）
