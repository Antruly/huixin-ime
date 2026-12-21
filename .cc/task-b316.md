你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/panel/panel.cpp` 里 `huixin-settings` 分支（B299 改为启动 `huixin-settings-ui`）、`tools/settings_ui/main.cpp`（Qt5 设置中心，单窗口，5–6 页 + 皮肤页预览）、`tools/phrases_gui/main.cpp`（短语窗口，也是独立可执行）。

# 任务：B316 设置窗口单实例——反复点「设置」只保留一个窗口，再次点击把它提到最前

## 用户原话

> 「还有点击设置这个按钮，一直点会一直开多个，这个要限制一下，只能开一个，再点就显示至顶一下」

## 要做的

1. **`huixin-settings-ui` 单实例**：
   - 启动时用 `QLocalServer`/`QLocalSocket`（socket 名如 `huixin-settings-ui-<uid>`，路径放 `QStandardPaths::RuntimeLocation` 或 `~/.cache/huixin/`）或 `QLockFile` 探测已有实例
   - 已有实例在跑 → **不新建窗口**，把 `raise()` / `activateWindow()` 请求（`showNormal()` 若已最小化）发给已有实例，然后本进程退出（exit code 0）
   - 已有实例收到请求 → `raise()` + `activateWindow()`（Wayland 下激活受限就 `showNormal()` + 尝试 `QT_WINDOW_ACTIVATE`；写清降级）
   - 首次实例退出时清理 socket/lock 文件
2. **面板侧**：`huixin-settings` 点击仍 `QProcess::startDetached("huixin-settings-ui")`（单实例逻辑在 GUI 里做，面板不用改）；如 GUI 里已有 `--raise` 之类参数就用它
3. **短语窗口 `huixin-phrases-gui` 同样处理**（面板「短语」在设置中心里，但独立 binary 也能被多次启动）：同样单实例 + 提到最前
4. **`--selftest`**（`QT_QPA_PLATFORM=offscreen` 可跑）：断言
   - 第二个实例启动时检测到已存在并退出（不创建第二个窗口对象）
   - 已有实例收到 raise 请求调用 `raiseRequested=true`
   - 退出后 socket 文件被清（不残留导致下次误判「已有实例」）
5. 文档 `docs/verification/b316.md`：机制说明（QLocalServer vs QLockFile 选哪个、为何）、真机确认项留给人工

## 验收（硬指标，贴原始输出）

- `huixin-settings-ui --selftest` 新断言全过（贴 total/pass）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
