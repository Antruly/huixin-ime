# 任务：b282——简拼同键按「词频 / 拼音长度」归一排序（task-b282，Closes #1237，Refs #721）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

简拼候选不许沿用全拼口径打分，同键内按「词频^α / 拼音长度^β」归一，高频双字词要压过专有名词；学过的选择优先于静态词频。现状 `zg` 首条是「中国」、次条才是「这个」，原因是系统词库经 trie 给简拼键的 `prob` 恒为 0，同键顺序退化成字典序 / 解码器原序。本单按 issue #721 的口径修正（Refs #721，交付 issue #1237）（β = 0.3），让 `zg` 首条变「这个」，且不破 `sm` / `sj` 锚点。

## 已核实事实

- `origin/main` = `6086790`（b281 已合），`cat VERSION` = `0.4.9`。开工先现读，第三位 +1（`0.4.9` → `0.4.10`）。
- 当前行为（`origin/main` 构建产物）：

  ```text
  $ ./build/huixin-probe --keys zg | head -6
  0	中国	correction=false	rule=-	source=zg
  1	这个	correction=false	rule=-	source=zg
  2	资格	correction=false	rule=-	source=zg
  3	主管	correction=false	rule=-	source=zg
  4	中共	correction=false	rule=-	source=zg
  5	最高	correction=false	rule=-	source=zg
  ```

  `sm` 前二 `什么 / 生命`，`sj` 前二 `时间 / 世界`（首条必须保持不变，非回归锚）。
- `src/core/smartset.cpp:137-150` `huixin::languageModelFrequency(const libime::PinyinIME&, std::string_view)`：内部 `ime.model()->singleWordScore(word)`，按 `kFrequencyLow=-8.0` / `kFrequencyHigh=-2.0`（`smartset.cpp:29-30`）归一化并 clamp 到 `[0,1]`。`src/fcitx5/huixin.cpp:1098` 与 `tools/smartset_probe.cpp:63` 已用它。
- 同一模型实测 `zg` 相关词的 `singleWordScore`：中国 -2.83885、这个 -3.39767、资格 -4.12005、主管 -4.16355、中共 -4.20608、最高 -4.22684。仅按词频中国仍第一；除以「字母数^0.3」后（这个 .47330 > 中国 .46099 > 资格 .42656 > 主管 .42185 > 中共 .41717 > 最高 .41489）次序才换得动。β 可行区间：`这个 > 中国` 需 β > 0.2438，`这个 > 资格` 需 β < 0.7651，中国仍在前三需 β < 约 0.42；取 β = 0.3。
- `src/core/pinyin_core.cpp:482-495` `sortAbbrevForms()`：`prob` 降序、同 prob 按 `text` 升序；注释（479-481、562-564 行）写明系统词库同键 `prob` 恒为 0，排序实际退化为文本升序。`buildDictionaries` 在 `pinyin_core.cpp:511-570` 把系统词库词形收进 `abbrevIndex_`（只收 2–4 字、音节数与字数一致）。
- `zg` / `sm` / `sj` 的静态候选由解码层给出（`correction=false rule=- source=<键>`），`tools/jianpin_probe.cpp:331-335` 的 `checkStatic` 只记录首条、不预设答案；`checkLearnedFirst(core, "zg", "这个", …)` 走学习通道提位。改动后这些断言仍须通过。
- 基线：`./scripts/build.sh` 通过；`./build/huixin-jianpin-probe` 末行全过；`bash scripts/check-cli-selftest.sh` 40/40；`bash scripts/check-deb.sh build/huixin-ime_0.4.10_amd64.deb` 40/40（版本以开工时现读为准）。

## 要做

1. 在 `src/core/` 里给「简拼键（2–6 个字母、非合法全拼串）下、来自系统词库的非学习候选」加静态打分：`languageModelFrequency(ime, word) / syllableCount^0.3`（字母数 = 该词全拼音节数，按 `abbrevIndex_` 建表时同一读法算，不要按键长算）。同键内按这个分降序排；`prob` 非 0 的学习词形仍排在所有非学习词形之前，学习权重口径不变。
2. 不按具体键串、汉字或词加特判；不用词表外常量。合法全拼串（`zhongguo`、`zhege`、`shihou`、`yinwei` 等）的候选顺序一个字节不变。
3. `./build/huixin-probe --keys zg | head -6` 前六条依次为：`这个`、`中国`、`资格`、`主管`、`中共`、`最高`；`sm` 首条 `什么`、`sj` 首条 `时间` 不变。
4. `tools/jianpin_probe.cpp` 的 selftest 增补断言：`zg` 首条 `这个`、前六条按上面次序、`sm` 首条 `什么`、`sj` 首条 `时间`；既有断言全保留（改后末行全过）。
5. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1，应为 `0.4.9` → `0.4.10`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `src/core/`（可含 `src/core/pinyin_core.cpp`、`pinyin_core.h`、`smartset.*`）、`tools/jianpin_probe.cpp`、`VERSION`、`docs/verification/b282.md`；不改 `src/fcitx5/`、`CMakeLists.txt`、其它工具。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b282.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `src/core/` 的简拼静态归一打分与 `tools/jianpin_probe.cpp` 新断言；`VERSION` 第三位 +1。
- `docs/verification/b282.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b282.md`、`src/core/...`、`tools/jianpin_probe.cpp`）；
  - `cat VERSION` 与 `./build/huixin-probe --keys zg`、`--keys sm`、`--keys sj` 前六行原始输出；
  - `./build/huixin-probe --keys zhongguo | head -3` 与改动前一致（贴改动前后对照）；
  - `./build/huixin-jianpin-probe` 末行全过（并贴新增断言行）；
  - 名次位移清单：改前改后各跑一次 `./scripts/measure.sh --out <tmp>/base.md` / `<tmp>/after.md` 并 `./build/huixin-replay --report-diff` 比对，贴汇总行与发生位移的条目（全拼串的顺序位移必须为 0；简拼键的位移逐条列出并说明符合预期）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`，`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `total=40 pass=40 fail=0`；
  - `bash scripts/check-cli-selftest.sh` 末行 `total=40 pass=40 fail=0`；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 16 轮，构建最多 4 次。**第 10 分钟前先建 `docs/verification/b282.md` 骨架**（节标题 + 口径写满），再改 `src/core/`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
