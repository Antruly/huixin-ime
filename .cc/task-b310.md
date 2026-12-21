# 任务：设置中心皮肤页候选窗实时预览（b310，Closes #1316）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 六节不要增减。

## 背景

设置中心皮肤页现在只有 6 张主题卡片和 6 个取色小色块，看不到候选窗实际长什么样；改完自定义颜色要「生成并应用」再切输入法才知道效果。本单在皮肤页加一块 320×120 的候选窗 SVG/色卡之外的实时手绘预览（`QPainter`，不引入 Qt5Svg、不开窗口、不调 fcitx5），六色随取色与卡片点击即时刷新。

## 已核实事实

- `tools/settings_ui/main.cpp` 5699 行（当前 `origin/main` 5c7823b），只链 `huixin_host` 与 `Qt5::Widgets`（`CMakeLists.txt:511`）；**没有** Qt5Svg，预览必须用 `QPainter` 手绘。
- `struct ThemeSpec` :2067（字段 `theme`/`title`/`background`/`border`/`text`/`accent`，4 个色字段）；`themeSpecs()` :2076 六套主题的顺序是 `huixin`、`huixin-ink`、`huixin-ivory`、`huixin-contrast`、`huixin-fresh`、`huixin-neon`。**现有 4 个色字段只有 `huixin` 与 `theme.conf` 一致**，另 5 套有 8 处过期：`huixin-ink` accent `#C9492F`→`#E8E3D9`；`huixin-ivory` border `#D9D2C4`→`#2B3442`、accent `#C9492F`→`#2B3442`；`huixin-contrast` accent `#C9492F`→`#000000`；`huixin-fresh` text `#1F6FD0`→`#1B3A5C`、accent `#DCEBFA`→`#1F6FD0`；`huixin-neon` text `#2CF2FF`→`#C9D6F2`、accent `#0E2C3F`→`#2CF2FF`。
- `data/themes/<名>/theme.conf` 六色实际值（`InputPanel:NormalColor` / `CandidateLabelColor` / `HighlightCandidateColor` / `HighlightBackgroundColor` / 面板 `Color` / `BorderColor`）：
  - `huixin`：#1C2430 / #7C7568 / #C9492F / #EFDACC / #F4EEE2 / #D9D2C4
  - `huixin-ink`：#E8E3D9 / #D9D2C4 / #E8E3D9 / #3A2F2A / #1C2027 / #2B3442
  - `huixin-ivory`：#2B3442 / #2B3442 / #2B3442 / #EDE3C8 / #FAF7F0 / #2B3442
  - `huixin-contrast`：#FFFFFF / #FFFFFF / #000000 / #FFD400 / #000000 / #FFFFFF
  - `huixin-fresh`：#1B3A5C / #1B3A5C / #1F6FD0 / #DCEBFA / #F7FBFF / #D3E2F0
  - `huixin-neon`：#C9D6F2 / #5F7BA8 / #2CF2FF / #0E2C3F / #0B1020 / #1E2A44
- `class ThemeCard` :2094：`ThemeCard` 已存 `spec_`，有 `themeName()`/`title()`，`paintEvent` 画色样、标题与选中环；卡片对象名 `themeCard_<theme>`（:2103）。
- `class SkinPage` :2179：`buildUi()` :2312；卡片循环 :2331，`connect(card, &QAbstractButton::clicked, this, [this, command] { applyTheme(command); });` :2338；`colorRow` :2351；`entries[6]` :2357（顺序 背景/描边/文字/序号/高亮文字/高亮底，初值 = huixin 六色）；swatch 点选回调 :2380-2388（`customColors_[i] = picked; updateSwatch(...)`）；`layout->addLayout(colorRow);` :2394；`customActions` :2396；`applyCustomTheme()` :2286 用 `customColors_` 生成 `huixin-custom`；成员 :2520-2529（`customColors_` :2527）。
- 设置中心自检：`QT_QPA_PLATFORM=offscreen ./build/huixin-settings-ui --selftest | tail -1` 当前 = `total=19 pass=19 fail=0`；`skin-cards` 断言 :5229、`skin-custom` :5316、`skin-share` :5350 附近；汇总打印 :5635。本机 Qt5 Widgets 可用（`scripts/build.sh` 能出 `build/huixin-settings-ui`）。
- 当前 `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（b309 合入后是 0.4.39 → 0.4.40；没合则是 0.4.38 → 0.4.39）。

## 要做

1. 把 `ThemeSpec` 现有 4 个色字段按上面 `theme.conf` 表纠正（`background`=面板 `Color`、`border`=BorderColor、`text`=NormalColor、`accent`=HighlightCandidateColor），并加 `label`（CandidateLabelColor）、`hlBg`（HighlightBackgroundColor）两个字段，六套主题的 6 个色字段全部按表填写；`ThemeCard` 加 `const ThemeSpec &spec() const { return spec_; }`（主题卡片的色样/标题随之用新值，属预期）。
2. 新类 `SkinPreview : public QWidget`（放 `SkinPage` 前）：
   - 构造 `SkinPreview(const std::array<QColor, 6> &colors, QWidget *parent = nullptr)`，`setObjectName(QStringLiteral("skinPreview"))`，`setFixedSize(320, 120)`；
   - `void setColors(const std::array<QColor, 6> &colors)` 更新并 `update()`；`std::array<QColor, 6> colors() const`；
   - 颜色顺序固定：`[0]=面板底 [1]=描边 [2]=普通字 [3]=序号 [4]=高亮字 [5]=高亮底`；
   - `paintEvent`：`QPainter` + `Antialiasing`，在 320×120 内画一块圆角面板（填充 `[0]`、2px 描边 `[1]`），面板里一行四格候选，每格画序号与候选字：第 1 格底 `[5]`、序号 `1`（起用 `[4]`）、字 `会心`（`[4]`）；第 2–4 格无底、序号 `2`/`3`/`4` 用 `[3]`、示例字 `主题预览` 用 `[2]`。别用 `QImage`/外部文件，不读 `theme.conf`。
3. `SkinPage`：
   - 成员加 `SkinPreview *preview_ = nullptr;`，`buildUi()` 在 `layout->addLayout(colorRow);`（:2394）之后紧接建 `preview_` 并 `layout->addWidget(preview_);`，初值 `customColors_`（= huixin 六色，建 preview 前 `customColors_` 已由 entries 填好）；
   - swatch 选色回调（:2385 `customColors_[i] = picked;` 之后）追加 `preview_->setColors(customColors_);`；
   - 卡片点击 lambda（:2338）改成先 `preview_->setColors({QColor(spec.background), QColor(spec.border), QColor(spec.text), QColor(spec.label), QColor(spec.accent), QColor(spec.hlBg)});` 再 `applyTheme(command);`（lambda 捕获 `spec` 值拷贝，注意 `spec` 是循环变量引用）；
   - 加 `SkinPreview *preview() const { return preview_; }` 供自检。
4. `--selftest`：在 `skin-cards` 断言之后加一条 `harness.check("skin-preview", ..., 说明)`（**像素断言必须字体无关**，见「审查意见（第 1 轮）」）：
   - `skin->findChild<QWidget *>("skinPreview")` 存在且 `size() == QSize(320, 120)`，`preview == previewWidget->...` 可用；
   - `preview->colors()` 在三种状态下逐项等于期望六色：初始 huixin `#F4EEE2 #D9D2C4 #1C2430 #7C7568 #C9492F #EFDACC`；`setColors({#102030,#405060,#F0F0F0,#80A0C0,#FF8800,#334455})` 之后；`themeCard_huixin-neon` 按钮 `click()` 之后 `#0B1020 #1E2A44 #C9D6F2 #5F7BA8 #2CF2FF #0E2C3F`（`liveTools_` 为 false 时 `applyTheme` 只提示不切皮肤，不影响预览）；
   - 三态各自的 `preview->grab().toImage()` 逐色数像素：填充色 `[0]` 面板底、`[1]` 描边、`[5]` 高亮底必须恒 > 0；
   - 字形色 `[2]` 普通字、`[3]` 序号、`[4]` 高亮字：先用 `QFontMetrics(previewWidget->font()).inFont(QChar(0x4F1A))`（`会`）判断本环境有没有中文字形；有则三色像素数都必须 > 0；没有则 `[3]`/`[4]`（序号是 `1`–`4` 拉丁数字）仍必须 > 0，`[2]` 只认 `colors()[2]`，不再判像素；
   - 说明尾部固定带 `font=cjk` 或 `font=no-cjk`，便于文档区分两种口径，例如 `huixin=ok custom=ok neon=ok size=320x120 font=cjk`；
   - 自检总数 19 → 20（不变）。
5. `VERSION` 第三位 +1（现读再 +1）。

## 不许

- 不改 `src/`、`data/`、`tools/huixin-theme`、`CMakeLists.txt`、`scripts/`、`tools/settings_ui/` 以外任何文件；只改 `tools/settings_ui/main.cpp`、`docs/verification/b310.md`、`VERSION`。
- 不引入 Qt5Svg / Qt5Gui 之外的新依赖，不开新窗口、不调 `huixin-theme`、不调 fcitx5，不在 `paintEvent` 里读文件或 `getenv`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真实 `~/.config/fcitx5/` 与 `~/.local/share/`（自检一律临时目录）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。
- 不改已有 19 条自检断言的判定与文案（只新增）。

## 交付物

- `tools/settings_ui/main.cpp`：`ThemeSpec` 现有色字段按 `theme.conf` 纠正 + 新增 `label`/`hlBg` 两色字段、`SkinPreview`、`SkinPage` 预览联动、selftest 新增 `skin-preview`。
- `VERSION` 第三位 +1。
- `docs/verification/b310.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `QT_QPA_PLATFORM=offscreen ./build/huixin-settings-ui --selftest | tail -6`（含 `PASS\tskin-preview` 与 `total=20 pass=20 fail=0`）；
  - `QT_QPA_PLATFORM=offscreen ./build/huixin-settings-ui --selftest | grep -E 'skin-(cards|preview)'` 原样（本机有中文字形时 note 带 `font=cjk`）；
  - **无中文字形环境的同一命令原始输出**（`font=no-cjk`，`PASS\tskin-preview` 且 `total=20 pass=20 fail=0`）：用 `docker.m.daocloud.io/library/ubuntu:24.04`，按 `.github/workflows/ci.yml` 同款 `apt-get install --no-install-recommends build-essential cmake fcitx5 libfcitx5core-dev libfcitx5config-dev libimecore-dev libimepinyin-dev libboost-dev qtbase5-dev`，`cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr && cmake --build build --target huixin-settings-ui --parallel`，再跑 `./build/huixin-settings-ui --selftest | grep -E 'skin-preview|total='`；
  - `./scripts/check-cli-selftest.sh | tail -3`；
  - `./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb | tail -1`。
- `## 4. 结论` 一节逐条核对验收点，并写清两种字体环境的口径差异。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 35 轮，构建最多 3 次。第 1 次改 `main.cpp` 之前先建 `docs/verification/b310.md` 骨架（节标题 + 口径写满）；第 5 轮前写完 `SkinPreview` 与 `SkinPage` 联动，第 12 轮前跑通 `--selftest`（`total=20`），余下时间补文档与 deb 校验。

**第 10 分钟前先建 `docs/verification/b310.md` 骨架**，再动 `tools/settings_ui/main.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。

## 审查意见（第 1 轮，2026-12-21）

第 1 轮 PR 打回原因：CI `build (ubuntu-24.04)` / `build (ubuntu-26.04)` 的「用户态 CLI 冒烟」都挂在 `FAIL huixin-settings-ui --selftest (rc=1)`，`total=67 pass=66 fail=1`。本地有中文字体时 `total=20 pass=20 fail=0`，所以本地自检看不出问题。

复现（无 CJK 字体的干净环境，`docker.m.daocloud.io/library/ubuntu:24.04` + CI 同款 apt 依赖，只编 `huixin-settings-ui` 目标）：

```text
FAIL	skin-preview	huixin=#1C2430 custom=#F0F0F0 neon=#C9D6F2 size=320x120
total=20 pass=19 fail=1
```

缺的正是三组「普通字」色 `[2]`：只有 `会心` / `主题预览` 用 `[2]`，环境没有中文字形时 Qt 不落像素，`countPixels(#1C2430/#F0F0F0/#C9D6F2) == 0`；填充色 `[0][1][5]` 与序号数字的 `[3]`/`[4]` 照常命中。所以**不能要求 `[2]` 在任何环境都有精确像素**，也不能把 `countPixels` 放宽成估计或删掉六色检查。

修法（已写进上面「要做」第 4 条与「交付物」）：`colors()` 三态逐项比对六色 + 抓图像素分填充色/字形色判定，字形色按 `QFontMetrics(...).inFont(QChar(0x4F1A))` 分 `font=cjk` / `font=no-cjk` 两档，note 尾部固定带档位；无中文字形时 `[2]` 只认 `colors()[2]`，`[3]`/`[4]` 仍要像素 > 0。交付文档 §3 必须同时贴本机（`font=cjk`）与 docker 24.04（`font=no-cjk`）两份原始输出，并确认 CI 同款 `scripts/check-cli-selftest.sh` 在两种环境都不再 FAIL。工作区不改 `src/`/`data/`，其余「不许」条款不变。
