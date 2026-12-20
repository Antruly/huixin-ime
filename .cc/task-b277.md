# 任务：b277——huixin-doctor 增加敲错表体检：条数、坏行与建议（task-b277，Closes #1222）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`huixin-typos`（b275）与 `huixin-import` 的敲错表导入（b276）已经落地，但 `huixin-doctor` 对 `learning/typos.tsv` 只看文件存在性：写了坏行、格式写错了，诊断里没有任何提示，而同节 `weights.tsv` 有「正向条数 / 抑制条数 / 坏行」三行。本单给 doctor 补上敲错表的条数与坏行两行，坏行 >0 时给 warn 与可执行建议；只改 `tools/doctor.h` 与 `tools/doctor_probe.cpp`，不动引擎。

## 已核实事实

- 开工先 `cat VERSION` 现读（`origin/main` 上是 `0.4.5`），**在其基础上第三位 +1**，不要照抄示例号。
- `tools/doctor.h:509` `checkLearning(root, rows)` 是「学习」节的唯一收集点：`:511-529` 遍历 `{"weights.tsv","undo.tsv","ngram.tsv","typos.tsv"}` 只调 `describeFile()` 出一行存在性；`:533-538` `learningDir` 只在 `learning` 已是目录时为真（doctor 只读，不许 `create_directories`）；`:542-552` 是 `weights.tsv` 读不了的分支；`:573-577` 出「正向条数 / 抑制条数 / 坏行」三行；`:587-591` 是没打开时的三行。行结构 `Row{section, status, item, value}`。
- 敲错表解析口径（与 `tools/typos.cpp:20-70` 与 `src/core/correction.cpp:104-121` 的 `parseTypoLine()` 一致）：每行去行尾 `\r` 与空格；空行与 `#` 开头跳过；按第一个 `\t` 拆两列；两列都只收**非空 `a–z`**；不合法行进坏行计数。`learning/typos.tsv` 行格式就是 `from<TAB>to` 两列（b275/b276 产出，无第三列）；历史手工表可能带第三列次数，按第一个 `\t` 拆两列后 `to` 里含 `\t` 即不合法——与引擎一致即可，不要自创宽松口径。
- 用户敲错表默认路径：`platform::dataDir() + "/learning/typos.tsv"`（`src/core/correction.h:122` `defaultUserTyposPath()`）。系统表随包在 `/usr/share/huixin`，本单不读它、不做「覆盖系统条目」统计。
- 建议生成：`tools/doctor.h:699` `adviceFor(row, root)` 只对非 Ok 行生成建议（`buildAdvice`，`:867-878`）；`:789-793` 已有 `row.item == "ngram.tsv" || row.item == "typos.tsv"` 的「可选文件，不用管」文案。新增行必须有自己的 `adviceFor` 分支，且不要改掉这行旧文案。
- 探针：`tools/doctor_probe.cpp` 夹具在 `build/doctor-probe-{empty,full,bad,dir,perm,crash}`（`:880-900` 建），`writeWeights()` 在 `:217-248` 造 3 条正向 + 1 条抑制；空根断言在 `:937-975`，坏行断言在 `:980-1006`。当前 `./build/huixin-doctor-probe | tail -1` 在 `origin/main` 上是 `total=129 pass=129 fail=0`，新增断言后数字要相应变大并写进文档。
- 空根现有断言 `空根建议行数等于 warn+fail`（`:963-967`）：新增两行在缺文件时必须是 Ok、且**不产生建议**，否则该断言红。空根还断言读后没新建任何文件（`:955-958`），新代码绝不能建目录或写文件。

## 要做

1. `tools/doctor.h` 的 `checkLearning()` 在「学习」节里、现有四行存在性与三行条数之后，加两行：
   - `敲错条数`：读 `learning/typos.tsv`，按上面口径统计合法条目数；文件不存在（或 `learningDir` 为假）时 `Status::Ok`、值 `0`，不建目录不写盘；打开失败（`access(R_OK) != 0` 或读流失败）时 `Status::Warn`，值写 `0（敲错表读不了）`。
   - `敲错坏行`：坏行数；0 为 `Status::Ok`，>0 为 `Status::Warn` 并写数字；读不了时 `Status::Warn`、值 `未统计（敲错表读不了）`。
   - 两行的 `section` 都是 `"学习"`，`item` 必须恰好是上面两个词（探针按这个词找行）。
2. `tools/doctor.h` 的 `adviceFor()` 增加分支：
   - `row.item == "敲错坏行"` 且 warn：给一句可执行做法，必须包含 `huixin-typos list`（如「敲错表有坏行被跳过：先备份 `learning/typos.tsv`，再用 `huixin-typos list` 看坏行数、用 `huixin-typos add <from> <to>` 重加正确条目」），且**不要**命中旧的「可选文件，不用管」文案；
   - `敲错条数` 读不了时也要能落到一句权限类建议（可复用「读不了」判断分支，确认不会落到兜底文案）。
   - `buildAdvice` 的「建议行数等于 warn+fail」不变式必须继续成立（两行都 Ok 时不生成建议）。
3. `tools/doctor_probe.cpp` 新增夹具与断言（沿用现有 `check()` 风格，计入 `total`/末行）：
   - 空根：`学习/敲错条数` 为 `ok` 且值含 `0`，`学习/敲错坏行` 为 `ok` 且值含 `0`；原有「建议行数等于 warn+fail」和「读后没新建文件」仍过；
   - 新夹具（如 `build/doctor-probe-typos`）：`learning/typos.tsv` 写 `# 注释`、`xi\txu`、`nihoa\tnihao`、一行坏行 `BADLINE`（无 `\t`），断言 `敲错条数` 值含 `2` 且不含 `3`/`4`、`敲错坏行` 值为 warn 且含 `1`，TSV 里 `建议/学习/敲错坏行` 含 `huixin-typos list`，且该夹具读前读后 SHA-256 不变；
   - 权限夹具（复用 `perm`）：`learning/typos.tsv` 也 `chmod 000`，断言 `敲错条数` 为 warn 且含「读不了」，不崩（退出码仍 0 或 3）；若夹具读位没生效按现有 `access()` 兜底提前返回 3。
   - 新增/修改断言总数写进文档，末行 `total=<N> pass=<N> fail=0`。
4. 端到端（写进验收文档）：在 `build/` 下造临时根跑 `./build/huixin-doctor --dir <夹具> --tsv` 与 `--dir <夹具> --json`，贴出含 `学习/敲错条数`、`学习/敲错坏行`、`建议/学习/敲错坏行` 的原始行；空根与坏表两份都要有。
5. 回归：`./scripts/build.sh`、`./scripts/build.sh --deb`、`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb | tail -1`、`bash scripts/check-cli-selftest.sh | tail -1`、`./build/huixin-doctor-probe | tail -1`、`./build/huixin-probe --selftest | tail -1`、`git diff --check` 无输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`tools/typos.cpp`、`tools/import*`、`tools/sync.cpp`；不改 `tools/doctor.h` 里既有的四行存在性与「正向条数 / 抑制条数 / 坏行」三行的文案与顺序；不改 `describeFile()` 与节顺序（`学习` 节新行放本节点内，建议节仍在最后）。
- doctor 必须保持只读：除探针在 `build/` 下造夹具外，不许创建目录、写文件。
- 不加外部依赖；文档里不写家目录点目录的绝对路径（CI lint 只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`，其它路径与 `/tmp/hx-*` 写成 `<tmp>` 或相对路径）；不出现代理/IDE 工具名。
- 不碰真机桌面、`~/.config/fcitx5/`；不跑 `fcitx5` / `dpkg` / `apt` / `systemctl`。

## 交付物

- 改 `tools/doctor.h`、`tools/doctor_probe.cpp`、`VERSION`（第三位 +1）。
- `docs/verification/b277.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat` 与 `cat VERSION`；
  - `./build/huixin-doctor-probe | tail -3`（含新增断言与末行 `total=`）；
  - `./build/huixin-doctor --dir <空根夹具> --tsv | grep -E '敲错'`（路径脱敏）；
  - `./build/huixin-doctor --dir <坏表夹具> --tsv` 里 `学习/敲错条数`、`学习/敲错坏行`、`建议/学习/敲错坏行` 三行原样；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 产物路径、`check-deb.sh` 与 `check-cli-selftest.sh` 的末行、`./build/huixin-probe --selftest | tail -1`、`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–5 与验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 12 轮，构建最多 2 次。**第 10 分钟前先建 `docs/verification/b277.md` 骨架**（节标题 + 口径写满），
再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
