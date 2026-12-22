# 任务：B334 面板选择器右键管理自定义条目：删除用户表情/符号/颜文字 + 跳设置中心自定义页（Closes #1382）

## 背景

b332 让三张用户表（`emoji-user.tsv` / `symbols-user.tsv` / `kaomoji-user.tsv`）合并进选择器与 `v/` 菜单，b333 让设置中心有了「自定义」表格编辑页。现在用户在面板选择器里看到一条不想要的用户条目，只能开设置中心翻表删；面板选择器本身没有管理入口。本单给选择器补右键管理：删掉用户条目（只改用户表）+ 一键跳到设置中心「自定义」页。

## 已核实事实

- 当前 `origin/main` = `3cc6cb4`，`VERSION` = 0.4.63（开工 `cat VERSION` 现读，第三位 +1）。
- `tools/panel/panel.cpp` 的选择器：
  - `PickerOverlay` 类在 `:1214`，`Kind { Emoji, Symbols }`，构造 `:1218-1230` 里用 `mergeUniqueItems(load*(userConfigFile(...)), load*(findDataFile(...)))` 装出 `emojiItems_` / `kaomojiItems_` / `symbolItems_`（成员在 `:1506-1508`）。
  - `userConfigFile(name)` 在 `:257`：`configBaseDir() + "/huixin/" + name`；`configBaseDir()` 在 `:145` 读 `XDG_CONFIG_HOME`。
  - 加载口径：`loadEmojiItems` `:205` 取 3 列里的 `fields[1]`（表情）；`loadSymbolItems` `:221` 取 `fields[1]` 按空格展开成单个符号（**只要求 `fields.size() >= 2`**）；`loadKaomojiItems` `:241` 取 `fields[1]`（文本）；`readTsvLines` 跳过空行与 `#` 注释。
  - `mergeUniqueItems` `:263`：用户在前、系统在后，同文本去重保首条；用户文件缺失/无有效条目时返回系统列表原样。
  - 交互：`mousePressEvent` `:1395` 只处理 `Qt::LeftButton`（其它键直接交给 QWidget，目前没有右键菜单）；`itemAt(pos)` `:1492`；`cellRect` `:1296`；`currentItems()` `:1462` 按 `kind_` / `currentTab_` 选列表；分页状态 `pages_[3]`，`currentPage()/pageCount()/pageItemCount()` `:1261-1272`。
  - `OverlayWindow` 为无边框 `Tool` + `WindowDoesNotAcceptFocus` 弹窗；面板已有 `QMenu` 样式模板（`contextMenuStyle` `:738`，`QMenu { ... }` 样式串 `:741`；`buildPanelContextMenu` `:759`）可照抄配色。
- 设置中心已支持直达自定义页：`tools/settings_ui/main.cpp:7281`（`--page custom` / `自定义` / `6` → 第 6 页）；本单不改设置中心。
- 三种用户表格式（与核心一致，见 `docs/verification/b332.md`、`b333.md`）：表情 `别名[,别名…]<TAB>表情<TAB>说明`（3 列全必填）；符号 `别名<TAB>空格分隔符号<TAB>说明`（3 列全必填）；颜文字 `分类<TAB>文本`（2 列必填）。空行与 `#` 注释跳过。
- 面板自检：
  - 入口 `selftestOverlays(...)` 定义在 `:5077`、`:5212` 调用；`userEmojiOk` 走 `userEmojiChecks()`（`QTemporaryDir` + `qputenv("XDG_CONFIG_HOME", ...)` 夹具，`:4621`）——照它写新断言，测完恢复原 `XDG_CONFIG_HOME`。
  - 汇总输出行 `:5214-5248`，当前末字段 `user_emoji=` 在 `:5247`，下一行 `"\n"` 在 `:5248`；`passCount` 在其后（`:5250` 起）累加。**新字段追加在 `user_emoji=` 之后**，旧字段名/顺序一条不改。
  - `scripts/check-cli-selftest.sh:171` 的正则以 `user_emoji=ok$` 结尾，新增字段必须同步进这条正则，否则门禁红。
  - `scripts/check-deb.sh:158` 的面板自检字段正则同样以 `user_emoji=ok$` 结尾；CI `build (ubuntu-*)` 的 deb 校验会跑它，新增字段必须同步进这条正则，否则 CI 红（`total=63 pass=62 fail=1`，`FAIL huixin-panel --selftest（…）: 输出字段不符`）。
  - 面板 `--selftest` 在 `QT_QPA_PLATFORM=offscreen` 跑，不弹真窗口。

## 要做

1. **选择器记录来源 + 刷新（`tools/panel/panel.cpp`）**
   - 给 `PickerOverlay` 增加来源判断：`bool itemFromUser(int indexOnPage) const`（按当前 kind/tab 看该显示文本是否来自用户表；同文本用户表与系统表都有时，去重后归用户条目）。
   - 增加删除接口：`bool removeUserItem(int indexOnPage)`（名字可自定，语义固定）：
     - 条目不是用户条目 → 返回 false，不写盘、不改内存。
     - 用户条目 → 只改对应**用户表文件**：删掉「会产生该显示文本」的行（表情/颜文字按第 2 列等于该文本；符号按第 2 列空格拆分后含该符号 → 整行删）。文件里其余行（含空行、`#` 注释、坏行）原样保留，只去掉目标行，UTF-8、行尾 `\n`。用户文件不存在或无匹配行 → false 不写。
     - 写失败（如目录只读）→ false，文件与内存列表都不变。
     - 成功后重读三张用户表并重新合并去重（被删文本若系统表也有，系统条目要重新出现），当前页夹到 `[0, pageCount()-1]`，`hoverIndex_` 重置，`update()`。
     - 允许连续删除。
   - 增加打开设置中心的方法（`bool openSettingsCustomPage()` 或等价）：用 `QProcess::startDetached` 启动 `huixin-settings-ui --page custom`；定位顺序：`QCoreApplication::applicationDirPath()` 同目录 → `QStandardPaths::findExecutable("huixin-settings-ui")`；找不到返回 false。不要阻塞等待。
2. **右键菜单**
   - `mousePressEvent` 里 `Qt::RightButton` 命中单元格（`itemAt` ≥ 0）时弹 `QMenu`，不提交候选、不翻页、不改页签：
     - 「删除自定义条目」：仅当 `itemFromUser(index)` 为真时可用，否则 `setEnabled(false)`（或隐藏）。
     - 「在设置中心管理…」：始终可用，触发 `openSettingsCustomPage()`。
   - 菜单样式沿用面板现有皮肤 `QMenu` 样式（不引入新主题色）。
   - 提供可测入口（例如 `QMenu *buildItemMenu(int indexOnPage, QWidget *parent = nullptr)` 或等价），让自检能检查动作文案与 enabled 状态而不进入阻塞事件循环；右键路径与自检走同一套构造逻辑。
3. **`--selftest` 新断言（都要真跑）**
   - 保留全部旧字段与顺序；在 `user_emoji=` 后追加 `custom_remove=` 与 `custom_menu=`，计入 `passCount`。
   - `custom_remove=ok`（临时 `XDG_CONFIG_HOME`，三张用户表含注释行、空行、坏行、一条与系统表同文本的条目）：
     - 预置后构造 `PickerOverlay`，删表情用户条 → 列表计数与预期一致；重读文件逐字节核对：注释、空行、坏行与其它有效行原样，只有目标行消失；
     - 系统同文本覆盖用例：删掉用户同名条后，系统同名条目仍在列表里；
     - 符号（命中含该符号的用户行整行删）与颜文字各删一条并核对文件；
     - 对系统条目调删除 → false 且用户文件逐字节不变；用户文件缺失时 → false；
     - 只读目录（测试内临时 `chmod 0500`，测完恢复权限再清理）删除 → false 且内存列表不变；
     - 删到最后一页最后一条后 `currentPage()` 仍在合法范围、`pageCount() >= 1`。
   - `custom_menu=ok`：用户条目上构造菜单，含「删除自定义条目」（enabled）与「在设置中心管理…」；系统条目上「删除自定义条目」disabled；触发菜单删除动作后结果与 `removeUserItem` 一致（不实际启动 GUI 进程）。
   - `scripts/check-cli-selftest.sh:171` 与 `scripts/check-deb.sh:158` 两条正则同步追加 `custom_remove=ok custom_menu=ok`。
4. **验收文档 `docs/verification/b334.md`**
   - `## 3. 原始输出` 贴：`./scripts/build.sh` 末尾、`QT_QPA_PLATFORM=offscreen ./build/huixin-panel --selftest` 完整输出（含新字段与 `total=` 行）、`./scripts/check-cli-selftest.sh` 相关行、`./scripts/build.sh --deb` 出包行与 `./scripts/check-deb.sh <deb>` 末尾（须 `total=63 pass=63 fail=0`）。§4 逐条对 #1382，真机右键与启动设置中心列「未验证（留给人）」。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`、`git merge`。
- 不改 `src/`、`tools/settings_ui/`、`data/`、`scripts/check-delivery.sh` 等其它门禁；不改面板其它交互；不改旧断言。`scripts/check-deb.sh:158` 那条面板自检字段正则不在此限，必须同步。
- 不跑 `fcitx5`/`dpkg`/`apt`/`systemctl`；不写用户正在用的 `~/.config/`（自检只用临时目录）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（写 `~`）。

## 交付物

- `tools/panel/panel.cpp`
- `scripts/check-cli-selftest.sh`
- `scripts/check-deb.sh`（第 158 行面板自检字段正则）
- `VERSION`（第三位 +1：0.4.63 → 0.4.64）
- `docs/verification/b334.md`

## 预算

最多 200 轮，构建最多 8 次。第 3 次 Bash 之前先建 `docs/verification/b334.md` 骨架（节标题 + 口径写满），第 8 轮前改过 `tools/panel/panel.cpp`，第 20 轮前让 `huixin-panel --selftest` 出 `custom_remove=ok custom_menu=ok` 并通过。先读再增量改，别重写整文件。
