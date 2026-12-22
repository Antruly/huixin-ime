# 任务：B335 面板选择器右键新增自定义表情/符号/颜文字条目（Closes #1387）

## 背景

b332 让三张用户表（`emoji-user.tsv` / `symbols-user.tsv` / `kaomoji-user.tsv`）合并进面板选择器与 `v/` 菜单，b333 让设置中心能表格化编辑它们，b334 给选择器右键加了「删除自定义条目」与「在设置中心管理…」。现在选择器里能删不能加：用户看到一个想补的常用表情只能开设置中心或手改文本文件。本单给选择器补右键新增：右键空白格 →「添加自定义条目…」→ 按当前上下文填必需列 → 追加写进对应用户表并立即刷新列表。

## 已核实事实

- 当前 `origin/main` = `652c6d4`，`VERSION` = 0.4.64（开工 `cat VERSION` 现读，第三位 +1）。
- `tools/panel/panel.cpp` 的选择器与用户表工具：
  - `readTsvLines` `:185`（跳过空行与 `#` 注释）；`loadEmojiItems` `:205` 取 `fields[1]` 且要求 3 列（`fields.size() >= 3`）；`loadSymbolItems` `:221` 取 `fields[1]` 按空格拆成单个符号、要求 `fields.size() >= 2`；`loadKaomojiItems` `:241` 取 `fields[1]`、要求 `fields.size() >= 2`；`userConfigFile(name)` `:257` = `configBaseDir() + "/huixin/" + name`；`mergeUniqueItems` `:263` 用户在前、同文本去重保首条。
  - `enum class UserTableKind { Emoji, Symbols, Kaomoji }` 在 `:283`；`userTableLineMatches` `:288` 与 `removeUserTableItem` `:317` 是 b334 的删除口径（按显示文本匹配整行删除，其余字节原样写回）。
  - `PickerOverlay` 类在 `:1294`；`itemFromUser` `:1305`；`removeUserItem` `:1320`（按 `kind_`/`currentTab_` 选 `symbols-user.tsv` / `kaomoji-user.tsv` / `emoji-user.tsv`）；`openSettingsCustomPage` `:1346`；`buildItemMenu` `:1356`（右键菜单，样式 `contextMenuStyle(skin_)`，动作「删除自定义条目」「在设置中心管理…」）；`mousePressEvent` `:1536`（`Qt::RightButton` 命中单元格走 `buildItemMenu`，未命中落到 `QWidget::mousePressEvent`，目前空白格右键没有菜单）；`reloadUserItems` `:1622-1655` 重读三张用户表、维护 `emojiUserSet_`/`kaomojiUserSet_`/`symbolUserSet_` 并合并系统表；成员 `emojiItems_`/`kaomojiItems_`/`symbolItems_`/`*UserSet_` 在 `:1689-1695`；`currentItems()` `:1615` 按 `kind_`/`currentTab_` 选列表；`slot()` `:1608`；`pageCount`/`pageItemCount`/`setPage` 在 `:1403-1418`；`reloadUserItems` 后 `removeUserItem` 把页夹回 `[0, pageCount()-1]` 并重置 `hoverIndex_`、`update()`。
  - `toolExecutable` `:809`、`contextMenuStyle` `:818`。
  - 面板自检：`selftestOverlays` `:5699`，`userEmojiChecks` `:4807`、`writeFileBytes` `:4856`、`findItemOnPage` `:4872`、`readFileBytes`（b334 同段已有）、`findNonUserOnAnyPage` `:4902`、`findMenuAction` `:4920`、`customRemoveChecks` `:4929`、`customMenuChecks` `:5203`；汇总行 `:5877-5879` 当前末字段是 `custom_menu=`，下一行 `"\n"`；`passCount` 累加在 `:5897` 起。**新字段追加在 `custom_menu=` 之后**，旧字段名/顺序一条不改。
  - 两条正则同步点：`scripts/check-cli-selftest.sh:171` 与 `scripts/check-deb.sh:158`，当前都以 `user_emoji=ok custom_remove=ok custom_menu=ok$` 结尾；新增字段必须追加进这两条正则，否则门禁红。
- 三张用户表格式（与核心一致，见 `docs/verification/b332.md`、`b333.md`）：
  - 表情 `emoji-user.tsv`：`别名[,别名…]<TAB>表情<TAB>说明`，**3 列全必填**（`loadEmojiItems` 只认 `size >= 3`）。
  - 符号 `symbols-user.tsv`：`别名<TAB>空格分隔符号<TAB>说明`，3 列全必填；每个符号是第 2 列按空格拆出的 token。
  - 颜文字 `kaomoji-user.tsv`：`分类<TAB>文本`，2 列必填。
- 面板 `--selftest` 在 `QT_QPA_PLATFORM=offscreen` 跑，不弹真窗口；b334 的 `customRemoveChecks`/`customMenuChecks` 用 `QTemporaryDir` + `qputenv("XDG_CONFIG_HOME", ...)` 夹具并带 `ConfigRestore` 结构恢复环境变量，照它写新断言。
- 当前 `scripts/check-deb.sh` 的期望总数是 `total=63 pass=63 fail=0`（`check-deb.sh` 把整行面板自检当一个检查项，不随面板 selftest 字段数变化）。

## 要做

1. **新增用户表写入函数（`tools/panel/panel.cpp`，与 `removeUserTableItem` 同区）**
   - `bool appendUserTableItem(const QString &path, UserTableKind kind, const QString &col1, const QString &col2, const QString &col3)`（名字可自定，语义固定）：
     - 先按 `kind` 校验并拼行：`Emoji` → `col1.trimmed() + "\t" + col2.trimmed() + "\t" + col3.trimmed()`（三列非空）；`Symbols` → 三列非空、第 2 列按空格拆后至少一个非空 token；`Kaomoji` → 前两列非空（忽略 col3）。任一必填列为空返回 false 不写盘。
     - 任一列含 `\t`、`\n`、`\r` → false 不写盘。
     - 文件已存在且已有行会产生同一显示文本（表情/颜文字比第 2 列，符号比第 2 列空格拆分后的 token，按 `userTableLineMatches` 同一口径）→ false 不写盘（不替换、不重复追加）。
     - 追加语义：文件存在时原有字节（含注释、空行、坏行、末尾有没有 `\n` 都算）**原样保留**；若原文件非空且末尾不是 `\n` 先补一个 `\n`，再写新行 + `\n`。文件不存在时自动建父目录再建文件。UTF-8。写用 `QSaveFile`，打开/写入/commit 失败返回 false 且不动原文件。
   - 可另加一个返回拼好行的 helper 供自检复用（可选）。
2. **`PickerOverlay` 新增接口（`:1294` 起）**
   - `bool addUserItem(const QString &col1, const QString &col2, const QString &col3)`：
     - 按当前 `kind_`/`currentTab_` 选目标文件（与 `removeUserItem` 同一套：Symbols→`symbols-user.tsv`，Emoji+tab1→`kaomoji-user.tsv`，否则 `emoji-user.tsv`）与 `UserTableKind`。
     - 调写入函数；失败直接 false，内存列表不变。
     - 成功后 `reloadUserItems()`、把当前页设到新条目所在页（按新条目的显示文本在 `currentItems()` 里的下标 / `pageSize()`，夹回合法范围）、`hoverIndex_ = -1`、`update()`，返回 true。
     - 新增条目的显示文本：Emoji 取 `col2`、Symbols 取 `col2` 的第一个 token、Kaomoji 取 `col2`；允许连续添加。
   - `QMenu *buildEmptyCellMenu(QWidget *parent = nullptr)`：右键空白格用的菜单，沿用 `contextMenuStyle(skin_)` 与 `WA_ShowWithoutActivating`/`WA_X11DoNotAcceptFocus`，至少含动作「添加自定义条目…」（始终 enabled）与「在设置中心管理…」。
   - `QDialog *buildAddDialog(QWidget *parent = nullptr)`：按当前上下文构造小表单（不用 `exec()`；用 `QLineEdit` 输入各列，标签：Emoji「别名」「表情」「说明」三个，Kaomoji「分类」「文本」两个，Symbols「别名」「符号」「说明」三个；带「保存」「取消」两个按钮）。点保存调 `addUserItem`，成功才关闭/accept；失败不关闭（或弹提示，别静默）。`cancel` 关闭。表单接受键盘焦点（要能打字），关闭时 `WA_DeleteOnClose`。
   - `mousePressEvent`（`:1536`）：`Qt::RightButton` 命中单元格仍走 `buildItemMenu`；**未命中单元格时**弹 `buildEmptyCellMenu(this)` 并 `accept()`（不要落到 `QWidget::mousePressEvent`）；左键行为不变。
3. **`--selftest` 新断言（都要真跑）**
   - 保留全部旧字段与顺序；在 `custom_menu=` 后追加 `custom_add=` 与 `custom_add_menu=`，计入 `passCount` 与 `selftestOverlays` 的返回值/输出。
   - `custom_add=ok`（临时 `XDG_CONFIG_HOME`）：
     - 预置 `emoji-user.tsv`（含注释行、空行、一条坏行「只有两列」、一条有效行，末尾**不带**换行），构造 `PickerOverlay` 调 `addUserItem("新别名","🦊","新说明")` → true；文件逐字节等于「原字节 + `\n` + `新别名\t🦊\t新说明\n`」；`emojiCount()` +1；`itemFromUser(找到 🦊 的下标)` 为真；`currentPage()` 就是 🦊 所在页（多于一页的夹具里验证翻页）。
     - 颜文字：`setCurrentTab(1)` 加 `("测试","(๑•̀ㅂ•́)و✧","")` → true，文件是 2 列行，`kaomojiCount()` +1。
     - 符号：`setKind(Symbols)` 加 `("新符号","★ ☆","说明")` → true，`symbolCount()` +2（两个 token 各一条）。
     - 必填列为空（三列任一空串/纯空白）→ false，文件逐字节不变；字段含制表符或 `\n` → false；同表已有同文本（表情加已存在的 🦊、符号加已存在的 ★）→ false 不追加。
     - 文件不存在：删掉用户文件后再加一条 → true 且自动建出目录与文件（内容为新行 + `\n`）。
     - 只读目录（测试内 `chmod 0500` 后加一条新的 → false，内存计数不变，测完恢复权限再清理）。
   - `custom_add_menu=ok`：空白格菜单 `buildEmptyCellMenu(nullptr)` 样式等于 `contextMenuStyle(picker.skin())`，含「添加自定义条目…」enabled 与「在设置中心管理…」enabled；三种上下文（表情 / 颜文字 / 符号）各构造一次 `buildAddDialog(nullptr)`，断言 `findChildren<QLineEdit*>().size()` 分别是 3 / 2 / 3、按钮「保存」「取消」存在（不 `exec()`、不阻塞）。
   - `scripts/check-cli-selftest.sh:171` 与 `scripts/check-deb.sh:158` 两条正则同步追加 `custom_add=ok custom_add_menu=ok`。
4. **验收文档 `docs/verification/b335.md`**
   - `## 3. 原始输出` 贴：`./scripts/build.sh` 末尾、`QT_QPA_PLATFORM=offscreen ./build/huixin-panel --selftest` 完整输出（含两个新字段与 `total=` 行）、`./scripts/check-cli-selftest.sh` 汇总行、`./scripts/build.sh --deb` 出包行与 `./scripts/check-deb.sh <deb>` 末尾（须 `total=63 pass=63 fail=0`）。§4 逐条对 #1387，真机右键弹表单与输入保存列「未验证（留给人）」。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`、`git merge`。
- 不改 `src/`、`tools/settings_ui/`、`data/`、`scripts/check-delivery.sh` 等其它门禁；不改面板其它交互（左键选词、翻页、页签、删除逻辑）；不改旧断言。`scripts/check-cli-selftest.sh:171`、`scripts/check-deb.sh:158` 两条面板自检字段正则不在此限，必须同步。
- 不跑 `fcitx5`/`dpkg`/`apt`/`systemctl`；不写用户正在用的 `~/.config/`（自检只用临时目录）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（写 `~`）。

## 交付物

- `tools/panel/panel.cpp`
- `scripts/check-cli-selftest.sh`
- `scripts/check-deb.sh`（第 158 行面板自检字段正则）
- `VERSION`（开工 `cat VERSION` 现读、第三位 +1）
- `docs/verification/b335.md`

## 预算

最多 200 轮，构建最多 8 次。第 3 次 Bash 之前先建 `docs/verification/b335.md` 骨架（节标题 + 口径写满），第 8 轮前改过 `tools/panel/panel.cpp`，第 20 轮前让 `huixin-panel --selftest` 出 `custom_add=ok custom_add_menu=ok` 并通过。先读再增量改，别重写整文件。
