你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/panel/panel.cpp` / `panel.h`（Qt5 悬浮工具条，已有本地 socket `panelSocketPath()` 与 DBus 通路，`--selftest` 七字段）、`src/fcitx5/huixin.cpp` 里与面板通信的部分（发消息给 panel 的函数）以及智能备用集相关代码（`src/core/smartset.*`、`huixin.cpp` 里「备用模式」「备用集」注释，约 770–1100 行）。

# 任务：B293 备用集浮层——输入位置上方再加一个会跟着同步的候选框（由 huixin-panel 画）

## 用户原话

> 「现在不是写了悬浮工具栏吗，能不能在这里做文章，比如自动备选的在输入位置上方弹出一个新的框，响应同步这些」

## 目标

输入法有「智能备用集」（按 `↑` 切换的那组候选）时，**在输入光标上方弹出一个新的小浮层**（由 `huixin-panel` 负责画），实时显示备用候选，跟着输入同步（换键/换页/清空都更新），鼠标点它也能选词。**不改 fcitx5 自带候选窗**（`Vertical Candidate List` 仍保持用户现在的值）。

## 要做的

1. **插件 → 面板 的消息**：`huixin.cpp` 在候选/备用集状态变化时（`updateUI` 那一带）通过已有 socket 发一条 `alt` 消息：`{keys, preedit, items:[{i:1,text:"会心",label:"⌥1"}...], caret:{x,y,w,h}, visible:true/false}`；`caret` 来自 `inputContext->frontend`/`panel` 能拿到的光标矩形（拿不到就手头现有 API；拿不到坐标时浮层贴屏幕底部居中，并在文档注明）
2. **面板收到消息**：新增一个无边框小窗口（子窗口或独立 `QWidget`），样式跟着主题（读 `~/.config/fcitx5/theme.conf` 不允许——**不要读 fcitx5 配置**；用与默认主题一致的固定色：底 `#F4EEE2`、边 `#D9D2C4`、字 `#1C2430`、选中 `#C9492F`/`#EFDACC`，圆角 8px，`WA_ShowWithoutActivating`、`Qt::WindowDoesNotAcceptFocus`、不抢焦点）
3. **同步**：收到 `visible:false` 或候选清空 → 立刻隐藏；位置按 `caret` 更新，放在光标**上方**（离光标 8px）；内容变化就地刷新，不闪
4. **可点选**：点浮层里第 k 项 → 通过 socket 回发 `alt_pick k` 给插件 → 插件走 `commitCandidate`（同 `↑` 后按数字选词的路径，`index` 记录要一致）；点击后浮层不消失（沿用 `lastClickMs_` 防隐藏）
5. **`--selftest`**：新增字段 `alt_overlay=ok`（能创建、能按消息显示/隐藏、能在无 DISPLAY 时不崩），原有七字段 `config/lock/dbus/map/click_hides/no_accept_focus/logo` 不变
6. **探针**：`huixin-smartset-probe`（或 `huixin-probe --smartset`）加一条：备用集激活时发出的 socket 消息含 `alt` 且项数与备用集一致（把消息落日志断言出来，不需要真桌面）
7. 文档：`docs/verification/b293.md` 说明浮层触发条件、坐标来源、无坐标降级、真机确认项留给人工

## 验收（硬指标，贴原始输出）

- 新增断言全过（贴 `total=… pass=…` 行：面板 selftest 与 smartset 探针各一行）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过，`huixin-panel --version --json` 不回归
- 手工（探针模拟消息）：发 `alt` 可见 → 再发 `visible:false` 隐藏 → 发 `alt_pick 2` 插件收到并上屏（用探针的假 inputContext 断言）
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面/不许改 `~/.config/fcitx5/`；不许 git commit / push / 开 PR / 合 PR
- 提交只加本单文件（不许 `git add -A`）
- 文档不出现工具名与家目录绝对路径
