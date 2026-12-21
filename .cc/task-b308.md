# 任务：设置中心皮肤页加「导出当前皮肤 / 导入主题包」（b308，Closes #1310）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

b307 已把主题打包分享做成 `huixin-theme export / import`，但入口只在命令行；设置中心「皮肤」页能切皮肤、能调色生成自定义皮肤，却没有导出/导入的地方。本单在皮肤页加两个按钮接上这两个子命令，自检模式不调外部脚本。

## 已核实事实

- `tools/settings_ui/main.cpp` 5505 行（当前 `origin/main` d2a9c97）。
- `QFileDialog` 已 include（:21），`PhrasePage` 在 :2625 用 `QFileDialog::getOpenFileName`。
- `toolExecutable(const QString &name)` :143：先看 `applicationDirPath()/<name>` 是否可执行，再 `QStandardPaths::findExecutable`。`./scripts/build.sh` 会把 `huixin-theme` 拷到 `build/`，与 `build/huixin-settings-ui` 同目录。
- `class SkinPage : public QWidget` :2179；构造 `SkinPage(const QString &classicUiPath, bool liveTools, QWidget *parent = nullptr)` :2181（`setObjectName("skinPage")` :2186）。
- 公开方法：`cardCount()`、`themeNames()`、`currentTheme()`、`applyTheme()` :2203、`restoreTheme()` :2217、`setCustomDataRoot()`、`applyCustomTheme()` :2233。
- `buildUi()` :2259：卡片行 → 「自定义皮肤」6 个色块（`skinCustomColor%1` :2316）→ `skinCustomApply` 按钮 :2346 → `actions` 行里的 `skinRestore` 按钮 :2355 → `hint_` 状态 label 从 :2362 起 → `layout->addStretch()`。
- `setStatus(text, error)` :2381（写 `hint_`）；`refreshCurrent()` :2390；`runThemeTool(const QStringList &args)` :2399（找 `huixin-theme`，`waitForStarted(1500)`、`waitForFinished(4000)`，`NormalExit && exitCode==0` 才算成功；**拿不到退出码以外的东西，要区分 rc=4 得自己拿 exitCode**）；成员 `liveTools_` :2419。
- `runSelftest()` :4977 起；`options.liveTools = false` :5001（整窗都不调外部脚本）；皮肤断言从 :5112 起：`skin-cards` 期望 `cardCount()==6` 且六套主题全在，随后 `skin-custom`（`generateCustomTheme` + `skin->applyCustomTheme()` + 按钮 `skinCustomApply` 存在），再往后是 `dict-import`、`about`、`offscreen` 等。当前 `./build/huixin-settings-ui --selftest | tail -1` = `total=17 pass=17 fail=0`。
- `huixin-theme` 在 main 已有（0.4.37）：`export [名字] [输出文件]`——先体检，失败退 1 不产包；`import [--force] <文件> [名字]`——成员不合法退 2、体检失败退 1、目标已存在退 4、成功退 0 并打印 `theme=<名> dir=<路径> files=<N> checks=<M> fail=0`。环境变量 `HUIXIN_THEME_ROOT` 改系统主题根（`<根>/<主题名>` 就是主题目录），用户主题根落 `XDG_DATA_HOME/fcitx5/themes/<名字>`。`data/themes/huixin/` 有 7 个文件：`theme.conf`、`panel.png`、`highlight.png`、`arrow.svg`、`next.svg`、`prev.svg`、`radio.svg`。
- `docs/THEME.md` 的「### 分享给朋友（export / import）」在 :258，讲的全是命令行用法；下一个标题「### 验一下」在 :287。
- 当前 `VERSION` 0.4.37。

## 要做

1. `SkinPage` 加两个按钮，放 `actions` 行（`skinRestore` 旁边）：`skinExport` 文案「导出当前皮肤…」、`skinImport` 文案「导入主题包…」；两个按钮的 `objectName` 就写这两个名字。给 `hint_` 加 `objectName("skinHint")`，方便自带断言读文案。
2. 两个可测方法（public，返回 bool，成功/失败用 `setStatus` 写中文文案）：
   - `bool exportThemeTo(const QString &file)`：当前主题取 `currentTheme_`（空则 `huixin`）。`liveTools_ == false` 时 `setStatus(QStringLiteral("自检不导出主题"), true)` 并返回 false、不建文件。否则调 `huixin-theme export <当前主题> <file>`，成功 `已导出: <file>`，失败 `导出失败: <file>`（`error=true`）。
   - `bool importThemeFrom(const QString &file, bool force)`：`liveTools_ == false` 时 `setStatus(QStringLiteral("自检不导入主题"), true)` 返回 false。否则调 `huixin-theme import [--force] <file>`（`force` 为真时 `--force` 在文件名之前）；成功 `setStatus(QStringLiteral("已导入主题包: ") + file, false)` 并 `refreshCurrent()`；失败时：退出码 4 提示含「已存在」、退出码 1 提示含「体检」、退出码 2 提示含「包不合法」，其它 `导入失败: <file>`，全部 `error=true`、返回 false。为了拿退出码，给 `runThemeTool` 加一个可选出参（如 `int *exitCode = nullptr`）或另写一个返回退出码的助手；`applyTheme`/`restoreTheme` 仍按 0 成功判。
3. 按钮槽（只在按钮 `clicked` 里做选文件，`liveTools_ == false` 先于对话框判断，直接调方法由它写提示）：
   - 导出：`QFileDialog::getSaveFileName(this, QStringLiteral("导出当前皮肤"), <当前主题>-theme.tar.gz, QStringLiteral("主题包 (*.tar.gz)"))`，空串（取消）直接返回，否则 `exportThemeTo(文件)`。
   - 导入：`QFileDialog::getOpenFileName(this, QStringLiteral("导入主题包"), QString(), QStringLiteral("主题包 (*.tar.gz)"))`；空串返回；调 `importThemeFrom(文件, false)`；若失败且是「已存在」（可让方法把退出码或状态带出来，别靠解析中文）则 `QMessageBox::question` 问「覆盖已存在的主题？」，「是」再调 `importThemeFrom(文件, true)`。
4. `runSelftest()` 加断言（至少两条，总数 17 → ≥19，名称用 `skin-share` 与 `skin-share-live`），都只用 QTemporaryDir 下的路径，不碰真实家目录：
   - `skin-share`（现有 `liveTools=false` 的窗口）：`findChild<QPushButton*>("skinExport")` 与 `("skinImport")` 都非空；`findChild<QLabel*>("skinHint")` 非空；`skin->exportThemeTo(dir.filePath("self.tar.gz")) == false` 且该文件不存在；`skinHint->text()` 含「自检」。
   - `skin-share-live`：另建 `SkinPage live(uiClassicUiPath, true)`（`classicUi` 是已有临时文件，`Theme=huixin`）。先用 `qputenv` 把 `HUIXIN_THEME_ROOT` 指到临时根，并用 QDir 把源码树 `data/themes/huixin`（`QCoreApplication::applicationDirPath() + "/../data/themes/huixin"`）拷成 `<临时根>/huixin`；`qputenv("XDG_DATA_HOME", <临时数据根>)`。断言：`live.exportThemeTo(<tmp>/pkg.tar.gz) == true` 且文件大小 > 0；`live.importThemeFrom(<tmp>/pkg.tar.gz, false) == true` 且 `<临时数据根>/fcitx5/themes/huixin/theme.conf` 存在；再 `live.importThemeFrom(<tmp>/pkg.tar.gz, false) == false`（已存在）；`live.importThemeFrom(<tmp>/pkg.tar.gz, true) == true`（覆盖）。跑完把这两个环境变量恢复成旧值（旧值为空则 `qunsetenv`）。
5. `docs/THEME.md`「### 分享给朋友（export / import）」末尾补一小段：设置中心「皮肤」页的「导出当前皮肤…」「导入主题包…」调的是同样的 `export` / `import`；导入目标已存在时会问是否覆盖（对应 `--force`）。不写家目录绝对路径。
6. `VERSION` 第三位 +1（0.4.37 → 0.4.38）。

## 不许

- 不改 `src/`、`data/`、`CMakeLists.txt`、`tools/huixin-theme`、`tools/panel/`；只改 `tools/settings_ui/main.cpp`、`docs/THEME.md`、`docs/verification/b308.md`、`VERSION`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真实 `~/.config/fcitx5/` 与 `~/.local/share/fcitx5/`（自检一律临时根 + `qputenv` 恢复）。
- 不引入 python / jq 依赖；不自造一套 tar 解包，全走 `huixin-theme`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/settings_ui/main.cpp`：`skinExport` / `skinImport` 按钮与槽、`exportThemeTo` / `importThemeFrom`、`skinHint`、selftest 两条新断言。
- `docs/THEME.md` §4 分享小节补设置中心入口。
- `VERSION` 0.4.37 → 0.4.38。
- `docs/verification/b308.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-settings-ui --selftest | tail -3` 与两条新断言（`skin-share`、`skin-share-live`）的 PASS 行；
  - `./build/huixin-settings-ui --selftest | tail -1` 的 `total=… pass=… fail=…`；
  - `./scripts/check-cli-selftest.sh | tail -3`；
  - `./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_0.4.38_amd64.deb | tail -1`；
  - 一条命令行对照：`HUIXIN_THEME_ROOT=<临时根> XDG_DATA_HOME=<临时根> ./build/huixin-theme export huixin <临时根>/x.tar.gz` 与 `import <临时根>/x.tar.gz` 的原始输出（说明按钮调的就是这两条）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 60 轮，构建最多 3 次。第 10 分钟前先建 `docs/verification/b308.md` 骨架（节标题 + 口径写满），第 20 轮前改完按钮与两个方法，第 40 轮前跑通 `--selftest`。

**第 10 分钟前先建 `docs/verification/b308.md` 骨架**，再动 `tools/settings_ui/main.cpp`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
