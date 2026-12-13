# 任务：三套候选窗主题——墨、象牙、高对比（b104，Closes #635）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。`##` 七节不增减。

## 背景

现在仓库只有一套主题 `data/themes/huixin`（墨字象牙底 + 一点朱砂）。M13 的「多套主题」一直没做，
用户想按环境换配色（夜里用深色、投影用高对比）只能自己改 `theme.conf`。

## 已核实事实

`origin/main = 89ececa`（`VERSION` = 0.3.15）。

- 主题目录 `data/themes/huixin/` 现有 6 个文件：`theme.conf`、`panel.png`、`highlight.png`、
  `arrow.svg`、`next.svg`、`prev.svg`、`radio.svg`（svg 共 4 个）。
- `theme.conf` 的节：`[Metadata]`、`[InputPanel]`、`[InputPanel/TextMargin]`、
  `[InputPanel/ContentMargin]`、`[InputPanel/Background]`；`Image=panel.png` 是相对于本主题目录的路径。
  颜色常量见 `docs/BRAND.md`，默认值是 `NormalColor=#2B3442`、`Background.Color=#F4EEE2`、
  `HighlightBackgroundColor=#F6E3DD`。
- 打包只装了主主题：`CMakeLists.txt:432-435`
  `install(DIRECTORY data/themes/huixin DESTINATION ${CMAKE_INSTALL_DATADIR}/fcitx5/themes)`。
- `scripts/check-deb.sh` 当前 `total=36 pass=36 fail=0`（本机实测）。
- fcitx5 从 `<prefix>/share/fcitx5/themes/<目录名>/theme.conf` 读主题，主题名取 `[Metadata] Name`。

## 要做

1. 新增三个主题目录，各含 `theme.conf` + 与主主题同名的图片文件（PNG/SVG 直接复制主主题的那几张，
   不要重新生成）：
   - `data/themes/huixin-ink/`：深色底（背景 `#1C2027` 一档），文字 `#E8E3D9`，高亮底 `#3A2F2A`，朱砂强调；
   - `data/themes/huixin-ivory/`：浅色中性底（背景 `#FAF7F0`），文字 `#2B3442`，高亮底 `#EDE3C8`；
   - `data/themes/huixin-contrast/`：纯黑底 `#000000`、纯白文字 `#FFFFFF`、高亮底 `#FFD400`、
     高亮文字 `#000000`，`BorderColor=#FFFFFF`。
2. 三个 `theme.conf` 的**节与键必须与主主题逐一相同**（只改颜色值、`[Metadata] Name`、
   `Name[zh_CN]`、`Description`）；`ScaleWithDPI`、`LabelTextSizeFactor`、各 margin 数值照抄。
   `[Metadata] Name` 分别用 `Huixin Ink` / `Huixin Ivory` / `Huixin Contrast`，`Name[zh_CN]` 用「会心·墨」/
   「会心·象牙」/「会心·高对比」，`Version=1`，`Author=zhuweiye`。
3. `CMakeLists.txt` 的 install 段把四个目录一次装掉（`data/themes/huixin` 保持原样，再加三个），
   不要写成通配符以外的花活。
4. `VERSION` 第三位 +1（开工 `cat VERSION` 现读，当前 0.3.15）。

## 不许

- 不执行 `git commit` / `git push` / `gh pr create` / `gh pr merge` / `git switch main`。
- 不改 `src/`、`tools/`、`tests/`、`.github/`、`assets/icons/`；不动主主题 `data/themes/huixin/` 的任何字节。
- 不重新生成 PNG/SVG，不引入新字体、不写 CSS/QSS。
- 文档、注释、提交信息里不出现 AI/代理/IDE 工具名；`theme.conf` 注释用中文。

## 交付物

- `data/themes/huixin-ink/`、`data/themes/huixin-ivory/`、`data/themes/huixin-contrast/` 三个目录，
  `CMakeLists.txt` install 段、`VERSION`。
- `docs/verification/b104.md`，`## 3. 原始输出` 必须有：
  - `ls data/themes/*/ | head -40`；
  - 三份 `theme.conf` 与主主题的键差异：
    `for t in huixin-ink huixin-ivory huixin-contrast; do diff <(grep -o '^[A-Za-z]*=' data/themes/huixin/theme.conf) <(grep -o '^[A-Za-z]*=' data/themes/$t/theme.conf) && echo "$t keys-same"; done`；
  - `./scripts/build.sh --deb` 末尾行 + `dpkg -c build/huixin-ime_*.deb | grep themes/` 的完整输出（四个目录都要在）；
  - `./scripts/check-deb.sh build/huixin-ime_*.deb | tail -2`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对；`## 5. 口径` 写清「只改配色，不动布局与字号；主题由 fcitx5 侧选择」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 120 轮，构建最多 4 次。

**第 3 次 Bash 之前先建 `docs/verification/b104.md` 骨架**，**第 6 次 Bash 之前必须建好一个主题目录**。
这是纯数据单，不要花时间去读引擎代码；`theme.conf` 照主主题改色即可，图片直接 `cp`。
