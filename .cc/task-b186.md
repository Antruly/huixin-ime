你在仓库 ~/dev/huixin-ime 里工作。先读 b171 引入的 `huixin-settings phrase --path`、`src/core/phrase_table.{h,cpp}`、`tools/panel/` 的 Qt5 用法、`CMakeLists.txt` 里 Qt5 的链接方式。

# 任务：B186 短语编辑器 GUI（M13 收尾）

## 背景

短语现在只能靠 CLI（`huixin-settings phrase add/del/list/export/import`）或手改文本。用户要一个图形界面来增删改查。

## 要做的

1. 新程序 `tools/phrases_gui/main.cpp` → 安装为 **`/usr/bin/huixin-phrases-gui`**
   - Qt5 Widgets（系统已有，不引入新依赖）
   - 单窗口：列表（短语 → 编码）+ 顶部输入框（短语/编码/权重）+ 按钮（添加、删除、保存、导入、导出）
   - 读写路径默认 `~/.config/huixin/phrases.txt`，可用 `--path <文件>` 覆盖
2. **不碰输入法进程**：只读写短语文件，不调用 fcitx5、不发 D-Bus
3. **保存前校验**：空短语/空编码/重复编码给出提示行，不写坏文件；写入用「临时文件 + rename」原子替换，保留一代 `.bak`
4. `--selftest`（不开窗）：验证 ① 读写往返字节一致 ② 坏行被拒绝并保留原文件 ③ `--path` 生效；输出 `total=<n> pass=<n> fail=<n>`
5. 安装：`data/huixin-phrases-gui.desktop` 进 `/usr/share/applications/`

## 验收（硬指标，逐行贴原始输出）

- `huixin-phrases-gui --selftest` → `total=3 pass=3 fail=0`
- `dpkg-deb -c` 含 `/usr/bin/huixin-phrases-gui` 与桌面文件
- `huixin-settings phrase list --path <临时文件>` 与 GUI 写入内容一致（逐行 `diff` 空）
- 既有探针全不回归；`check-deb` 全过
- `docs/verification/b186.md` 含五节与原始输出；docs 里不许出现家目录绝对路径与工具名

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- 不许在 `keyEvent` 路径加东西（本单纯工具）
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
