你在仓库 ~/dev/huixin-ime 里工作。相关：`tools/panel/panel.cpp`（`openPhrases()` 现在用 `QDesktopServices::openUrl` 打开 `~/.config/huixin/phrases.txt` 文本文件）、`tools/phrases_gui/main.cpp`（已有的 Qt5 表单窗口：表格 + `QLineEdit` 词条/编码/权重 + 添加按钮，`huixin-phrases-gui --help/--selftest`，950 行）、`src/core/phrase_table.*` 与 `src/fcitx5/huixin.cpp` 里短语表加载（`phrases_.enabled()` / `setPhrases`）。

# 任务：B295 悬浮条「短语」按钮打开表单窗口（huixin-phrases-gui），保存后输入法即时生效

## 用户原话

> 「短语，应该点击弹出一个ui窗口设置，而不是文本，支持表单类似输入保存」

## 现状（已核实）

- 仓库里**已经有** Qt5 短语编辑器 `huixin-phrases-gui`（表格、表单输入、添加/删除、保存到 `phrases.txt`），但悬浮条的「短语」按钮没调它，而是 `openPhrases()` → `openUrl(phrases.txt)` 把文本文件甩给默认编辑器
- 另一个缺口：在 GUI 里改完保存后，输入法侧短语表何时重新读盘（`phraseGeneration` 变化才刷新）——需要确认/补上

## 要做的

1. `panel.cpp` 的 `huixin-phrases` 分支改成：`switchToHuixin()` 后 `QProcess::startDetached("huixin-phrases-gui")`；若可执行文件不存在（返回 false），回退到现在的 `openUrl(phrases.txt)` 行为，toast 里说明
2. **保存即生效**：`phrase_table` 增加「按 mtime/size 变化自动重载」或在 GUI 保存后通过面板 socket 给插件发一条 `reload_phrases` 消息，插件收到后 `phrases_.reload()` + `updateUI`。二选一（推荐 mtime 自动重载，不依赖面板在跑），并说明取舍写进验证文档
3. `huixin-phrases-gui` 复核：**输入框 + 保存按钮**能真正写入 `phrases.txt`（`编码<TAB>文本` 或现有格式），并且保存按钮在改动后才可点；如已有就不动它，缺的补上
4. `huixin-panel --selftest` 新增字段 `phrases_gui=ok`（探测到 `huixin-phrases-gui` 存在 → ok），原七字段不变；`check-deb.sh` 里确保 `/usr/bin/huixin-phrases-gui` 被检查
5. 文档 `docs/verification/b295.md`：说明「点短语 → 弹表单窗口」、保存如何生效（mtime 重载 or reload 消息）、真机确认项

## 验收（硬指标，贴原始输出）

- 面板 `--selftest` 输出含 `phrases_gui=ok`（原字段不变）
- 探针：给 phrases.txt 写入一条新短语 → 表情探针/短语探针查候选命中该短语（贴 `total=… pass=…` 与一条命中输出）；若走 mtime 路线要贴「改文件后无需重启即命中」
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过；`huixin-phrases-gui --selftest` 仍过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
