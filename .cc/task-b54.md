# 任务：跨进程写盘合并——外部删除不被刷盘复活（task-b54，Closes #402）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

命令行 `learn drop` / `learn undo` 是独立进程：读盘、改一条、立即整表写盘。输入法进程内存里
还是旧表，下一次节流刷盘把整表序列化写回，命令行的修改就被覆盖——用户删掉学错的词，
几十个字之后它又回来了。本单只给 `weights.tsv` 的写盘加「写前与盘上正文合并」，
不改候选、不改解码、不动撤销栈文件。

## 已核实事实

- 刷盘是整表序列化：`writeNow()`（`src/global_learner.cpp:1593`）在锁内取
  `snapshotLocked()`（`:1327`）与 `journalLocked()`，出锁后 `writeJournal()` → `writeFile()`。
- 后台线程同样：`run()`（`:1300`）等 `dirty_`，`dirty_ = false; writing_ = true;`，
  锁外 `text = snapshotLocked()` → `writeJournal()` → `writeFile()`。
- 落盘本身无并发保护：`writeFileAt()`（`:1558`）写 `target + ".tmp"` 再 `rename`，
  不读盘、不比时间戳、不拿文件锁。
- 读盘只有一处：`reload()`（`:1154`），逐行 `splitTabs` 解析成 `loaded` / `loadedSuppress`，
  末尾在锁内整体换掉：`entries_ = std::move(loaded);`（`:1248`）`suppress_ = ...;`
  `history_ = std::move(journal);`（`:1251`）`rebuildIndexLocked();`。
- 解析循环在 `reload()` 里（`:1162`–`:1244`），`load(std::string_view)`（`:435`）里另有一份
  相近的循环（合并语义不同：同键取大、`source` 强来源优先），两份都以
  `kColumns=8` / `kColumnsWithPicks=9`（`:26`、`:27`）判列数。
- 节流：`noteCommit()`（`:269`）累计到 `kFlushCommits=50`（`:23`）才 `requestWriteLocked()`；
  `flush()`（`:341`）置脏并等写完；`undo()` / `dropEntry()` 等这一次写完再返回。
- 抑制条目与正向条目写在同一个 `weights.tsv`（`source` 列 `suppress`，`kSuppressSource`，
  `src/global_learner.h`），序列化顺序由 `snapshotLocked()` 决定：两张表分别按
  `pattern`、`target` 升序，正向在前、抑制在后。
- 命令行 `learnDrop`（`tools/settings.cpp:921`）每调一次都是新 `GlobalLearner`：构造即读盘，
  `undo()` 立即写盘，析构前不再改表。
- 当前 `origin/main` 的 `VERSION` 是 `0.2.36`（PR #401 合入后），本单只动第三位。
- 撤销栈文件 `undo.tsv` 的并发问题**不在本单**，留给下一单；本单不许改它的格式与写盘时机。

## 要做

1. `src/global_learner.{h,cpp}`：加「上次与盘同步的正文」成员
   `std::string syncedDisk_;`（由 `mutex_` 保护），含义是**上一次成功读或写的
   `weights.tsv` 正文**（不含 `# huixin-weights v1` 头行，与 `snapshotLocked()` 同口径）。
   在下列位置更新它：`reload()` 读盘成功后、`load()` 合并写盘成功后、以及
   `writeFile()` 写盘成功后（写成功才更新）。
2. 抽出单行解析：把「一行 → `Entry`，列数不对或数字解析失败就记坏行」抽成私有辅助
   （如 `bool parseRowLocked(const std::string &line, Entry &entry) const`），
   `reload()`、`load()` 与第 3 步的合并共用这一份，**不许再写第三份解析**。
   列的语义、`stripKeySeparators` 归一、`entry.w <= 0.0` 判坏行全部照旧。
3. 写盘前合并：新增私有 `std::string mergeWithDiskLocked(const std::string &local) const`，
   产出真正要写的正文。调用点在 `writeNow()` 与 `run()` 里，取到 `text` 之后、写文件之前：
   - 读盘上 `path_` 的现有正文 `disk`（不存在当空）；`disk == syncedDisk_` 时**原样返回
     `local`**，不做任何解析（无外部改动零开销、字节与今天完全一致）。
   - 否则按行键 `key = stripKeySeparators(pattern) + "\t" + target` 做三方合并：
     `base = syncedDisk_`、`local`、`disk` 三张 `key → 行` 表。
     某个键：`local[key] != base[key]`（含「本地删掉、base 里有」）→ 取 local；
     相等 → 取 disk（含「盘上删掉、本地没动」→ 不写回）。
   - 只在一侧出现的键照常规：base 没有、local 有 → 写 local；base 没有、disk 有 → 写 disk。
   - 输出顺序与 `snapshotLocked()` 完全一致（正向表在前、抑制在后，各按 `pattern`、`target`
     升序，只用 `%.4f` 那一套写法——直接复用 `snapshotLocked()` 的序列化，不要另拼字符串）。
   - 解析失败的行（坏行）在合并结果末尾原样保留，不许因为本进程解析不了就丢掉外部写入。
   - 合并只改「这次要写的正文」，**不改内存里的 `entries_` / `suppress_`**，
     不 `requestWriteLocked()`、不置 `dirty_`、不加压栈。
4. 合并结果写盘成功后照旧更新 `syncedDisk_`；`writeFileAt()` 失败时（返回 false）
   `syncedDisk_` 保持不变，下一次写还会重新合并。
5. 新增探针 `tools/coexist_probe.cpp`（`CMakeLists.txt` 里仿 `huixin-undo-probe`
   的注册方式：`add_executable` + `target_link_libraries(... huixin-core)` +
   `-Wall -Wextra`），用 `LearnConfig{dir=临时根, enabled=true}` 与虚拟时钟构造
   两个同目录实例，逐条打印 `name=... ok=1`，末行 `total=N pass=N fail=0`。至少覆盖：
   - `add_both`：A 学 `cs→测试`、`flush()`；B（新实例，读到 A 的盘）学 `nihao→你好`、
     `flush()`；A 再 `flush()` 后两条都在（外部新增不丢）。
   - `external_delete`：B `dropEntry("cs","测试",false)`；A 再 `flush()`；
     `find("cs","测试")` 为空、`find("nihao","你好")` 仍在（外部删除不复活）。
   - `external_suppress`：B `unlearn("guo","国")` 造抑制；A 学别的键后 `flush()`；
     `suppression("guo","国")` 仍 ≈0.30。
   - `local_wins`：A、B 都改同一个键（A 本地 `noteSelection` 加增量、B 先删再学），
     A 后 `flush()`；盘上该键等于 A 本地那一行（本地改动胜）。
   - `no_drift`：全程只有一个实例、无外部改动时，连续两次 `flush()`
     中间不改表，`weights.tsv` 的 `sha256sum` 前后相同。
6. `VERSION` 第三位 +1（`0.2.36` → `0.2.37`），只动第三位。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/global_learner.{h,cpp}`、`tools/coexist_probe.cpp`、`CMakeLists.txt`、
  `VERSION`、`docs/verification/b54.md`。
- 不碰 `src/huixin.cpp`、`tools/settings.cpp`、`data/`、`assets/`。
- 不改 `undo.tsv` 的格式、写盘时机与 `history_` 语义（撤销栈的并发是下一单）。
- 不改 `weights.tsv` 的列、列序、`source` 取值与 `# huixin-weights v1` 头行；
  不改 `learn list/drop/undo/stats/doctor/explain/export/import/reset/prune` 的任何输出与退出码。
- 合并逻辑里不许文件锁、不许 `flock`、不许引入新依赖；只允许标准的 `std::filesystem` 读盘。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/global_learner.{h,cpp}` 的 `syncedDisk_`、单行解析、`mergeWithDiskLocked()` 与两处调用点。
- `tools/coexist_probe.cpp` 与 `CMakeLists.txt` 的构建目标。
- `docs/verification/b54.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-coexist-probe` 的完整输出，末行 `total=`；
  - 真实跨进程：临时数据根下先学一条，`./build/huixin-settings learn drop` 删掉，
    再用一个只链 `build/libhuixin-core.a` 的一次性夹具（不进仓库）在同一目录 `flush()`
    后 `cat weights.tsv` 的原始输出，证明那条没有回来；
  - 同一夹具输出前后 `weights.tsv` 的 `sha256sum`（无外部改动那一步必须相同）；
  - `./build/huixin-undo-probe` 末行 `total=16 pass=16 fail=0`；
  - `./build/huixin-learn-probe --cases tests/global/cases.tsv | tail -n 1`；
  - `./build/huixin-settings --selftest` 末行 `total=`（不许低于开工值）；
  - `./build/huixin-replay` 的 `commits/top1/top3/mrr/avg_rank/miss` 一行，
    与开工基线逐项相同（权重目录指到主工作区的 `build/m9-weights`）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 的包名一行。
- `## 4. 结论` 逐条核对 #402 的 5 条验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可。**

## 预算

最多 20 轮，构建最多 3 次。第 6 轮前 `syncedDisk_` 与合并函数要能编译；
第 12 轮前 `coexist_probe` 五条全部落地并有原始输出；到预算只交判死说明，不硬撑。
