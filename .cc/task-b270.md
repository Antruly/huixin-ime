# 任务：b270——huixin-panel 最左侧加会心 logo，点击打开 GitHub（task-b270，Closes #1199）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

上一轮 PR #1204 被审查打回：缺 `docs/verification/b270.md`，PR 正文没有原始输出，分支也落后。用户要求悬浮工具条最左边放会心 logo，点击能打开 GitHub 仓库。本单补齐验收后重做。

## 已核实事实

- `tools/panel/panel.cpp:212-266` `Panel::buildUi()`：`outer` 是 QVBoxLayout（margins 10,7,10,7）；`layout` 是 QHBoxLayout（spacing 4），只往里加 `QToolButton`（38x30，文字图标）；当前没有任何 logo。
- `tools/panel/panel.cpp:804-824` `runSelftest()`，第 817-822 行输出固定一行：
  `selftest: config=… lock=… dbus=… map=… click_hides=… no_accept_focus=…`。
- `tools/panel/panel.cpp:562` `mousePressEvent` 刷新 `lastClickMs_`；`tools/panel/panel.h:54` `kClickGuardMs = 800`；`panel.cpp:120-130` `shouldHideForIm()` 用它防止点击后 800ms 内隐藏。
- `tools/panel/main.cpp:87-101` 已有 `--version` / `--json` 预扫，输出 `{"version":"<ver>"}`；`main.cpp:30-46` 是 usage。
- `assets/icons/png/huixin-16.png`、`huixin-22.png`、`huixin-32.png` 都在；`CMakeLists.txt:475-485` 是 `huixin-panel` 目标（Qt5::Widgets、Qt5::DBus，注入 `HUIXIN_VERSION`）。
- 当前 `bash scripts/check-deb.sh build/huixin-ime_<ver>_amd64.deb` 是 39/39，`bash scripts/check-cli-selftest.sh` 是 36/36（开工实测为准）。

## 要做

1. `tools/panel/panel.cpp` `buildUi()`：在按钮之前的最左侧加一个 18x18 的 logo 标签（`QLabel` + `QPixmap`），用仓库现成图标（`assets/icons/png/huixin-16.png` 或 `huixin-22.png`）编译期嵌入（Qt 资源 `.qrc`，在 `CMakeLists.txt` 的 `huixin-panel` 源里注册）；不读运行时文件路径，不造新图形。logo 与按钮区间距 4-8px，面板宽度随布局自然增加。
2. logo 可点击：鼠标左键点击调用 `QDesktopServices::openUrl(QUrl("https://github.com/Antruly/huixin-ime"))`；悬停手型光标（`PointingHandCursor`），tooltip 文案 `会心输入法 · 打开项目主页`；点击时更新 `lastClickMs_`，800ms 内不被自动隐藏；不抢焦点（NoFocus），不设 `WA_TransparentForMouseEvents`；按在 logo 上拖动不能误触打开。
3. `--selftest` 原有六字段一字不变，新增一项 `logo=ok`（或 `logo_px=18`）：验证资源 pixmap 非空且为 18x18，点击 URL 常量就是仓库地址；不建窗口、不联网。把点击 URL 提成可直接调用的常量/函数以便自检。
4. `./build/huixin-panel --version --json` 仍输出单行 `{"version":"<ver>"}`，其它 CLI 行为不变。
5. `VERSION` 第三位 +1（开工先 `cat VERSION` 现读，不要照抄示例号）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 除了 `tools/panel/panel.cpp`、`tools/panel/panel.h`、新建的 `tools/panel/panel.qrc`、`CMakeLists.txt`（只允许注册 qrc 源）、`VERSION`、`docs/verification/b270.md`，不改其它文件。
- 不改按钮逻辑、D-Bus、自动显隐规则；不新增外部依赖；不做运行时网络请求或读用户目录。
- 不启动真窗口、不碰桌面、不碰 `fcitx5` / `dpkg` / `apt` / `systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查），临时路径脱敏成 `<tmp>`。

## 交付物

- 面板 logo 与点击打开仓库的实现、`--selftest` 新断言、`VERSION` 第三位 +1。
- `docs/verification/b270.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含上面列出的文件）；
  - `cat VERSION`；
  - `./build/huixin-panel --selftest` 完整一行输出（含 `logo=ok` 或 `logo_px=18`，六字段原样）；
  - `./build/huixin-panel --version --json` 输出与退出码；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=36 pass=36 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5，另写一行「真机看 logo 与点击：待人工」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b270.md` 骨架**（节标题 + 口径写满），
再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
