你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/huixin-theme`（bash，负责写 `~/.config/fcitx5/conf/classicui.conf` 的 `Theme=` 一行）、`tools/panel/panel.cpp`（Qt5 悬浮工具条，`buttonSpecs()` + `onButtonClicked` + `--selftest`）、`data/themes/`（huixin / huixin-ink / huixin-ivory / huixin-contrast）、打包脚本 `CMakeLists.txt` 与 `scripts/check-deb.sh`。

# 任务：B292 默认皮肤开箱启用 + 可还原 + 悬浮条里切换皮肤

## 用户原话

> 「那这个皮肤能在安装的时候设置为默认皮肤吗，自动调整这些设置，支持还原，在悬浮工具栏这边支持操作切换皮肤」

## 追加（用户原话：「你这个悬浮工具栏也要有皮肤吧，适配目前的皮肤，选了要支持替换，而且我觉得这个logo图标太小了」）

- **悬浮条 `huixin-panel` 也跟随当前皮肤**：启动时与切换皮肤后读 `~/.config/fcitx5/conf/classicui.conf` 的 `Theme=`（只读这一个键，别写），按主题名映射整套配色：
  - `huixin`（纸墨）：底 `#F4EEE2`、描边 `#D9D2C4`、字 `#1C2430`、按钮 hover `rgba(28,36,48,.10)`、强调 `#C9492F`；logo 用深色的 `huixin-16/24.png`（若存在 `huixin-mono-24.png` 用它）
  - `huixin-ink`：底 `#1C2027`、字 `#E8E3D9`、强调 `#C9492F`
  - `huixin-ivory`：底 `#FAF7F0`、字 `#2B3442`、强调 `#C9492F`
  - `huixin-contrast`：底/字按该主题 theme.conf 的 `[InputPanel]` 里的 `NormalColor`/背景 `Color` 读出来直接用（解析 `theme.conf` 里这两行，别硬编码）
  - 其它/读不到 → 沿用现在的深色样式（兜底）
- 切换主题后（面板的「皮肤」菜单里点了、或外部 `huixin-theme on` 改了）→ 面板要**重绘**：菜单选择走面板自身路径时直接重设样式；外部改的用 `QFileSystemWatcher` 盯 `classicui.conf` 或定时 1s 检查，变了就换肤
- **logo 放大**：`logo_` 图标 18×18 → **24×24**，按钮 22×30 → **28×30**；tooltip / 点击开 GitHub / 不抢焦点 / 防隐藏都不变；面板总宽随之 +6px
- `--selftest` 新增 `skin_follow=ok`、`logo_px=24`（原字段不变），并断言四套主题名都能映射到一份配色（读不到主题名时不崩）

## 要做的

1. **安装即默认启用「纸墨朱印」**
   - 装包后（postinst 或首次加载时）把 `~/.config/fcitx5/conf/classicui.conf` 写成 `Theme=huixin` 并设 `Font=Sans Bold 10`（我们刚在真机上验证过的组合；`AccentColorField` 已在主题里去掉，不需要动用户配置）
   - **只在用户没显式设过主题时设**：若文件里已经有 `Theme=` 且不是 `huixin`，不要覆盖
   - **保存原值以便还原**：把原来的 `Theme=` 与 `Font=` 记录到 `~/.local/share/huixin/theme.prev`（现已存原主题名，扩展成存 `Theme=` 与 `Font=` 两个键）
2. **`huixin-theme` 扩展**
   - `huixin-theme on [名字]`：写 `Theme=` 并同时写 `Font=Sans Bold 10`（写入前备份原值）；`off` 把 `Theme=` 与 `Font=` 都还原回备份值
   - `huixin-theme list`：列出 `huixin / huixin-ink / huixin-ivory / huixin-contrast` 并标出当前
   - `--json` 各入口保持单行 JSON 输出（已有约定）
   - `--selftest` 增加断言：on 写 Theme+Font；off 恢复两者；已有不同 Theme 时不覆盖；备份文件内容正确
3. **悬浮条里切换皮肤**（`huixin-panel`）
   - `buttonSpecs()` 增加一个「皮肤」按钮（不带文字图标时用「肤」或调色盘符号，≥24px 高）；先看 `buttonSpecs` 结构与 `onButtonClicked` 动作分发
   - 点击后弹一个 Qt 菜单（`QMenu`）列出四个主题：当前主题打勾、点另一个 → 调 `huixin-theme on <名>`（`QProcess`，不要自己写 conf）→ toast 显示「已切换：会心·墨」；菜单里再有一项「还原原主题」→ `huixin-theme off`
   - 切换后提示用户需要 `fcitx5 -r -d`（或面板里直接提供「重启输入法」项，用 `QProcess::startDetached("fcitx5", {"-r","-d"})`，但必须在用户点击后才执行，不得自动重启）
   - 菜单不能抢焦点导致面板消失（沿用 lastClickMs_ 防隐藏）
4. **`check-deb.sh` / `check-cli-selftest.sh`**：覆盖 `huixin-theme` 新断言；面板 `--selftest` 新字段（例如 `theme_menu=ok`）且原有 `config/lock/dbus/map/click_hides/no_accept_focus/logo` 不变
5. **文档**：`docs/THEME.md` 补一节「默认皮肤与还原」「悬浮条切换」，写明 `theme.prev` 的格式与还原步骤

## 验收（硬指标，贴原始输出）

- `huixin-theme --selftest` 新增断言全过（贴 total/pass）
- 面板 `--selftest` 输出含 `theme_menu=ok`，原七字段不变
- 手工场景（探针模拟，不碰真桌面）：
  - 干净配置 → `install`/首次加载后 `classicui.conf` 为 `Theme=huixin` + `Font=Sans Bold 10`，且 `theme.prev` 记录旧值
  - 配置里已有 `Theme=default` → 不被覆盖，仍可 `on` 后 `off` 还原
  - `on huixin-ink` → `Theme=huixin-ink` 且 `Font` 保留；`off` → 两键都还原
- `./scripts/build.sh` 通过、`check-deb` 全过、`check-cli-selftest` 全过
- `docs/verification/b292.md` 贴全部原始输出与一句「真机点击菜单需人手确认」

## 硬规则

- 不许碰用户桌面/不许脚本里自动重启 fcitx5；不许 git commit / push / 开 PR / 合 PR
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
