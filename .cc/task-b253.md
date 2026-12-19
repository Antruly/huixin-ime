# 任务：b253——huixin-panel 点击即消失、拖不动（task-b253，Closes #1144）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

用户实测 `huixin-panel` 悬浮工具条：悬停按钮高亮正常，**一按下鼠标整个条就消失**，浮条时隐时现；也因此拖不动（按下就 hide，`mousePressEvent` 之后窗口已不可见）。

根因方向：

1. 点击让 XWayland 窗口拿到焦点 → 输入焦点离开当前输入框 → 引擎/fcitx5 触发输入法变化 → 面板 `applyAutoShow()` 判定「当前不是会心」→ `hidePanel()`；
2. `setWindowFlags()` 只有 `FramelessWindowHint | Tool | WindowStaysOnTopHint`，缺 `Qt::WindowDoesNotAcceptFocus`，按下即激活（`WA_ShowWithoutActivating`、`WA_X11DoNotAcceptFocus` 已有）。

本单让点击不抢焦点、点击后 800ms 内与拖拽期间不许 hide，并把这套判定做成可无窗自测的纯函数；真机点击与拖拽由人验收。

## 已核实事实

- `origin/main` = `051661c`（`VERSION=0.3.117`；开工 `cat VERSION` 现读，第三位 +1，若 b252 #1143 已合则为 `0.3.118` → `0.3.119`）。
- `tools/panel/panel.cpp`（`051661c`，动手前按符号名复核）：
  - 构造函数第 161–169 行：第 162–163 行 `setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);`；第 165 行 `setAttribute(Qt::WA_ShowWithoutActivating);`；第 166 行 `setAttribute(Qt::WA_X11DoNotAcceptFocus, true);`；第 168 行 `setFocusPolicy(Qt::NoFocus);`。没有 `Qt::WindowDoesNotAcceptFocus`。
  - `Panel::applyAutoShow()` 第 371–385 行：`if (!autoShow()) return;`；`im = currentInputMethod()`；`im.isEmpty()` 直接 return；`im == "huixin"` → `showPanel()`，否则 `hidePanel()`。没有点击保护、没有拖拽判定。
  - `Panel::handleCommand()` 第 455–475 行：`"auto-hide"` 在 `autoShow()` 为真时直接 `hidePanel()`。
  - 按钮：`buildUi()` 第 216–226 行 `QToolButton` 已 `setFocusPolicy(Qt::NoFocus)`，`connect(..., &QToolButton::clicked, ...)` 走 `onButtonClicked()`（第 253–276 行）。
  - 拖拽：`mousePressEvent()` 第 536–543 行置 `dragging_ = true`、记 `dragOffset_ = globalPos - frameGeometry().topLeft()` 并 `accept()`（**没有** `QWidget::mousePressEvent`）；`mouseMoveEvent()` 第 545–552 行 `move(globalPos - dragOffset_)`；`mouseReleaseEvent()` 第 555–564 行置 `dragging_ = false` 并 `savePosition()`。
  - 位置：`savePosition()` 第 627–634 行写 `pos/x`、`pos/y` 到 `QSettings(configPath_, IniFormat)` 并 `sync()`；`restorePosition()` 第 612–625 行在 `positionOnScreen(saved)` 时 `move(saved)`，否则 `move(defaultPosition())`；`panelConfigPath()` 第 108 行 = `$XDG_CONFIG_HOME/huixin/panel.conf`。
  - 自检：`runSelftest()` 第 743–769 行，当前只跑 `selftestConfig()` / `selftestLock()` / `selftestDbus()` / `selftestMap()` 四项，stdout 单行 `selftest: config=ok lock=ok dbus=na map=ok`，全过退 0；**不建 QApplication、不建窗**。
  - `tools/panel/panel.h` 第 47 行注释与 `tools/panel/main.cpp` 第 30 行 `--selftest` 帮助都写「不建窗，验证配置、锁、D-Bus、按钮映射」。`Panel` 私有成员已有 `bool dragging_`、`QPoint dragOffset_`。
- 真机现状未验证（本机禁止动 fcitx5 / 桌面）；以用户描述为准。

## 要做

1. 窗口标志收成一个可测的纯函数（放 `tools/panel/panel.cpp`，在 `huixin::panel` 命名空间暴露，`panel.h` 加声明）：
   - `Qt::WindowFlags panelWindowFlags();` 返回 `Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus`。
   - 构造函数改用它 `setWindowFlags(panelWindowFlags());`，`WA_ShowWithoutActivating`、`WA_X11DoNotAcceptFocus`、`setFocusPolicy(Qt::NoFocus)` 全部保留。
2. 点击保护做成可无窗自测的纯函数（同文件、`panel.h` 声明）：
   - 常量 `constexpr qint64 kClickGuardMs = 800;`。
   - `bool shouldHideForIm(const QString &im, bool autoShowEnabled, qint64 nowMs, qint64 lastClickMs, bool dragging);`：`!autoShowEnabled` → false；`im.isEmpty()` → false；`im == "huixin"` → false；`dragging` → false；`nowMs - lastClickMs < kClickGuardMs` → false；其余 true。
   - `Panel` 加 `qint64 lastClickMs_ = 0;`（用 `QDateTime::currentMSecsSinceEpoch()` 取时间）。`mousePressEvent()` 里记 `lastClickMs_ = QDateTime::currentMSecsSinceEpoch();`，`onButtonClicked()` 开头同样记一次。
   - `applyAutoShow()` 的隐藏判定改走 `shouldHideForIm(im, true, now, lastClickMs_, dragging_)`：为真才 `hidePanel()`；`im == "huixin"` 仍 `showPanel()`。`handleCommand()` 的 `"auto-hide"` 分支在 `dragging_` 或距 `lastClickMs_` 不足 `kClickGuardMs` 时**不** hide（`"hide"` 显式命令不受限）。
3. 拖拽：`mousePressEvent()` 期间不 hide（靠上面 `dragging_` 判定，不另加定时器）；`mouseReleaseEvent()` 保留 `savePosition()` 写 `pos/x`、`pos/y`，松手后位置下次启动由 `restorePosition()` 读回。不要改为依赖窗口激活。
4. `runSelftest()` 在原有四项目之外增两项纯函数断言，输出行在原字段后追加 ` click_hides=<0|1> no_accept_focus=<1|0>`（字段顺序固定，原四个 `config=/lock=/dbus=/map=` 字段与顺序不动）：
   - `no_accept_focus=1`：`panelWindowFlags().testFlag(Qt::WindowDoesNotAcceptFocus)` 为真，且仍含 `FramelessWindowHint` / `Tool` / `WindowStaysOnTopHint`；不满足打 `no_accept_focus=0`。
   - `click_hides=0`：用 `shouldHideForIm` 验证四点——`("pinyin", true, 1000, 400, false)` 为 false（点击后 600ms 内不 hide）；`("pinyin", true, 1400, 400, false)` 为 true（800ms 后恢复隐藏）；`("pinyin", true, 99999, 0, true)` 为 false（拖拽中不 hide）；`("huixin", true, 99999, 0, false)` 为 false；任一不符打 `click_hides=1`。
   - 退出码：原四项与新增两项全过才退 0，否则退 1。同步更新 `panel.h` 第 47 行注释与 `main.cpp` 第 30 行帮助文案，把「配置、锁、D-Bus 与按钮映射」改成含「窗口标志与点击保护」（不改其它帮助行）。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；不启动 `huixin-panel` 真窗口、不碰 `fcitx5` / 用户桌面。
- 不改 `tools/panel/panel.cpp`、`tools/panel/panel.h`、`tools/panel/main.cpp`、`VERSION`、`docs/verification/b253.md` 之外的文件；不改 `--show/--hide/--toggle/--reset-position/--autostart` 行为与 `handleCommand()` 的 `"show"/"hide"/"toggle"` 语义；不改 `panel.conf` 键名（`pos/x`、`pos/y`、`visible`、`AutoShow`）。
- 不新增外部依赖（只用 Qt5 Widgets/DBus 与标准库现有头文件）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b253.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- 上述 `panelWindowFlags()` / `shouldHideForIm()` / `kClickGuardMs` / `lastClickMs_` 改动，`applyAutoShow()`、`handleCommand()`、`mousePressEvent()`、`onButtonClicked()` 的接入，以及 `runSelftest()` 新增 `click_hides`、`no_accept_focus` 两项与帮助/注释更新。
- `VERSION` 第三位 +1。
- `docs/verification/b253.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`tools/panel/panel.cpp`、`tools/panel/panel.h`、`tools/panel/main.cpp`、`docs/verification/b253.md`）；
  - `cat VERSION` 与 `./build/huixin-panel --help` 中含 `--selftest` 新文案的行；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./build/huixin-panel --selftest` 原文（`selftest: config=ok lock=ok dbus=na map=ok click_hides=0 no_accept_focus=1`，退出码 0）；`dbus=` 在本机可为 `na`；
  - `grep -n "WindowDoesNotAcceptFocus\|shouldHideForIm\|kClickGuardMs\|lastClickMs_" tools/panel/panel.cpp tools/panel/panel.h` 原文（证明标志、纯函数与接入点都在）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`（若脚本不改，确认仍全过）；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与 #1144 验收条目（真机点击/拖拽两项明确写「待人在会话里验收」，不算自动项未过）；写明 `--selftest` 两项新字段的取值与退出码。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 4 次。**第 3 次 Bash 之前先建 `docs/verification/b253.md` 骨架**（节标题 + 口径写满），第 8 次之前必须改过 `tools/panel/panel.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
