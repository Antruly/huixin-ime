# 任务：retype 目标缺失 99 条归因分桶——只落表与只读查询（b79 第 2 轮）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 1 轮 12:13 起跑，用满 45 分钟墙钟（`scripts/supervisor.sh:94` 的 `timeout 2700`）：
日志 `.cc/logs/cc-task-b79.md-1212130117.log` 里 309 条 assistant 消息，工具调用只有 `Bash`×192，
`Edit` / `Write` 各 0 次；`src/` 零改动，`docs/verification/b79.md` 没建，工作区干净，
supervisor 按「未产出改动」出队（`.cc/failed.txt` 末行）。

根因是单子太大：99 条判因和「落地一处召回改动」塞在同一个 45 分钟窗口里。第 2 轮拆开——
**只交判因表和一个只读词库查询模式，不改 `src/`、不动 `VERSION`**。本轮 `located` 仍是 41，
issue 本轮不关闭（`closes: no`，等下一轮按 §5 的方案落地代码后再关）。

## 已核实事实

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（判因只需跑审计命令，不要另写日志解析器）。
- 汇总基线（本轮实测，退出码 0）：
  ```text
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=13
  retype_unlocated audited=143 located=41 invalid_keys=3 empty_decode=0 target_missing=99 other=0
  ```
- **目标文本不用猜，`retype` 明细里就有**。字段顺序（制表符分隔）：
  `1=retype 2=bucket= 3=before= 4=after= 5=of= 6=keys= 7=text= 8=rank=`，例：
  ```text
  retype	bucket=redo	before=tub	after=tup	of=53	keys=tup	text=图片	rank=-1
  retype_unlocated_line	bucket=redo	before=tub	reason=target_missing	keys=tup
  ```
  99 条 `retype_unlocated_line ... reason=target_missing` 与 `retype` 明细按 `(bucket, before, keys)`
  一对一 join，**99 条全部取得到 `text`，无空值**（本轮已验证）。
- 目标长度分布：1 字 5 条、2 字 83、3 字 8、4 字 2、7 字 1。98 条落在下面两张词库表的覆盖范围内；
  7 字那条是拉丁字母串（`waijian`），词库表不覆盖。
- 桶分布见 `docs/verification/b77.md` §2：`target_missing` 里 `extended=2 typo=12 redo=85`。
- 词库成员查询的现成数据（`src/` 里已有，只读调用，不必碰 libime 的 trie）：
  `PinyinCore::wordIndex()`（`src/pinyin_core.h:116`，值类型 `WordIndex = unordered_map<首字, vector<WordForm>>`，
  `pinyin_core.h:41`，`WordForm{text, pinyin}`）；单字读音表 `PinyinCore::charPinyin()`（`pinyin_core.h:113`）。
  两张表都由 `buildDictionaries()`（`src/pinyin_core.cpp:380`）从 `PinyinDictionary::SystemDict` 的 trie 建，
  只收单字（`:416`）与 2–4 字词（`:439`），5 字以上不入表。
- `tools/probe.cpp` 现在只有 `--keys` / `--cases` 两个模式：`main()` 里 `argc != 3` 直接拒，`usage()`
  在文件末尾，`runKeys(core, arg)` 已经拿得到 `core.charPinyin()` 与 `core.wordIndex()`。
- `VERSION` 在 `origin/main`（`48a5aa8`）是 `0.2.50`。本单只动 `tools/` 与 `docs/`，
  **不要改 `VERSION`**（`version-bump` 只查 `src/`、`data/`、图标 PNG、`CMakeLists.txt`）。

## 要做

1. 给 `tools/probe.cpp` 加**只读**模式 `--dict-lookup <词>[,<词>...]`，一个词一行：
   `word=<词>\tsingle=<0|1>\tforms=<n>\tpinyin=<读法,逗号分隔>`。
   单字查 `core.charPinyin()`；多字取 `core.wordIndex()` 里首字桶中 `form.text == 词` 的条目。
   不改 `--keys` / `--cases` 的输出行与退出码，不新增源文件，不加第三方依赖。
2. 生成 99 行表写进 `docs/verification/b79.md` §2，列：
   `序号 / bucket / before / keys / text / 词长 / 词库成员(是/否) / forms 条数 / 学习表命中(是/否) / 归因桶`。
   归因桶三值，先命中先算：
   - `user_only`：学习表命中（`grep -F -n` 查 `build/m9-weights/learning/weights.tsv` 与
     `~/.local/share/huixin/learning/*.tsv`），依据列写文件名与行号；目录或文件不存在就写「无该文件」。
   - `dict_present`：词库成员=是、候选表（`--keys <keys>`）里没有该词；依据写 `forms` 条数与读法。
   - `outside`：词库与学习表都没有；依据写查过哪几张表。目标含 ASCII 字母/数字的（如 `apk`、`waijian`）
     一律 `outside`，依据写 `non_cjk`，并在 §4 单列计数。
3. 三个桶的计数写进 §2 表头（相加必须等于 99）；挑条目最多且能用通用规则救的桶，在 §5 写
   「拟落地改动」：一句机制 + 改哪一处（文件:函数）+ 点名的 4 条事件
   （`before` / `keys` / `text` / 现在 `--keys <keys>` 的名次）。**只写方案，不改 `src/`。**

## 不许

- 不改 `src/`、`data/`、`tests/`、`VERSION`、`build/m9-weights/`、`.github/`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- **不许在 `/tmp` 写模拟器、自造评测程序或自造计数**：判据只认 `./build/huixin-replay`
  与 `./build/huixin-probe` 的原始输出。第 1 轮的 45 分钟就是这样烧掉的（192 次 Bash、0 次写文件）。
- 只允许用 shell / `awk` 单行循环把 `--dict-lookup` 的真实输出拼进文档，不许另写评测脚本。
- 不许合并行、不许少行：表必须 99 行；某行取不到 `text` 就写进 §4 并计数，不许静默跳过。
- 文档、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- `tools/probe.cpp` 的 `--dict-lookup` 模式（只读，`--keys` / `--cases` 行为不变）。
- `docs/verification/b79.md`，五节：`1 口径` / `2 99 行归因表（含桶计数）` / `3 原始输出` /
  `4 取不到目标与 non_cjk 的条目` / `5 拟落地改动 + 结论`。
  `## 3. 原始输出`（PR 正文自动摘这一节）至少包含：
  - `--retype-audit --retype-unlocated | tail -3` 的三行与退出码；
  - `--dict-lookup` 的一条真实样例输出（≥5 个词）；
  - 三个桶的 `grep -c` 计数，以及 `wc -l` 与 99 对齐；
  - §2 表的生成命令（可复制复跑）；
  - `./build/huixin-probe --keys wrzs` 与 `./build/huixin-probe --cases tests/correction/cases.tsv`
    的汇总行（证明原模式没被改坏）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 5` 的结论逐条回答：表是否 99 行、三桶计数、最大桶是哪个、拟改一处的位置。
- **不改 `VERSION`，不在 `docs/verification/` 之外新增文档。**

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 45 分钟（`scripts/supervisor.sh:94` 的 `timeout 2700`），构建最多 3 次。
硬节奏：**前 10 分钟** `docs/verification/b79.md` 五节骨架 + §1 口径落盘（先有文件，后补内容）；
**前 25 分钟** `--dict-lookup` 编译通过并打出第一条真实输出，桶计数进 §2 表头；
**前 40 分钟** 99 行表填满、§5 方案落盘。到第 40 分钟表还填不满，就把已填行数与卡住的那一类写进 §4
交判死文档，不要继续试。
