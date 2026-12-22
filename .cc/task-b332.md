# 任务：B332 用户自定义表情/符号/颜文字（用户表合并进 v/ 菜单与选择器，Closes #1374）

## 背景

表情、符号、颜文字现在只从安装目录的 `data/emoji.tsv` / `data/symbols.tsv` / `data/kaomoji.tsv` 读，用户想加几条自己的常用内容只能改系统文件，升级即丢。用户要求能在 `~/.config/huixin/` 下放自己的表，选择器与 `v/` 菜单里立刻能看到，且排在最前。

## 已核实事实

- 当前 `origin/main` = `17bda0f`，`VERSION` = 0.4.60（开工时 `cat VERSION` 现读，第三位 +1）。
- 表加载入口：`src/core/emoji_table.cpp:118` / `:120` 的 `defaultEmojiPath()` / `defaultSymbolsPath()` 只走 `findDataFile()`（安装目录 → 开发树 → 源码树）；`EmojiTable::load`（`:122`）按文件名含 `symbols` 决定符号表，`loadContent`（`:145` 起）对两种表都要求 **3 列**：表情 `别名[,别名…]<TAB>表情<TAB>说明`（如 `data/emoji.tsv` 的 `weixiao,xiao\t😊\t微笑`）、符号 `别名<TAB>空格分隔的符号列表<TAB>说明`（如 `data/symbols.tsv` 的 `vbd\t， 。 ？ …\t中文标点`）；列数不对或必填列为空计入 `badLines_`，空行与 `#` 注释跳过不计坏行。
- 引擎加载点：`src/core/pinyin_core.cpp:1500-1501` 两次 `emoji_.load(...)`，`:1507` `kaomoji_.load(defaultKaomojiPath())`；`defaultKaomojiPath()` 在 `src/core/vmenu.cpp:80`，`KaomojiTable::load` 在 `:82`，格式 2 列 `分类<TAB>文本`（`data/kaomoji.tsv` 首行 `开心\t(*^▽^*)`）。
- 核心取配置目录只许用 `src/core/platform.h` 的 `configDir()`（`$XDG_CONFIG_HOME/huixin`，与 `panelConfigPath()` 同口径），不许在 core 里 `getenv("HOME")`。
- 面板：`tools/panel/panel.cpp:962-969` `PickerOverlay` 构造里用 `findDataFile("emoji.tsv"/"kaomoji.tsv"/"symbols.tsv")` 再交给 `loadEmojiItems` / `loadKaomojiItems` / `loadSymbolItems`（定义在 `:201` / `:237` / `:217`）；`:1261-1262`（`VirtualKeyboardOverlay`）另有一次 `loadSymbolItems`。`configBaseDir()` 在 `:141`。
- 探针：`tools/emoji_probe.cpp:76-77` 直接 `table.load(defaultEmojiPath())` 与 `table.load(defaultSymbolsPath())`；`tools/key_probe.cpp:405-406` 建 `KaomojiTable` 测 `v/` 菜单。
- `scripts/check-cli-selftest.sh` 第 171 行的 `huixin-panel --selftest` 正则逐项列字段（含 `emoji_grid=ok`、`kaomoji=ok`），新加字段必须同步进这条正则，否则 `check-cli-selftest.sh` 直接红。
- 按键路径不许读盘：`EmojiTable` / `KaomojiTable` 只在启动读一次，按键只查内存；B330 在飞会改 `tools/panel/panel.cpp`，本单开工时先 `git status -sb` 确认主工作区已回到 main 再动手。

## 要做

1. **用户表路径与合并（核心）**
   - 用户文件：`<configDir()>/emoji-user.tsv`、`<configDir()>/symbols-user.tsv`、`<configDir()>/kaomoji-user.tsv`，格式与对应系统表完全一致：表情 3 列 `别名[,别名…]<TAB>表情<TAB>说明`、符号 3 列 `别名<TAB>空格分隔的符号列表<TAB>说明`、颜文字 2 列 `分类<TAB>文本`。
   - `EmojiTable` 新增 `loadUser(const std::string &path)`（或等价接口，文件名含 `symbols` 走符号表）：用户条目**排在系统条目之前**，同文本去重（保留先出现的那条），坏行（列数不对/必填列为空）计入 `badLines` 且不影响其余行，空行与 `#` 注释跳过不计坏行；文件不存在返回 false 且表内容与现状逐条相同。
   - `KaomojiTable` 同样支持用户表（`分类<TAB>文本`），用户文本排在 `texts()` 最前、去重。
   - `defaultEmojiPath()`/`defaultSymbolsPath()`/`defaultKaomojiPath()` 行为不变（仍是系统表路径）；用户路径另给函数（如 `userEmojiPath()` / `userSymbolsPath()` / `userKaomojiPath()`），由 `PinyinCore` 在现有加载处先调用户表加载、再调系统表加载，保证用户条目在前。不许把用户表读到按键路径上。
2. **面板选择器与 v/ 菜单**
   - `PickerOverlay`（`:962-969`，emoji / 符号 / 颜文字三页）与 `:1261-1262`（`VirtualKeyboardOverlay`）那处符号列表都先装用户文件条目再装系统条目，结果去重；用户文件缺失时列表与现状逐项相同。
   - `v/` 菜单「表情 / 特殊符号 / 颜文字」分类同样用户条目在前（`vmenu.cpp` 的条目层候选直接取表内容，确认不需要另改就可以只测不改）。
   - 别名输入 `v...` 命中用户条目（`EmojiTable::lookup` 查同一张表即可，补断言证明）。
3. **`--selftest` 断言（都要真跑）**
   - `huixin-emoji-probe --selftest`（旧断言保留）新增：用户表情排系统前、重复文本去重、用户符号进符号表、坏行计数 +1、用户文件缺失时输出与基线逐字节相同、`v` 别名命中用户条目。
   - `huixin-panel --selftest` 新增字段 `user_emoji=ok`（用临时 `XDG_CONFIG_HOME` 造 `huixin/emoji-user.tsv` 后构造选择器断言首条是用户条目；原字段一个不改），并把 `user_emoji=ok` 加进 `scripts/check-cli-selftest.sh` 第 171 行的正则。
   - 探针里涉及临时目录的路径只写 `$HOME` 或 `~` 形式，文档里不许出现家目录点目录绝对路径（CI lint 会查）。
4. **验收文档 `docs/verification/b332.md`**
   - `## 3. 原始输出` 贴：`./build/huixin-emoji-probe --selftest`（含 `total=… pass=…` 与新增断言行）、`./build/huixin-panel --selftest` 的 `total=… pass=…` 与 `user_emoji=ok` 行、`./scripts/build.sh` 末尾、`./scripts/build.sh --deb` + `./scripts/check-deb.sh`、`./scripts/check-cli-selftest.sh` 原始输出。
   - `## 4. 结论` 逐条对 issue #1374 的验收项。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`、`git merge`。
- 不改 `src/fcitx5/huixin.cpp` 的 keyEvent 逻辑、不改 `VERSION` 第二位；不提交 `.cc/` 运行态；不碰用户桌面、不跑 fcitx5/dpkg/apt/systemctl。
- 不改系统表 `data/emoji.tsv` / `symbols.tsv` / `kaomoji.tsv` 的内容。
- 代码、注释、文档、提交信息里不出现 AI/代理/IDE 工具名；文档里不写家目录点目录的绝对路径（写 `~`）。

## 交付物

- `src/core/emoji_table.h`、`src/core/emoji_table.cpp`、`src/core/vmenu.h`、`src/core/vmenu.cpp`、`src/core/pinyin_core.cpp`
- `tools/panel/panel.cpp`、`tools/emoji_probe.cpp`、`scripts/check-cli-selftest.sh`（正则一处）
- `VERSION`（第三位 +1）、`docs/verification/b332.md`

## 预算

最多 200 轮，构建最多 8 次。第 3 次 Bash 之前写出 `docs/verification/b332.md` 骨架（节标题 + 口径写满），第 8 轮前改过 `src/core/emoji_table.cpp`，第 20 轮前让两个 `--selftest` 出新断言。到预算没做完就停，把现状与缺项写进验收文档，别只写「自动项全过」。
