# 任务：b266——自绘候选窗评估：最小 Qt5 原型 + go/no-go 报告（task-b266，Closes #1186）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

issue #1186：评估「自绘候选窗」是否值得做——皮肤、多行、图标、动效都能自由做，但 Wayland 焦点、多屏、输入框跟随要自己扛。本轮（路线 A）只交评估文档与可跑原型，**不替换主线候选窗**；go/no-go 由人拍板。

## 已核实事实

- `origin/main` = `1498953`（b265 已合，`VERSION=0.3.131`）。开工先 `cat VERSION` 现读，在其基础上第三位 +1（应为 `0.3.132`）。
- 引擎里没有 `updatePanel` 这个函数。候选提交通道是 `src/fcitx5/huixin.cpp:951` `void Engine::updateUI(fcitx::InputContext *inputContext)`：第 954–955 行 `auto &panel = inputContext->inputPanel(); panel.reset();`，第 969 / 990 / 1019 / 1047 行 `panel.setCandidateList(std::move(list));`，第 970–972 / 992–994 / 1020–1022 / 1051–1052 行 `updatePreedit()` + `updateUserInterface(fcitx::UserInterfaceComponent::InputPanel)`，第 980–981 / 1005–1006 / 1030–1031 行 `panel.setPreedit()` / `panel.setClientPreedit()`。
- 现有 Qt5 浮条的做法可复用：`tools/panel/panel.cpp:115-117` `panelWindowFlags()` 返回 `Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus`；第 184–187 行 `WA_ShowWithoutActivating` / `WA_X11DoNotAcceptFocus`（`true`） / `WA_TranslucentBackground` / `setFocusPolicy(Qt::NoFocus)`。`tools/panel/main.cpp:170-175` 在 `QApplication` 之前 `qputenv("QT_QPA_PLATFORM", "xcb")` 强制 X11 后端。
- `CMakeLists.txt:24` `find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets DBus)`；主 target `huixin-panel` 在 475–485 行并有 `install()`（进 deb）。CI 装 `qtbase5-dev`；本机缺系统 Qt5 开发文件时走本地前缀 `${HOME}/.local/opt/huixin-deps/usr`（`scripts/build.sh` 的做法，lint 已放行），独立原型 cmake 缺系统 Qt5 时要带 `-DCMAKE_PREFIX_PATH`。
- `scripts/check-delivery.sh` 第 2 关：`src/`、`tools/` 下每个新增（未跟踪）`.cpp` 的 basename 必须出现在根 `CMakeLists.txt` 里，只在 `tools/candwin-proto/CMakeLists.txt` 里登记会报「新源文件未注册到 CMakeLists.txt」。第 1 关：动了 `CMakeLists.txt` 必须动 `VERSION`。第 3 关：新增头文件必须在 `src/` 或 `tools/` 下。第 5 关：`docs/verification/` 必须有改动、至少一对 ``` 围栏代码块、无「待填 / 本节要放什么」占位句。
- 基线（`origin/main` 构建产物）：`./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.131_amd64.deb`；`bash scripts/check-deb.sh build/huixin-ime_0.3.131_amd64.deb` 末行 `total=39 pass=39 fail=0`；`./build/huixin-session-probe --cases tests/session/cases.tsv` 末行 `total=38 pass=37 fail=1`（`重打置顶-不跨串` 现成失败）；`tests/smoke/keys.txt` 24 行。
- `/usr/bin/fcitx5-diagnose` 第 972–981 行内部调用 `fcitx5-remote`，按仓库硬规则不许执行。

## 要做

1. 读 `src/fcitx5/huixin.cpp:951-1053` 的 `Engine::updateUI`，在 `docs/verification/b266.md` 列出「自绘」要接管的东西：显示、翻页、选词、焦点、输入框矩形跟踪（fcitx5 的 `Rect` 从哪取、怎么跟），每条带文件:行号依据。
2. 新建最小原型 `tools/candwin-proto/`（独立 `CMakeLists.txt`，只链 Qt5 Widgets）：单文件 Qt5 无边框窗口，用假数据画 3 条候选（序号 + 文字 + 标记），支持 `↑↓` 与数字键 1/3 选择（只打日志）；加 `--self-check`——在 `QT_QPA_PLATFORM=offscreen` 下建窗、灌 3 条假候选、走与真实按键相同的处理函数注入 `↑↓` 与数字键 1/3，打印 3 次选择日志后退 0。**不接 fcitx5、不安装为系统命令、不进 deb、不加进根 CMakeLists 的 target**。
3. 根 `CMakeLists.txt` 末尾加一行注释登记原型源文件名（只加注释：不 `add_subdirectory`、不加 target、不 `install`），过 `check-delivery.sh` 第 2 关。
4. `docs/verification/b266.md` 写实测与评估：X11 下能否置顶、能否跟随输入框、多屏坐标、Wayland 已知失效点（按 `XDG_SESSION_TYPE` 与只读资料说明，不跑 fcitx5 命令）；至少 5 条评估项（工作量、Wayland 兼容、维护成本、与主题方案对比、故障面）+ 明确 **go / no-go** 判断与理由；桌面真机窗口、置顶、多屏、输入框跟随逐条标「待人工」单列。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1；本轮 `0.3.131` → `0.3.132`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`assets/`、`docs/`（只许新增 `docs/verification/b266.md`）、其它 `tools/` 下的文件；根 `CMakeLists.txt` 只许加末尾一行注释。
- 不启动真窗口、不碰用户桌面；不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`fcitx5-diagnose`、`dpkg -i`、`apt`、`systemctl`，不读写 `~/.config/fcitx5/`。
- 不新增外部依赖（只用 Qt5 Widgets 与标准库）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b266.md` 不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `tools/candwin-proto/`（原型源码 + 独立 `CMakeLists.txt`）、根 `CMakeLists.txt` 末尾一行注释、`VERSION` 第三位 +1（`0.3.132`）。
- `docs/verification/b266.md`，五节齐全，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（应只含 `VERSION`、`CMakeLists.txt`、`docs/verification/b266.md`、`tools/candwin-proto/*`）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）与 `./scripts/build.sh --deb` 出包行；
  - `bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=39 pass=39 fail=0`；`dpkg-deb -c build/huixin-ime_<新版本>_amd64.deb | grep -c candwin` 输出 0；
  - `bash scripts/check-delivery.sh origin/main` 原始输出与退出码 0；
  - 原型独立构建末几行：`cmake -S tools/candwin-proto -B <tmp>/candwin-build`（缺系统 Qt5 时加 `-DCMAKE_PREFIX_PATH=$HOME/.local/opt/huixin-deps/usr`）+ `cmake --build <tmp>/candwin-build`；`QT_QPA_PLATFORM=offscreen <tmp>/candwin-build/candwin-proto --self-check` 的完整 stdout（含 3 次选择日志行）与退出码 0；
  - 主线零变化：`while read -r k; do printf "%s\t%s\n" "$k" "$(./build/huixin-probe --keys "$k" | md5sum | cut -d" " -f1)"; done < tests/smoke/keys.txt | md5sum` 的 `block_md5`（与 `origin/main` 构建产物逐字节一致，值以实测为准）；`./build/huixin-session-probe --cases tests/session/cases.tsv` 末行（fail 数不得比基线多）；`git diff origin/main -- src/ data/` 无输出；
  - `git diff --check` 无输出。
- `## 4. 结论` 逐条核对上面 1–5 与本节交付物；5 条评估项 + go/no-go 结论正文也写在 `docs/verification/b266.md` 里。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 2 次（`./scripts/build.sh` 与 `--deb` 各算一次；原型独立 cmake 构建不计）。**第 10 分钟前先建 `docs/verification/b266.md` 骨架**（五节标题 + 口径写满），再动 `tools/candwin-proto/`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
