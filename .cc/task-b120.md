# 任务：用户词库 userdict.txt 与 huixin-dict 工具（b120，Closes #710）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。

## 背景

冷启动时用户自己的词（人名、地名、专业词）只能靠「打错—重选」教一遍才出得来，新装第一个月最难用。
本单加一份**用户手写的**词表：整串拼音命中就直接出词，和学习数据（引擎写的 `learning/weights.tsv`）分开。
只做这一件，不改现有排序与学习链路。

## 已核实事实

- `VERSION` = `0.3.28`（开工 `cat VERSION` 现读，第三位 +1 即可）。
- 仓库里目前**没有**任何 `userdict` 实现：`grep -rn userdict src/ tools/` 无输出。
- 短语表是最接近的现成模型：`src/core/phrase_table.h:14` `defaultPhrasesPath()`，类里有
  `refreshIfChanged()` / `changed()` / `match(keys)` / `size()` / `badLines()` / `generation()`；
  每行 `缩写<TAB>整段内容`。
- 短语命中后的插入点在 `src/core/pinyin_core.cpp:3359-3401`：

  ```cpp
  std::vector<Candidate> whole;
  if (phrases_ && !keys_.empty()) {
      const auto texts = phrases_->match(keys_);
      ...
  ```
  末尾 `:3401` `insertWhole(whole);`。`insertWhole` 在 `:4065`，注释写明「整段候选永远在最前」，
  `:4095` 起 `std::vector<Candidate> front = whole;` 前插。**所以整串命中一定落在第 0 名**，
  不需要碰 `place()` / `rerank()` / 名额常量。
- 候选名额上限 `src/core/pinyin_core.cpp:308` `constexpr std::size_t kMaxPhraseCandidates = 20;`。
- 会话拿外部表的现有做法：`src/core/pinyin_core.h:244` `setAbbrevIndex(const AbbrevIndex *)`、
  `:317` `setPhrases(const PhraseTable *, std::uint64_t generation)`；宿主在
  `src/fcitx5/huixin.cpp:273` `session_->setAbbrevIndex(&core->abbrevIndex());`、
  `:294` `phrases_(defaultPhrasesPath())`。探针在 `tools/probe.cpp:72`、`tools/replay.cpp` 构造会话后同样 `setAbbrevIndex`。
- 数据根：`src/core/platform.h:13` `std::string dataDir()`；`PinyinCore` 构造参数 `dataRoot` 非空时优先
  （`src/core/pinyin_core.cpp:1432`），`loadLearnedAbbrev()` 在 `:1451` 就是这么取根的。
- CLI 的退出码与子命令风格照 `tools/settings.cpp`：0 成功、1 IO 失败、2 用法错误、4 找不到条目。
- 逐行判定口径：按键串去掉 `'`（`kKeySeparator`，`src/core/pinyin_core.h` 里已定义）后与条目拼音
  去空格后整串比较。

## 要做

1. 新增 `src/core/user_dict.h` / `user_dict.cpp`，形状照 `PhraseTable` 写最小版：
   - `explicit UserDict(std::string path)`；文件不存在时为空表，`enabled()` 为 false，不报错。
   - 每行 `词<TAB>拼音`；`#` 注释与空行跳过；缺 TAB、词为空、拼音里出现 a-z 与空格外字符的行计 `badLines()` 并跳过。
   - `match(std::string_view keys)`：把 keys 去掉 `'` 后与条目拼音去空格后整串相等则返回该词，按文件顺序，最多 20 条。
   - 只在构造时读盘一次，按键路径不碰文件；重复词（同词同拼音）只保留第一条。
2. `PinyinCore` 持有 `UserDict userdict_`，在构造里用与 `loadLearnedAbbrev()` 同一个根
   （`dataRoot_.empty() ? platform::dataDir() : dataRoot_`）读 `<根>/userdict.txt`，并给出
   `const UserDict &userDict() const`；启动日志打印 `用户词库 <n> 条，坏行 <m>`（0 条就不打）。
3. `PinyinSession` 加 `setUserDict(const UserDict *)`，默认 `nullptr`（不设就当没有）。
   在 `candidates()` 里短语块**之前**把命中词拼进同一个 `whole`：`Candidate.badge = "词"`，
   `source = keys_`，其余字段照短语那条填；同一文本只留第一条；总数仍受 `kMaxPhraseCandidates` 限制。
4. 接线：`src/fcitx5/huixin.cpp`（`setAbbrevIndex` 旁边）、`tools/probe.cpp`、`tools/replay.cpp`
   各加一行 `setUserDict(&core.userDict())`（replay 里用同一个 core 实例；拿不到 core 就跳过，不许改会话接口）。
5. 新增 `tools/dict.cpp` → `huixin-dict` 可执行文件（`CMakeLists.txt` 加 target）：
   `add|list|remove|import|export` 五个子命令，`--path <文件>` 覆盖默认位置，退出码按 `tools/settings.cpp` 的口径，
   `list` 末尾打印 `total=<n> bad=<m>`，`import` 打印 `added=<n> skipped=<m>`。
6. `VERSION` 0.3.28 → 0.3.29。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `docs/` 里除本单验收文档以外的任何文件；不动 `data/`、`assets/`、`tests/`、`.github/`。
- 不碰排序链路：`place()`、`rerank()`、`kMissingKeyPosition`、`abbrevIndex_` 的写入、`learning/` 下任何文件都不许改。
- 按键路径里不做文件 IO（不许在 `type` / `candidates()` 里 stat 或读盘）。
- 不加网络、不加新依赖库；core 里继续只用标准库（`scripts/check-core-purity.sh` 要过）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/user_dict.h`、`src/core/user_dict.cpp`、`src/core/pinyin_core.{h,cpp}`（持有与插入）、
  `src/fcitx5/huixin.cpp`（接线）、`tools/dict.cpp`、`tools/probe.cpp`、`tools/replay.cpp`、`CMakeLists.txt`、`VERSION`。
- `docs/verification/b120.md`，必须含 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./scripts/check-core-purity.sh; echo exit=$?`；
  - 空词库（`XDG_DATA_HOME` 指向空目录）下 `./build/huixin-probe --keys huixin | head -3`；
  - 写入条目后同一命令的输出：先 `mkdir -p <根>/huixin && printf '会心\thui xin\n' > <根>/huixin/userdict.txt`，
    再 `XDG_DATA_HOME=<根> ./build/huixin-probe --keys huixin | head -3` 与
    `XDG_DATA_HOME=<根> ./build/huixin-probe --keys hui\'xin | head -3`；
  - `huixin-dict add|list|remove|import|export` 五个子命令各一份原始输出，含退出码（`echo exit=$?`）；
  - 坏行夹具（缺 TAB、拼音带数字、空词各一行）后 `huixin-dict list` 的 `total=/bad=`；
  - 不打用户词库时 `./build/huixin-replay --mode base --report /tmp/b120-base.tsv | tail -3` 与 26 组探针
    （至少 session / punct / smartpunct / learn / phrase / key）的 `total=/pass=`。
- `## 4. 结论` 逐条核对：整串命中第 0 名、分隔符不敏感、无文件零影响、坏行只计不炸、
  CLI 退出码、`VERSION` 递增。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 4 次。

**前 3 次 Bash 之内先写出 `docs/verification/b120.md` 骨架**（节标题 + 口径写满），再动 `src/`。
第 8 次 Bash 之前 `src/core/user_dict.h` 必须有内容，第 20 次之前 `CMakeLists.txt` 里要有 `huixin-dict` target。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
