你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B8.md`。

# 任务：B8 悬浮工具条 `huixin-panel`

一单一件事：**一个独立进程的无边框小条**，能拖、能藏、切到会心时自动出现。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。真机拖动由人做。
- **不许 git commit / push / 开 PR / 合 PR**。
- 不许常驻轮询、不许网络、不许新依赖（Qt5 Widgets + D-Bus 是系统已有的）。
- 面板进程崩了不能影响 fcitx5：引擎发通知失败只许静默，不影响按键。
- `keyEvent` 里不做文件 IO、不做进程启动、不做 D-Bus 调用。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须把 `VERSION` 第三位 +1。

## 前情（上一版 PR #163 被打回的原因，先看再动手）

1. fcitx5 5.1.22 的 `org.fcitx.Fcitx.Controller1` **没有** `InputMethodChanged` 信号，
   也没有可读的当前输入法属性；`/org/freedesktop/IBus` 只有 `CreateInputContext`。
   组内 `Ctrl+Space` 切换输入法不会触发面板当前订阅的任何信号，所以「切到会心出现」
   在原实现里不会发生。
2. `Ctrl+Alt+H` 完全没有接入。
3. 重复启动无参数的 `huixin-panel` 直接退出，不会呼出已有窗口。

## 实现要点

### 0. 构建依赖

- `CMakeLists.txt`：`find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets DBus)`，
  `huixin-panel` 目标开 `CMAKE_AUTOMOC ON`、链 `Qt5::Widgets` `Qt5::DBus`，`install()` 到 `/usr/bin`。
  主 addon、探针都不许链 Qt；Qt 缺了只在 configure 阶段报错，不许静默跳过 panel。
- CI（`.github/workflows/ci.yml`）：`apt-get install` 那行加 `qtbase5-dev`（22.04/24.04 都有）。
- `release.yml` 只加 `qtbase5-dev` 这一项；**不要**顺手补 libime / boost 开发包，
  与本单无关的改动一律不做。
- 本机已把 Qt 5.15 的头文件、cmake 配置、qmake/moc/uic 放进
  `~/.local/opt/huixin-deps/usr`，`scripts/build.sh` 的本地前缀会自动带上；
  **不要** `apt install`，不要改 `/usr`。
- CPack：deb 的 `Depends` 补 `libqt5widgets5`、`libqt5dbus5`（22.04/24.04 包名一致）。

### 1. 新程序 `tools/panel/` → 安装为 `/usr/bin/huixin-panel`

- `main.cpp`：解析 `--toggle` / `--show` / `--hide` / `--selftest` / `--reset-position` / `--autostart`
- 单实例：`QLockFile`（`~/.cache/huixin/panel.lock`）；第二个实例通过本地 socket
  （`~/.cache/huixin/panel.sock`）把动作转给已有实例
- **无参数重复启动也必须呼出已有窗口**：`Mode::Run` 转发 `show`，不能直接退出
- 首次启动 `qputenv("QT_QPA_PLATFORM", "xcb")`，必须在 `QApplication` 构造前

### 2. 窗口

- `Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint`
- `setAttribute(Qt::WA_ShowWithoutActivating)`，点击不抢焦点
- 鼠标按下在非按钮区 → 记录偏移，`mouseMoveEvent` 里 `move()`；松开时写配置
- 位置存 `~/.config/huixin/panel.conf`（`QSettings`，键 `pos/x`、`pos/y`、`visible`、`AutoShow`）
- 超出屏幕时回到默认右下角

### 3. 按钮

七个圆角小按钮，图标用文字（设置/符号/表情/全半/键盘/短语/×）：

- 动作名与 B7 一致：`huixin-settings`、`huixin-symbols`、`huixin-emoji`、`huixin-fullwidth`、
  `huixin-vkeyboard`、`huixin-phrases`（`huixin-hide` 是面板自己的，不注册到引擎）
- 设置：先 `SetCurrentIM("huixin")`（失败用 `fcitx5-remote -s huixin` 兜底），再起 `fcitx5-configtool`
- 短语：切到会心后创建/打开 `~/.config/huixin/phrases.txt`
- 符号/表情/全半/键盘：5.1.22 没有跨进程触发 `SimpleAction` 的入口，做不到上屏；
  **点击后必须在面板上给出可见反馈**（例如在条上短暂显示「符号：Ctrl+;」），
  不能点了什么都不发生。这一降级写进 `docs/verification/b8.md`，并注明要人来决定是改需求还是换方案。

### 4. 自动显隐（这次必须真能用）

- 不再依赖 `/controller` 的输入法信号（实测没有）。改为**引擎在 `activate` / `deactivate` 里
  向面板已有的本地 socket 发命令**：
  - 切到会心：连 `$XDG_CACHE_HOME/huixin/panel.sock` 发 `auto-show`
  - 切走：发 `auto-hide`
  - 连接失败（面板没起）静默返回；不许阻塞、不许重试、不许在 `keyEvent` 里做
- 面板收到 `auto-show` / `auto-hide` 时看 `AutoShow`：为真才显/藏；显式的 `--show` / `--hide`
  不受 `AutoShow` 限制
- 保留现有的 `InputMethodGroupsChanged` / `NameOwnerChanged` 订阅作为开机与 fcitx5 重启后的兜底，
  但**不能**把主路径写成「等一个不存在的信号」
- 不常驻轮询；无事件时 CPU 占用为 0

### 5. 快捷键 `Ctrl+Alt+H`

- 在 `src/actions.cpp` 注册动作 `huixin-panel-toggle`（短文本「工具条」），快捷键 `Ctrl+Alt+H`
- 回调只做一件事：`spawnDetached({"huixin-panel", "--toggle"})`
- 缓冲非空时也要生效（它是切工具条，不是打字动作）；密码框里不生效
- 不动其它动作的快捷键与顺序

### 6. 自启

`data/huixin-panel.desktop` 装到 `/etc/xdg/autostart/`，`Exec=huixin-panel --autostart`。

### 7. 自检

`huixin-panel --selftest`：不建窗，验证四项并打印
`selftest: config=ok lock=ok dbus=<ok|na> map=ok`，全过才 0。

### 8. 文档

`docs/verification/b8.md`：命令、`--selftest` 原始输出、deb 内文件清单（含 `/usr/bin/huixin-panel`、
autostart、tsv）、`check-deb` 的 `total=` 行；说明引擎→面板走 socket 的原因（附
`busctl --user introspect org.fcitx.Fcitx5 /controller` 里没有输入法变更信号的证据）；
`docs/PLAN.md` 与 `README.md` 各加一行。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-panel --selftest` 全过（贴原始输出）
3. `huixin-actions-probe` 全过，且新增的 `huixin-panel-toggle` 动作与 `Ctrl+Alt+H` 在输出里可见
4. `huixin-replay` 与 `docs/verification/m9d.md` 逐项相同
5. `./scripts/check-deb.sh <deb>` 全过（当前应为 28/28，贴 `total=` 行），deb 内含 panel 与 autostart
6. `VERSION` 第三位已 +1
7. PR 正文含上述原始输出与 `docs/verification/b8.md`
8. CI 四项绿（22.04/24.04 都要装 `qtbase5-dev` 后编过、deb 里有 panel）

真机拖动、切输入法显隐、`--toggle` 由人验收，PR 里注明「待人工」。

## 上一次打回（PR #165）的硬要求

上一版代码与指标全过（build、deb 28/28、replay 逐行相同、selftest、actions-probe 31/31、CI 四项绿），
只因证据本身不合格被打回。这两条这次必须满足：

1. **证据里不许出现带工具名的路径**。`huixin-actions-probe` 的输出会带上临时目录，
   会话缓存目录正好含代理工具名（`~/.` 开头、`cache/scratch`），既违反仓库硬规则，也活在会被清掉的目录里。
   跑探针前先 `export TMPDIR=/tmp`，粘出来的三条 `path=` 必须是 `/tmp/huixin-actions-probe/...`。
   PR 正文里同样这几行也要一起换。
2. **测试脚本要能被人重跑**。`docs/verification/b8.md` 里「单实例转发」「引擎→面板通知」两节的证据
   不能只引用 `/tmp` 下的脚本名，必须把那两个测试程序的完整源码贴进对应小节
   （不必入库成独立文件），让人照着就能跑出同样的输出。
