# 任务：专业词库包（编程 / 医学 / 法律）随包发 + 三个开关（b122，Closes #716）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

M12 还差专业词。现在只有「系统词库 + 用户手写词库」两档，`bibao`、`buluofen`、`bukekangli`
这类串的通用词排在前面，专业词根本不在表里。本单只做一件事：三张专业词表随包发，命中即注入，
默认全关，关时行为与现在逐字节相同。

## 已核实事实

- `origin/main = 275e6c9`，`VERSION = 0.3.30`（开工时自己 `cat VERSION` 现读，第三位 +1）。
- `src/core/user_dict.h:24-57`：`UserDict` 一次读一个文件，`match(keys)` 要求「按键串去 `'` 后与词条
  拼音（去空格）整串相等」，`kMaxMatches = 20`。`parseUserDictLine()`（`user_dict.cpp:80-102`）已能
  校验 `词<TAB>拼音`，拼音只认小写字母与空格。**直接复用它，不要写第二套解析。**
- `src/core/user_dict.cpp:72-77`：`defaultUserDictPath()` = `<数据根>/userdict.txt`。
- `src/core/pinyin_core.cpp:1360-1371`：构造函数按 `dataRoot + "/userdict.txt"` 建 `userdict_`。
- `src/core/pinyin_core.cpp:3369-3391`：用户词条插在短语之前，`badge = "词"`、`candidate.phrase = true`，
  与短语共享 `kMaxPhraseCandidates`（`:308`，值 20）；这一层在重排之后插，不改变拼音候选之间的相对顺序。
- `src/core/config.h:36-55`：`CoreConfig` 现有 18 项 `ConfigValue`，最后一项 `FuzzyNasal`。
  宿主侧 `src/fcitx5/config.h:53` 起是 `FCITX_CONFIGURATION(HuixinConfig, ...)`，每项 `ToolTipBool`
  都从 `kCoreDefaults` 取默认值；`src/fcitx5/config.cpp` 有 core ↔ 宿主的搬运。
- `CMakeLists.txt:434-439`：`data/*.tsv` 装到 `${CMAKE_INSTALL_DATADIR}/huixin`（`typos.tsv`、`emoji.tsv`、
  `symbols.tsv`、`t2s.tsv` 都在这里列着）。`huixin_core` 带 `HUIXIN_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/huixin"`
  （`CMakeLists.txt:93`）。
- 表文件定位照 `src/core/traditional.cpp:147-172` 的三段顺序：`HUIXIN_DATA_DIR` → 相对 `data/` →
  `HUIXIN_SOURCE_DIR/data/`，`is_regular_file` 判存在，找不到返回空串。
- 探针 target 的写法照 `CMakeLists.txt:386-391`（`huixin-t2s-probe`：只链 `huixin_core`，`-Wall -Wextra`）。
- 现有验收基线（本轮实测，`origin/main`）：
  - `./build/huixin-probe --keys bibao` 前 5 条没有「闭包」；
  - `./build/huixin-probe --keys buluofen` 前 10 条没有「布洛芬」；
  - `./build/huixin-probe --keys bukekangli` 前 10 条没有「不可抗力」。
  写完探针先在这三个串上确认「开包前是红」，再验「开包后是绿」。

## 要做

1. 新建三张表（UTF-8、`#` 注释、`词<TAB>拼音`，拼音按字分段、小写、单空格）：
   `data/prof-code.tsv`、`data/prof-med.tsv`、`data/prof-law.tsv`，**每包 ≥40 条**真实词条。
   要求：词不重复、字数为 2–4、拼音段数 = 字数、拼音与词逐字对应（例：`闭包`→`bi bao`、
   `布洛芬`→`bu luo fen`、`不可抗力`→`bu ke kang li`）。表里不许出现用户数据、不许写路径。
2. 新建 `src/core/prof_dict.h` / `prof_dict.cpp`：`ProfDict` 读三张表，头文件给
   `enum class ProfPack { code, med, law }`、`enabled(ProfPack)`、`match(keys, mask)`（按 code→med→law
   顺序合并、同文本只留一条、总量不超过 `UserDict::kMaxMatches`）、`size(ProfPack)`、`badLines()`、
   `defaultProfDictPaths()`。解析走 `parseUserDictLine()`，**不要另写一套**。构造时读盘一次，
   按键路径不碰文件。
3. `src/core/config.h:36-55` 的 `CoreConfig` 加三项：`ProfCode{false}`、`ProfMed{false}`、`ProfLaw{false}`；
   `src/fcitx5/config.h` 的 `FCITX_CONFIGURATION` 加三个 `ToolTipBool`（名字 `ProfCode`/`ProfMed`/`ProfLaw`，
   中文说明写清「专业词库包，默认 false」），`src/fcitx5/config.cpp` 补 core ↔ 宿主搬运。
4. `src/core/pinyin_core.cpp` 组装层：在用户词库之后（`:3391` 之后）、短语之前，按三个开关把命中的
   专业词插入 `whole`，`badge = "专"`、`candidate.phrase = true`，仍受 `kMaxPhraseCandidates` 限制；
   三个开关全关时**一行都不插**（保持现有代码路径不变）。构造时按数据根建 `ProfDict`。
5. `tools/profdict_probe.cpp` + `CMakeLists.txt` 新 target `huixin-profdict-probe`，并加
   `install(TARGETS huixin-profdict-probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})`。断言至少：
   - 解析：三包 `bad=0`，每包 `size >= 40`，全表逐条「字数 = 拼音段数」；
   - 全关：`bibao`/`buluofen`/`bukekangli` 三个串的候选文本清单与不开包时相同（同进程对照）；
   - 单开编程：`bibao` 前 5 含「闭包」，且 `buluofen` 不含「布洛芬」（互不串）；
   - 单开医学：`buluofen` 前 5 含「布洛芬」；
   - 单开法律：`bukekangli` 前 5 含「不可抗力」；
   - 名额：开三包时 `whole` 层条数不超过 20，且第 0–2 名候选文本与全关时相同。
   探针输出格式沿用现有探针：每行 `PASS\t<名字>\t…`，末尾 `total=N pass=N fail=N`，退出码 0/1。
6. `CMakeLists.txt:434-439` 的 `install(FILES ...)` 补三张表到同一目录。
7. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，不抄本单里的 0.3.30 当结果）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不改 `src/core/session_rank.cpp`、`global_learner.cpp`、`correction.cpp`、`pinyin_core.cpp` 里除第 4 条
  之外的任何逻辑；不调排序权重、不改学习链路、不建索引、不加网络/记录行为。
- 不新增仓库外一次性脚本（`/tmp` 下的 python/awk 分析都不算交付），所有数字来自 `./build/*-probe`。
- 不改其它 `data/*.tsv`、不动 `assets/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 三张表只放词与拼音，不写「来源：某词典」之类版权出处；词条自己核对，不要整段抓取现成词表文件。

## 交付物

- `data/prof-code.tsv`、`data/prof-med.tsv`、`data/prof-law.tsv`。
- `src/core/prof_dict.h`、`src/core/prof_dict.cpp`；`src/core/config.h`、`src/core/pinyin_core.cpp`
  的接入；`src/fcitx5/config.h`、`src/fcitx5/config.cpp` 的设置项。
- `tools/profdict_probe.cpp` + `CMakeLists.txt` 的 target 与 install。
- `VERSION`。
- `docs/verification/b122.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-t2s-probe` 之类的既有探针不要动；贴 `./build/huixin-profdict-probe` 全量输出；
  - `./build/huixin-probe --keys bibao | head -6` 开/关两态各一份；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv | tail -3`、
    `./build/huixin-config-probe | tail -3`、`./build/huixin-phrase-probe | tail -3` 的尾部；
  - `./scripts/check-core-purity.sh; echo exit=$?`；
  - `./scripts/build.sh` 末尾 8 行；`./scripts/build.sh --deb` 的最后一行。
- `## 4. 结论` 一节逐条核对验收点（关=零注入、三个开包命中、互不串、名额、既有探针全绿、deb 出包）。
- `## 5. 遗留` 写清没有覆盖到的边界（例如词条语义只做了人工抽查、暂不支持用户自定义包）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 5 次。

**第 3 次 Bash 之前先写出 `docs/verification/b122.md` 骨架**（节标题 + 口径写满），第 8 次 Bash 之前
必须已经改过 `src/`（`prof_dict.h`/`.cpp` 至少落地）。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
