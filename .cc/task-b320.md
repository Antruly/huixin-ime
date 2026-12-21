你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/panel/panel.cpp` 里控制显示/隐藏的逻辑（`AutoShow`、`switchToHuixin`、监听 fcitx5 当前输入法的 DBus/`InputMethodChanged` 那次判断——即「切到非会心输入法就隐藏面板」的地方），以及 `~/.config/huixin/panel.conf` 的键（AutoShow 等）。

# 任务：B320 切英文（非会心输入法/英文状态）时悬浮栏也保持显示

## 用户原话

> 「也就是切英文输入也要显示悬浮栏」

## 要做的

1. 找出目前「切走就隐藏」的判定（`currentInputMethod() != "huixin"` → hide 之类），改成：**当前输入法是 fcitx5 的键盘/英文布局（`keyboard-*`、`pinyin` 等英文态）时照样显示**，悬浮条按钮保持可点（设置/皮肤/表情/键盘等仍可用）
2. 英文态下的行为：
   - 面板上的全半按钮（B318 的 ☀/☾）仍反映当前状态
   - 点设置/皮肤/表情/键盘照常工作；`switchToHuixin()` 只在需要送键/中文的地方调用（例如键盘里的中文标点键）；纯英文操作不要强制切回中文
3. 配置项：`panel.conf` 里 `AutoShow` 语义改为「跟随输入法自动显隐」（默认 true 但**不再因切英文而隐藏**）；可增加 `HideOnEnglish=false` 默认（保底可关）
4. `--selftest` 加断言 `show_on_english=ok`（模拟 currentInputMethod=keyboard-us 时面板仍 visible 判定为真）
5. 文档 `docs/verification/b320.md`：写清判定表（会心/英文键盘/其它输入法 → 显示 or 隐藏）

## 验收（硬指标，贴原始输出）

- 面板 `--selftest` 贴 total/pass（含新断言）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
