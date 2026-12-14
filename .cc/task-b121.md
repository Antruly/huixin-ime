# 任务：繁体输出按词转换——t2s 词表 + 最长匹配（b121，Closes #712）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。

## 背景

「繁体输出」现在逐码点查表，一简对多繁的词一律转错：`头发` → `頭發`、`里面` → `裡麵`。
探针还把错的结果写成了期望值（`tools/t2s_probe.cpp:64` `expect("头发仍取發", "头发", "頭發")`）。
本单只做词级转换与词条数据，不碰候选、排序、学习。

## 已核实事实

- `data/t2s.tsv` 共 2301 行，**全部是单字**：`awk -F'\t' 'length($1)>1' data/t2s.tsv` 无输出；
  格式 `简体<TAB>繁体`，`#` 注释。
- 转换入口 `src/core/traditional.cpp:178` `std::string toTraditional(std::string_view text)`；
  `:186-201` 逐码点 `decodeUtf8` → `mapping.find(codePoint)` → 命中就 `appendUtf8`，否则原样拷。
  表的类型写死在 `:17` `using Table = std::unordered_map<std::uint32_t, std::uint32_t>;`
  （键值都是**单个码点**），`:139` `const Table &table()` 用 `loadTable(defaultTraditionalPath())` 装一次，
  `loadTable` 的同文件实现要跟着改，否则多字行读进来还是只取首字。
- 唯一调用点 `src/fcitx5/huixin.cpp:402` `if (!config_.Traditional.value())` 早退，`:405` `toTraditional(text)`；
  关闭时原字节透传，这一条不许改。
- 现有断言 `tools/t2s_probe.cpp:57-72`：`发→發`、`干→幹`、`后→後`、`台→臺`、
  「汉字串」「混合串」、ASCII/数字标点/emoji 透传，以及 `:64` 那条要改的 `头发→頭發`。
- `VERSION` 开工时 `cat VERSION` 现读，第三位 +1（别的单在飞时它已经抬过，不许写死数字）。
- 没有新依赖：只用标准库，`scripts/check-core-purity.sh` 要过。

## 要做

1. `src/core/traditional.cpp`：把表改成「键可以是 1–4 个码点」，`toTraditional()` 改为
   **最长匹配优先**：在每个位置先试 4 码点、3、2，命中词条就整段替换并前进相应码点数；
   都不命中再退回原有单码点查表；仍不命中就原样拷该码点。
   - 词条与单字共用同一个 `mapping`（键用 `std::u32string` 或与现有结构等价的多码点键），
     即 `Table` 的键值都改成多码点形态；单字行读进来就是长度 1 的键，
     这样最长匹配与单字回退走同一次查找，不必维护两张表。`data/t2s.tsv` 的行格式不变
     （`简体<TAB>繁体`，允许左侧 2–4 字）。
   - UTF-8 边界必须用现有的 `decodeUtf8` 走，不许按字节切片。
   - 不做「繁体→简体」、不做异体字归一。
2. `data/t2s.tsv` 增加**至少 30 条**多字词条，只收两类：一简对多繁（`头发→頭髮`、`面条→麵條`、
   `干净→乾淨`、`里面→裡面`、`反复→反覆`、`后台→後臺`）与有固定词形的高频词。
   同一简体词只留一行；不许出现与现有单字冲突的重复键。
3. `tools/t2s_probe.cpp`：
   - 把 `:64` 改成 `expect("头发→頭髮", "头发", "頭髮")`；
   - 新增断言（逐条一行）：`面条→麵條`、`干净→乾淨`、`里面→裡面`、`反复→反覆`、`后台→後臺`、
     `干`→ 单字仍 `幹`、`头发abc。` → `頭髮abc。`、`头发干` → `頭髮幹`（词条与单字混排）、
     四字与三字各一条词条、超长串 `头发头发头发` 全部转对；
   - 加 `--all-chars` 模式：遍历 `data/t2s.tsv` 里所有单字条目，打印 `简<TAB>繁` 一行一条，
     用于「单字基线不回归」的对拍（改前改后 `md5sum` 相同）。
4. `VERSION` 第三位 +1。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/fcitx5/huixin.cpp`（关闭繁体时的透传路径原样保留）、不改候选/排序/学习相关文件、
  不动 `tests/`、`assets/`、`.github/`。
- `t2s.tsv` 里不许删原有单字行，只加多字行；不许改单字行的目标字。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/traditional.cpp`、`data/t2s.tsv`、`tools/t2s_probe.cpp`、`VERSION`。
- `docs/verification/b121.md`，必须含 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./scripts/check-core-purity.sh; echo exit=$?`；
  - `./build/huixin-t2s-probe` 全量输出（`total=/pass=` 行 + 每条断言一行）；
  - 单字基线对拍：改动前 `git stash` 不可用，改为在 `origin/main` 的 detached worktree 里
    跑一次 `--all-chars | md5sum`，与本分支同一命令的 `md5sum` 并排列出，必须相同；
  - `awk -F'\t' 'length($1)>1' data/t2s.tsv | wc -l` 与其中前 10 行原文。
- `## 4. 结论` 逐条核对：最长匹配生效、单字基线 md5 相同、透传项不变、词条数达标、`VERSION` 递增。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。

**前 3 次 Bash 之内先写出 `docs/verification/b121.md` 骨架**（节标题 + 口径写满），再动 `src/`。
第 8 次 Bash 之前 `src/core/traditional.cpp` 必须已有改动，第 15 次之前 `data/t2s.tsv` 的多字条目要落地。
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
