# 任务：设置中心皮肤页一键体检当前主题（b312，Closes #1325）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

皮肤页已有切换、自定义、导出/导入和候选窗预览（b310），但用户改完 `theme.conf` 或导入主题包后，不知道当前主题体检是否通过，只能去命令行跑 `huixin-theme check`。本单在皮肤页加一个「体检当前主题」按钮，调 `huixin-theme --json check <主题>`，把通过/失败项显示在提示行里。

## 已核实事实

- `tools/settings_ui/main.cpp` 共 5884 行；`VERSION` 当前 0.4.40。
- `class SkinPage` 在 2245 行；`buildUi()` 里的按钮行在 2484–2543 行（`skinRestore` 2489、`skinExport` 2495、`skinImport` 2516），状态标签 `hint_` 在 2544 行起，objectName `skinHint`。
- 私有辅助 `runThemeTool(const QStringList &args, int *exitCode = nullptr)` 在 2579 行：用 `toolExecutable("huixin-theme")` 起 `QProcess`，只判「正常退出且退出码 0」，**不读 stdout**；`waitForFinished(4000)`。
- `setStatus(const QString &text, bool error)` 在 2561 行：写 `hint_` 文案与颜色（error 红 `#B00020`，正常 `#4B4439`）。
- `currentTheme_` 由 `refreshCurrent()`（2569 行）从 `classicui.conf` 顶层 `Theme=` 读出，可能为空。
- `huixin-theme --json check huixin` 实测输出（退出码 0）：
  `{"ok":true,"themes":[{"theme":"huixin","dir":"…","checks":4,"fail":0,"items":[{"name":"theme.conf","ok":true},{"name":"panel.png","ok":true},{"name":"highlight.png","ok":true},{"name":"svg","ok":true}]}],"summary":{"themes":1,"checks":5,"fail":0}}`
  有失败项时退出码 1，但 stdout 仍打印完整 JSON（`ok:false`、`items[].ok:false`、`summary.fail>0`）。
- 自检 `main()` 在 5170 行起：`options.liveTools = false`（5190 行），所以自检里不能真起 `huixin-theme`；现有 `exportThemeTo`/`importThemeFrom` 在 `!liveTools_` 时返回 false 并把「自检…」写进 `hint_`（`skin-share` 断言在 5520 行附近检查 `hint_` 含「自检」）。
- 自检基线：`QT_QPA_PLATFORM=offscreen ./build/huixin-settings-ui --selftest` → `total=20 pass=20 fail=0`（`skin-preview` 断言在 5398 行附近）。`scripts/check-cli-selftest.sh` 当前 `total=67 pass=67 fail=0`；`check-deb.sh` 当前 `total=62 pass=62 fail=0`。

## 要做

1. `SkinPage` 增加按钮「体检当前主题」，objectName `skinCheck`，放在 actions 行（`skinImport` 之后、`actions->addStretch()` 之前）。
2. 新增一个可单测的解析函数（`SkinPage` 的 static 成员或文件内自由函数均可，签名自定但须能从 `selftest` 直接调用）：输入 `huixin-theme --json check` 的 stdout 文本，返回结构含 `ok`、主题名、`summary.fail`、失败项名列表（取 `themes[].items[]` 里 `ok==false` 的 `name`，多个主题时带 `主题:项名` 或按主题分组输出都行，但坏夹具那条失败项名必须出现在结果里）。解析失败（空串、非 JSON、缺 `summary`）返回 `ok=false` 且失败项为空或标「解析失败」，不崩。
3. `SkinPage::checkCurrentTheme()`（public，供自检调用）：
   - `!liveTools_`：`setStatus("自检模式不体检主题", false/true 均可)` 并返回 false，不启进程；
   - 否则主题名取 `currentTheme_.isEmpty() ? "huixin" : currentTheme_`，调 `huixin-theme --json check <主题名>` 并读 stdout（扩展现有 `runThemeTool` 加可选 stdout 出参，或新写 `runThemeToolOutput`；`check` 失败时退出码 1 不算启动失败，仍要解析 stdout）；
   - 体检通过：`setStatus("体检通过: <主题>（<checks> 项）", false)`；
   - 有失败：`setStatus("体检未通过: <主题> 失败项 <项1,项2>", true)`；
   - 起不来进程/解析不了：`setStatus("体检失败: <主题>", true)` 并返回 false。
4. `selftest()` 里 `skin-preview` 断言之后新增 `skin-check` 断言，至少 4 条子条件、全部用内存夹具与 `findChild`：
   - `skin->findChild<QPushButton *>("skinCheck") != nullptr`；
   - `liveTools=false` 下调 `skin->checkCurrentTheme()` 返回 false 且 `hint_` 文案含「自检」；
   - 解析函数吃「好夹具」JSON（照抄上面实测输出，1 套主题 4 项全 ok、`summary.fail=0`）→ `ok=true`、失败项为空；
   - 解析函数吃「坏夹具」JSON（`summary.fail=1`，`items` 里 `panel.png` 为 `{"name":"panel.png","ok":false}`）→ `ok=false`、失败项列表含 `panel.png`；再加一条空串/乱码返回不崩（`ok=false`）。
   断言输出行 `PASS\tskin-check\t…`，原有断言一条不改；自检总数由 20 变 21（以实跑为准，同步改文档与 PR 正文）。
5. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读再 +1，不写死）。
6. `docs/THEME.md` 的皮肤页/设置中心相关段落（第 4 节「用设置中心生成」附近或第 5 节前）补一句：皮肤页「体检当前主题」调 `huixin-theme --json check`，失败时把失败项列在提示行。

## 不许

- 只改 `tools/settings_ui/main.cpp`、`docs/THEME.md`、`docs/verification/b312.md`、`VERSION`；不动 `tools/huixin-theme`、`src/`、`data/`、`scripts/`、`CMakeLists.txt`。
- 不改 `huixin-theme` 的 JSON 字段名与 check 口径；不新增第三方依赖。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真实 `~/.config/fcitx5/` 与 `~/.local/share/`（自检一律临时目录 / 内存夹具）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/settings_ui/main.cpp`：`skinCheck` 按钮、`checkCurrentTheme()`、JSON 解析函数、`selftest()` 新增 `skin-check` 断言。
- `docs/THEME.md`：同步一句说明。
- `VERSION` 第三位 +1。
- `docs/verification/b312.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `QT_QPA_PLATFORM=offscreen ./build/huixin-settings-ui --selftest | tail -6`（含 `total=21 pass=21 fail=0`，数字以实跑为准）；
  - 同上 `| grep -E 'skin-(cards|preview|check)'` 的原样输出；
  - `./scripts/check-cli-selftest.sh | tail -3`；
  - `./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_<版本>_amd64.deb | tail -1`。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 3 次。第 1 次改 `tools/settings_ui/main.cpp` 之前先建 `docs/verification/b312.md` 骨架（节标题 + 口径写满）；第 8 轮前改完按钮与解析函数；第 15 轮前自检全 PASS；余下时间补文档、CLI 冒烟与 deb 校验。

**第 10 分钟前先建 `docs/verification/b312.md` 骨架**，再动代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
