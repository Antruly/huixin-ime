# 任务：B333 设置中心新增「自定义」页：表格化管理表情/符号/颜文字用户表（Closes #1378）

## 背景

b332 已让核心与面板从 `<configDir()>/emoji-user.tsv`、`symbols-user.tsv`、`kaomoji-user.tsv` 合并用户条目，但用户只能手改文本文件，列数/必填列错误会被静默计入坏行。设置中心需要一页表格化管理这三张表。

## 已核实事实

- 当前 `origin/main` = `4eecedd`，`VERSION` = 0.4.62（开工 `cat VERSION` 现读，第三位 +1）。
- 三张用户表路径与格式（`src/core/emoji_table.h:88-92`、`src/core/vmenu.h:60-61`、`docs/verification/b332.md` §2.1）：
  - 目录：`$XDG_CONFIG_HOME/huixin/`（缺省 `~/.config/huixin/`）
  - `emoji-user.tsv`：`别名[,别名…]<TAB>表情<TAB>说明`（3 列，三列全必填：别名、表情或说明任一为空都计坏行）
  - `symbols-user.tsv`：`别名<TAB>空格分隔的符号列表<TAB>说明`（3 列，三列全必填：别名、符号列表或说明任一为空都计坏行）
  - `kaomoji-user.tsv`：`分类<TAB>文本`（2 列，两列必填）
  - 加载跳过空行与 `#` 注释；列数不对或任一列为空是坏行。实现核对：`src/core/emoji_table.cpp:190`（符号表要求 `fields[2]` 非空）、`:207`（别名空计坏行）、`:211-212`（表情表要求 `fields[1]`、`fields[2]` 均非空）；颜文字 `src/core/vmenu.cpp:119`。
  - 系统表 `data/emoji.tsv`（301 行）、`data/symbols.tsv`（4 行）逐行核过，无一行为空说明；所以说明列不是可选列。
- 设置中心在 `tools/settings_ui/main.cpp`（单文件，Qt5 Widgets，`huixin-settings-ui --selftest` 走 `QT_QPA_PLATFORM=offscreen`）：
  - `configBaseDir()` 在 `:143`，返回 `$XDG_CONFIG_HOME`（**不含** `huixin`）；`defaultPhrasesFile()` 在 `:296` 用 `configBaseDir() + "/huixin/phrases.txt"`，用户表目录照此拼 `configBaseDir() + "/huixin"`。
  - 页面结构在 `SettingsWindow`（`:6921`）：`WindowOptions`（`:6880` 起）带 `configPath/learningDir/phrasesPath/userDictPath/classicUiPath/startPage`；左侧 `QListWidget`（`:7005` 起）名字列表在 `:7008-7011` 共六项（常规/学习/短语/皮肤/词库导入/关于）；`QStackedWidget` 在 `:7017` 加六页（`:7027-7032`）；页面访问器在 `:6983-6988`。
  - `pageIndexForName()` 在 `:6891-6918`，把 `general/0`、`learn/1`、`phrase/2`、`skin/3`、`dict/4`、`about/5` 映射到行号；用法文字在 `usage()` `:118-124`（写着「六页」）。
  - 可抄的表格编辑页样板：`PhrasePage`（`:1975`）——`QTableWidget` + 新增/删除/保存按钮 + 路径标签 + 状态提示，读写用 `QFile`/`QTextStream` UTF-8。
  - 自检在 `:7100` 起：`pages` 断言在 `:7370` 写死 `window.pageCount() == 6 && window.tabs()->count() == 6` 并逐个取六个页面指针；末尾输出 `total=… pass=… fail=0`，`scripts/check-deb.sh:168-176` 与 `scripts/check-cli-selftest.sh:177-181` 只看汇总行与 `PASS\tpalette\t`，不逐项列字段。自检里已有临时 `XDG_CONFIG_HOME` 夹具写法（`:8035` 起）。
  - 面板侧在启动/构造选择器时读用户表（`tools/panel/panel.cpp:1221-1227`、`:1521`），本单不改面板，保存后下次打开选择器/重启面板生效即可。

## 要做

1. **新增 `CustomPage`（名字自定，放 `tools/settings_ui/main.cpp`）**
   - 构造入参为「用户表目录」（即 `configBaseDir() + "/huixin"`；`WindowOptions` 加 `userTableDir`，缺省按此拼，自检可注入临时目录）。
   - 顶部用 `QComboBox` 或 `QTabWidget` 切换三张表：表情 / 符号 / 颜文字；下方 `QTableWidget` 显示已有条目（表情、符号 3 列，颜文字 2 列），加「新增行」「删除选中」「保存」「刷新」按钮，底部显示当前文件完整路径与状态提示（照 `PhrasePage` 的样式与配色，不引入新主题色）。
   - 加载：读当前表的用户文件；跳过空行与 `#` 注释；把有效行填入表格。文件不存在显示空表。切换表时重新加载。
   - 保存：先校验——任一列为空（含说明列）或整行为空时拦住、状态栏报错并**不写文件**（文件字节保持不变）；通过后 `QDir().mkpath` 建目录，按上述列格式以 UTF-8、TAB 分隔写回对应文件（写 `别名\t表情\t说明` 等，三列都非空；颜文字两列都非空）。注释行与空行不写回。
   - 表格单元格可直接编辑；新增行默认空；删除选中行后未保存前不改文件。
2. **接入主窗口与 `--page`**
   - 左侧页签加第 7 项「自定义」（放在「关于」之前或之后均可，但 `pageIndexForName` 与 stack 索引必须一致）；`SettingsWindow` 加 `customPage()` 访问器；`usage()` 和 `--help` 改成七页并列出 `custom/自定义` 及对应数字。
   - `--page custom`、`--page 自定义` 能直达该页（按你选的插入位置给正确行号，别只加名字不改索引）。
3. **`--selftest` 断言（都要真跑）**
   - 把原有 `pages` 断言从 6 改成 7，并检查 `customPage()` 非空；其余旧断言一条不删。
   - 新增断言（用临时 `XDG_CONFIG_HOME` / 临时用户表目录，路径只输出 `~` 形式）：
     - 预置三张用户表（含注释行、空行、一条坏行），`CustomPage` 切换三张表读到的有效条数正确、坏行被跳过；
     - 新增一条 + 改一条 + 删一条后保存，重新读文件逐行核对（列数、TAB、内容）；
     - 任一列为空（含说明列为空）时保存被拦住，且文件内容与保存前逐字节相同；
     - 文件不存在（目录也不存在）时保存会自动建目录并写文件，重新加载能读回。
   - 末尾 `total=… pass=… fail=0`；不要改旧字段名/顺序。
4. **验收文档 `docs/verification/b333.md`**
   - `## 3. 原始输出` 贴：`./scripts/build.sh` 末尾、`QT_QPA_PLATFORM=offscreen ./build/huixin-settings-ui --selftest` 的完整输出（含新断言与 `total=` 行）、`./scripts/check-cli-selftest.sh` 相关行（可选但建议）。§4 逐条对 #1378。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`、`git merge`。
- 不改 `src/` 核心与 `tools/panel/`；不改 `data/`；不改用户正在用的 `~/.config/`（自检只在临时目录写）。
- 不跑 `fcitx5`/`dpkg`/`apt`/`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（写 `~`）。

## 交付物

- `tools/settings_ui/main.cpp`（新页面 + 页签/索引/帮助 + 自检）
- `VERSION`（第三位 +1，0.4.62 → 0.4.63）
- `docs/verification/b333.md`

## 预算

最多 200 轮，构建最多 8 次。第 3 次 Bash 之前写出 `docs/verification/b333.md` 骨架，第 8 轮前改过 `tools/settings_ui/main.cpp`，第 20 轮前让 `huixin-settings-ui --selftest` 出新断言并通过。
