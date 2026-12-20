# 任务：b287——huixin-probe --keys 非 ASCII 串退 2 不 abort（task-b287，Closes #1254）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-probe --keys` 传非 ASCII 串时直接 abort：`session->type(keys)` 里 libime 的 ASCII 缓冲抛 `std::invalid_argument`，探针没校验也没捕获，进程 rc=134 并打印 `terminate called`。CLI 用法错误应该退 2、stderr 一行说明、stdout 为空，不能崩。

## 已核实事实

- `origin/main` = `ad6c1b7`，`cat VERSION` = `0.4.15`；开工现读，第三位 +1（`0.4.15` → `0.4.16`）。
- 本机实测（`./scripts/build.sh` 产物）：
  - `./build/huixin-probe --keys hello中国` → stderr `terminate called after throwing an instance of 'std::invalid_argument'` / `  what():  ascii only buffer only accept ascii only string`，rc=134，stdout 空。
  - `./build/huixin-probe --keys ''` → rc=0，无输出（空串合法，不要改成报错）。
  - `./build/huixin-probe --selftest` → 末行 `total=13 pass=13 fail=0`，rc=0。
- `tools/probe.cpp` 第 185 行：`if (!keys.empty() && !session->type(keys)) {`（`runKeys()`，第 118 行起），抛异常就在这一句。
- `tools/probe.cpp` 第 523-566 行 `runCliArgs()`：校验 `args.size() == 2` 与 `mode`，第 562-564 行 `opts.mode = mode; opts.arg = args[1]; opts.run = true; return kExitOk;`；`kExitUsage = 2`（第 35 行）。
- `tools/probe.cpp` 第 429 行 `int selftest(std::ostream &out);`，实现第 580 行起；现有 13 条断言，最后一条在 811 行附近（`--version --json 输出裸版本号单行 JSON 且不建目录`），汇总行在第 821 行。断言样式参考第 672-684 行「未知模式退 2」。

## 要做

1. `tools/probe.cpp`：在 `runCliArgs()` 里设置 `opts.arg` 之前（或紧随其后、`return kExitOk` 之前）校验 `--keys` 的串：逐字节检查，出现 `>= 0x80`、`< 0x20` 或 `== 0x7f` 的字节就写 stderr 一行说明（需含 `--keys` 与「ASCII」字样，例如 `--keys 只接受 ASCII 按键串`），`out` 不写任何内容，返回 `kExitUsage`（2）。空串 `--keys ''` 仍走原路径 rc=0。只校验 `mode == "--keys"`，不改 `--segments` / `--cases` / `--dict-lookup` 的行为。
2. `tools/probe.cpp` 的 `selftest()`：按现有样式补两条断言（`total` 从 13 变 15）：
   - `run({"--keys", "hello中国"}, …)` → `code == kExitUsage`、`outText.empty()`、`errText` 含 `ASCII` 且不含 `terminate`；
   - `run({"--keys", std::string("a\x01b", 3)}, …)` → `code == kExitUsage`、`outText.empty()`、`errText` 非空。
3. `VERSION` 第三位 +1（现读后 +1，本轮预期 `0.4.15` → `0.4.16`）。
4. 建 `docs/verification/b287.md`，按交付物给原始输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只改 `tools/probe.cpp`、`VERSION`、`docs/verification/b287.md`；不改 `src/`、`data/`、`CMakeLists.txt`、其它工具与脚本。
- 不启动 `fcitx5`，不碰 `dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`。
- 不新增外部依赖；不捕获后吞掉异常当成功（非法输入必须 rc=2）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；`docs/verification/b287.md` 里不写家目录点目录绝对路径（CI lint 会查），临时目录路径脱敏成 `<tmp>`。

## 交付物

- `--keys` ASCII 校验、selftest 两条新断言、`VERSION` 第三位 +1。
- `docs/verification/b287.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含 `VERSION`、`docs/verification/b287.md`、`tools/probe.cpp`）；
  - `cat VERSION`；
  - `./build/huixin-probe --keys hello中国` 的 stdout 字节数、stderr 全文、`rc=`（必须 2，stderr 无 `terminate`）；
  - `./build/huixin-probe --keys ''` 的 `rc=`（必须 0）；
  - `./build/huixin-probe --keys nihao | head -3` 的原始输出（合法串不受影响）；
  - `./build/huixin-probe --selftest` 末行 `total=15 pass=15 fail=0` 与新增两条 PASS 行；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；
  - `git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–3。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 10 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b287.md` 骨架**（节标题 + 口径写满），再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
