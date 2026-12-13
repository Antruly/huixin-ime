# 任务：简繁全局切换（b102，Closes #629）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节与 `.cc/TEMPLATE.md`。`##` 七节不增减。

## 背景

用户要「一次切到繁体」。仓库现在没有任何简繁转换路径：`git grep -l "简繁\|traditional\|t2s" -- src/ tools/`
为空，`data/` 只有 `emoji.tsv` / `symbols.tsv` / `typos.tsv`。M12 这一项没开工。
本单只做「单字级简→繁 + 一个配置开关 + 一个探针」，不做词组消歧。

## 已核实事实

以下都在 `origin/main = dfad975`（`VERSION` = 0.3.14）的独立 worktree 里核过，`./scripts/build.sh` 通过。

- `src/core/config.h:36-54`：`struct CoreConfig` 现有 17 项（`PageSize` … `FuzzyNasal`，
  `grep -c 'ConfigValue<' src/core/config.h` = 17，含 `SmartSet` / `SmartSetSeconds`），**没有** `Traditional`。
  写法是 `ConfigValue<bool> Xxx{default};`，宿主与探针共用这一份。
- `src/fcitx5/config.h:45` 起是 `FCITX_CONFIGURATION(HuixinConfig, …)`，布尔项用 `ToolTipBool`，
  照 `DualTrack`（`:51-58`）那条抄即可，`:58` 之后是 `RetopSeconds`（`ToolTipInt`），别抄错类型；
  `FCITX_CONFIG_ENUM_NAME` 只给枚举用，本单不需要。
- `tools/config_keys.cpp:44-51` 是键名表，`:102-108` 判断哪些键是布尔，`:148` 起从 `CoreConfig` 取值；
  `tools/settings.cpp:129` 起是 `set` 分支。三处都要加 `Traditional`。
- 上屏调用点共 7 处：`src/fcitx5/huixin.cpp:592, 606, 652, 719, 797, 1585, 1740`
  （`grep -n "commitString(" src/fcitx5/huixin.cpp`）。本单要求全部改走一个包装函数。
- `scripts/check-core-purity.sh` 会扫 `src/core/`：不许出现 fcitx 头文件、`getenv("HOME")`、`/usr/share/`。
- main 上各探针现状（同机、冻结数据根，改完必须逐项相同）：
  `punct 75/75`、`paging 8/8`、`assemble 6/6`、`fuzzy 17/17`、`emoji 9/9`、`phrase 10/10`、
  `actions 31/31`、`assoc 14/14`、`shuangpin 92/92`、`key 22/22`、`money 21/21`、`mixed 14/14`、
  `context 4/4`、`jianpin 11/11`、`xrep 7/7`（`total=… pass=… fail=0`）。
- 走宿主上屏路径的探针另有一组，同样要冻结（本单改的就是这条路径）：
  `session --cases tests/session/cases.tsv` 38/38、`money-key 18/18`、`smartset 13/13`、
  `retop 7/7`、`unlearn 12/12`、`undo 16/16`。

## 要做

1. **core 配置**：`src/core/config.h` 的 `CoreConfig` 加 `ConfigValue<bool> Traditional{false};`，
   位置放 `ShowFullPinyin` 之后、`Punctuation` 之前。
2. **转换实现**：新增 `src/core/traditional.h` / `src/core/traditional.cpp`：
   - `std::string toTraditional(std::string_view text);`
   - 只依赖标准库，UTF-8 按码点走；表在首次调用时从 `data` 同源路径加载（照
     `src/core/emoji_table.cpp` 现有的加载方式与编译期数据目录宏，不要自己发明路径）；
   - 表里查不到的字逐字节原样输出——非汉字（ASCII、数字、标点、emoji）一个字节都不许改；
   - 幂等：繁体字输入后结果不变。
3. **表**：新增 `data/t2s.tsv`，一行 `简<TAB>繁`，只收单字，无表头、无空行、无重复键，
   简繁同形字不要收。按 GB2312 一、二级汉字逐字判定，覆盖简体侧**全部可转单字**，不设常用字子集；
   一简对多繁取最常用那一形，行数与口径写进验收文档。
4. **宿主接线**：`src/fcitx5/config.h` 加 `ToolTipBool Traditional{...}`（跑在 `DualTrack` 后面）；
   `src/fcitx5/huixin.cpp` 加一个私有包装（例如 `std::string commitText(std::string_view) const`），
   **7 处 `commitString(` 全部换成它**；关闭时原字节透传，开启时走 `toTraditional()`。
   钱数大写那条（`:606`）只在开启时也转换，别改它自己的键序列。
5. **CLI**：`tools/config_keys.cpp` 键表 / 布尔判定 / 取值分支，`tools/settings.cpp` 的 `set` 分支都加 `Traditional`。
6. **探针**：新增 `tools/t2s_probe.cpp` → `huixin-t2s-probe`，并在 `CMakeLists.txt` 里照
   `huixin-key-probe` 的写法加 target（只链 core）。

## 不许

- 不执行 `git commit` / `git push` / `gh pr create` / `gh pr merge` / `git switch main`。
- 不做词组级转换、不做繁→简、不做按词消歧；不改学习、排序、召回、标点判定任何路径。
- 不动 `tests/`、`.github/`、`docs/RELEASE-CHECKLIST.md`；文档里不写本机绝对路径。
- 代码、注释、提交信息、文档里不出现任何 AI/代理/IDE 助手名字，也不要把任务编号写进生产代码
  （调试打印一律不许留在 `src/`）。

## 交付物

- `src/core/config.h`、`src/core/traditional.{h,cpp}`、`src/fcitx5/config.h`、`src/fcitx5/huixin.cpp`、
  `tools/config_keys.cpp`、`tools/settings.cpp`、`tools/t2s_probe.cpp`、`CMakeLists.txt`、
  `data/t2s.tsv`、`VERSION`（第三位 +1）。
- `docs/verification/b102.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./build/huixin-t2s-probe` 的整段输出（`total=12 pass=12 fail=0`）；
  - 关闭开关时的对照输出（同一批输入逐字节相同）；
  - `awk -F'\t' 'NF!=2' data/t2s.tsv | wc -l` 与 `cut -f1 data/t2s.tsv | sort | uniq -d | wc -l` 都是 0，
    并给出 `wc -l data/t2s.tsv` 的行数；
  - 21 个既有探针的 `total=` 行（上面 15 个功能探针 + 6 个上屏/会话探针逐项相同；session 用 `--cases tests/session/cases.tsv`）；
  - `./scripts/check-core-purity.sh; echo exit=$?` 与 `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对验收点；`## 5. 口径与限制` 写清「单字级、一简对多繁取首选、不做词组消歧」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 200 轮，构建最多 6 次。

**第 3 次 Bash 之前先建 `docs/verification/b102.md` 骨架**（节标题 + 口径写满），**第 8 次 Bash 之前必须改过 `src/`**。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须是真实输出；没跑出来的不许写进去。
生成 `data/t2s.tsv` 不要写仓库外的一次性脚本跑满整窗，先落 300 行把探针跑绿，再补到全部可转单字。
