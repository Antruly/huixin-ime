# 任务：学习数据可带走——`learn export / import / reset` `Closes #354`

你在仓库 `~/dev/huixin-ime` 里工作。**只做这一件**，不要顺手改别的模块。

## 先读（按顺序，别跳）

1. `src/global_learner.h` 与 `src/global_learner.cpp` 里 `dump()`、`load()`、`clear()`、`path()`、
   `configFromEnv()` 五处——权重文件的列口径与解析规则已经在那儿，照着用。
2. `tools/settings.cpp` 里 `learnList()` / `learnDrop()` / `usage()` / `selftest()` 四处，
   退出码约定写在文件头注释里（0 成功、1 取值或 IO 失败、2 用法错误、4 drop 找不到条目）。

权重文件 `<数据根>/learning/weights.tsv`，列为
`pattern \t target \t w(4 位小数) \t nEff \t sessions \t first \t last \t source \t picks`，
首字符 `#` 的行是注释，`load()` 已经跳过。

## 要做的

### 1. `huixin-settings learn export <文件>`

- 把整份学习数据写进 `<文件>`：先写一行 `# huixin-weights v1`，再写 `dump()` 的原样内容。
  **不要另写一套序列化**，必须是 `dump()` 那一份（含抑制表行），否则导回去会丢抑制。
- 覆盖已存在的文件要允许，但先写 `<文件>.tmp` 再 rename，不能留半截文件。
- 成功 stdout：`entries=<n> file=<绝对路径>`；`entries` 只数**数据行**，不算头行。
- 路径写不进去（父目录不存在也不自建、无权限）→ 退出码 1，stderr 说明原因。

### 2. `huixin-settings learn import <文件>`

- 读入 `<文件>`：必须有头行 `# huixin-weights v1`，否则退出码 2，**盘上一个字节都不许改**。
- 按 `(pattern, target)` 合并进现有数据（现有数据要先 `load()` 一份，别直接覆盖）：
  - 新键 → 插入；
  - 同键 → `w` 取较大值、`nEff`/`sessions`/`picks` 取较大值、`first` 取更早、`last` 取更晚、
    `source` 保留现有条目那条（本机记录优先，不被导入覆盖）。
- 落盘仍走现有的 `writeFile()` 原子写（`.tmp` + rename）。
- stdout：`added=<n> merged=<n> bad=<n>`，其中 `bad` 是列数不对 / `w` 非正 / `stod` 抛异常的跳过行数。
- 文件不存在 → 退出码 1。`bad == 0` 且没有新增也没有合并（空文件）→ 仍算成功，退出码 0，
  打 `added=0 merged=0 bad=0`，不要「看起来失败」。

### 3. `huixin-settings learn reset [--yes]`

- 不带 `--yes`：拒绝执行，退出码 2，stderr 提示会删掉多少条（先 `listEntries().size()` 报数），
  **不删任何东西**。
- 带 `--yes`：调 `GlobalLearner::clear()`，stdout 打 `removed=<n>`（n 取 `clear()` 的返回值）。
- 只删 `weights.tsv`，`learning/` 目录与 `typos.tsv` 都不许碰（`clear()` 的注释已经写了这条，别绕过它）。

### 4. `huixin-settings --selftest` 补用例

- 现有自检会打 `total=<n> pass=<n> fail=<n>`，`scripts/check-deb.sh` 靠它。新加 **≥8 条**用例，至少覆盖：
  - export 出来的文件头行是 `# huixin-weights v1`；
  - export → reset --yes → import 之后，两次 `learn export` 的**字节数相同**（用同一个临时目录，
    且中间不插学习动作）；
  - import 缺头行 → 退出码 2，且路径上 `weights.tsv` 的 sha256 前后一致；
  - import 有 1 行坏数据（`w=abc`）→ `bad=1`，其余行仍然进表；
  - reset 不带 `--yes` → 退出码 2 且条数不变；
  - reset 带 `--yes` → `removed` 等于 reset 前的条数。
- 自检必须自己在 `mkdtemp` 出来的目录里跑，不许读写用户真实的 `~/.local/share/huixin`。

### 5. 文档

- `docs/verification/b45.md`：上面每条断言的**原始输出**（命令 + stdout，不要改写、不要总结），
  外加 `./build/check-deb` 或 `scripts/check-deb.sh` 的 `total=` 行、`VERSION` 前后两行。
- `docs/` 里已有的用户文档若列了 `learn` 子命令（`grep -rn "learn list" docs/`），把 export/import/reset 补进去。

## 验收（硬指标，缺一条就算没过）

1. `./scripts/build.sh` 通过，零警告新增（有 `-Werror` 就零警告）。
2. `huixin-settings --selftest` → `fail=0`，且 `total` 比改动前**至少多 8**（改前先跑一遍记下数字）。
3. 冷启动 roundtrip：造 3 条权重 → `learn export /tmp/a.tsv` → `learn reset --yes` →
   `learn list` 为空 → `learn import /tmp/a.tsv` → `learn export /tmp/b.tsv` →
   `diff /tmp/a.tsv /tmp/b.tsv` **无差异**（时间戳、`w` 都得原样回来）。
4. 坏文件：`printf '# nope\nxx\tyy\t0.5\n' > /tmp/bad.tsv` → `learn import /tmp/bad.tsv` 退出码 2，
   且 `sha256sum` 前后一致。
5. `learn reset` 不带 `--yes` 退出码 2、`learn list` 条数不变。
6. 改过 `src/` 或 `tools/` 就 `VERSION` 第三位 +1（以 `origin/main` 当前值为基数，
   **开工时先 `git show origin/main:VERSION` 看一眼**，不要照抄任何写在文档里的数字）。
7. 没有无关改动：`git diff --stat` 里只有 `src/global_learner.*`（若需要）、`tools/settings.cpp`、
   `docs/verification/b45.md`、需要的用户文档、`VERSION`。

## 节奏（45 分钟窗口，别用来做分析）

- 第 1–5 轮：先建 `docs/verification/b45.md` 骨架（把上面 6 条抄成待填小节），再动手改代码。
- 第 15 轮前必须已经改过 `tools/settings.cpp` 并有第一次 `./scripts/build.sh` 的编译结果。
- 第 30 轮前 selftest 必须跑出 `fail=0`。
- 剩余轮次只补文档里的原始输出。

## 禁止

- 不许跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`——会打断用户正在用的输入法。
- 不许在仓库外写一次性脚本（`/tmp/*.py` 之类）去「分析」；要验证就写进 `--selftest` 用例或用
  `./build/huixin-settings` / `huixin-replay` 直接跑，把原始输出贴进 `docs/verification/b45.md`。
- 不许自造数据当验收（编一个「导入 500 条 top1 涨 3%」这种数字）。要数字就从真实命令的输出里抄。
- 不许 `git push -f`、不许动 `main`、不许改 `~/.config/fcitx5/`、不许碰 `.cc/queue.txt`。
- 不许在代码、注释、提交信息、文档里出现任何 AI / 代理 / IDE 助手名字。
