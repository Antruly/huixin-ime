你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/panel/panel.cpp`（B292 起的「主题→配色」映射 + B303 的 logo 亮暗切换）、`assets/icons/`（`huixin.svg` 彩色、`huixin-mono.svg` 无色单色、`huixin-mono-small.svg`、`huixin-light.svg`、`huixin-bright.svg`、`huixin-seal.svg`、`assets/icons/png/huixin-mono-24.png` 等）、`tools/settings_ui/main.cpp` 的 QSS/配色、`tools/huixin-theme` 与主题目录 `data/themes/*/theme.conf`。

# 任务：B319 悬浮条 / 设置中心 / 短语窗口 / logo 全套跟随皮肤配色（logo 用无色 svg 按主题着色）

## 用户原话

> 「还有皮肤应用，应该要连悬浮工具栏也一起设计啊，要不然格格不入了，还有这个 logo 风格也支持根据皮肤来，我们有无色 svg 那个版本，支持一起调整颜色风格等」

## 目标

选皮肤后，**不是只有候选窗变**：悬浮工具条、设置中心窗口、短语编辑器窗口、以及悬浮条左边的 logo 都要按同一套主题配色重绘；logo 用仓库的**无色 SVG**（`huixin-mono.svg`）按主题强调色/前景色着色，不再只用固定 PNG。

## 要做的

1. **统一取色**：抽一份「主题 → 调色板」定义（放 `tools/theme_palette.h` 或共享头，供 `panel` 和 `settings_ui` 共用），键至少含：`bg`、`border`、`fg`、`fgDim`、`accent`、`hlText`、`hlBg`、`hover`；覆盖现有 6 套主题（huixin / huixin-ivory / huixin-ink / huixin-contrast / huixin-fresh / huixin-neon）+ 自定义主题（读 `~/.local/share/fcitx5/themes/<名>/theme.conf` 的 `NormalColor` / 背景 `Color`，缺失回退）
2. **`huixin-panel`**：改用这份调色板（替换 B292 里手写的 if-else），按钮/文字/边框/hover/toast 底色都跟主题走；主题变化（`QFileSystemWatcher` 盯 `classicui.conf`）即时重绘
3. **`huixin-settings-ui`**：整窗 QSS 从调色板生成（背景、卡片、表格斑马纹、按钮、选中行、Tab 栏），换肤后立刻重绘（不重启窗口）
4. **`huixin-phrases-gui`**：同样套用调色板（至少背景/文字/按钮/表格）
5. **logo 按主题着色**：用 `huixin-mono.svg`（无色）通过 `QPainter::CompositionMode_SourceIn` 或 `QSvgRenderer` 渲染后填色 —— 亮色主题填 `fg`（墨 `#1C2430`）或 `accent`（朱砂 `#C9492F` 可选），暗色主题填 `hlText`/`#C9D6F2` 等，霓虹填 `#2CF2FF`；分辨率随 24×24 逻辑尺寸 × DPR
   - 若 Qt5Svg 未链接：可事先把 `huixin-mono.svg` 光栅化（`QImage` 剪影 + `CompositionMode_SourceIn` 填色），不引新依赖的话就自己解析 path 或内置一份单色剪影 png，写清方案
   - 换肤后 logo 同步变色
6. **`--selftest`**：
   - `huixin-panel`：`skin_follow=ok` 保持，新增 `logo_tint=ok`（对亮/暗两套主题解析出的着色值不同）
   - `huixin-settings-ui`：`palette=ok`（6 套主题都能生成 QSS，且 `bg` 与主题 `theme.conf` 一致）
7. 文档 `docs/verification/b319.md`：调色板表、logo 着色方案、真机确认项留人

## 验收（硬指标，贴原始输出）

- 两个 selftest 贴 total/pass（含新断言）
- 贴一份生成出来的 QSS 片段（含 `#F4EEE2`/`#1C2430` 等）与 `huixin-neon` 的 QSS 片段（`#0B1020`/`#2CF2FF`）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
