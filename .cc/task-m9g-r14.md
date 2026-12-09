# 任务：深度通道判死入库，代码不进 main（task-m9g 第 14 轮，Refs #183）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。前 13 轮全部作废；本轮**只交文档**，不碰代码。

## 背景

第 13 轮（PR #233，commit `0831654`）已按第 12 轮 B 路线判死：11 条解析类 miss 里 4 条可见救回
（`smde` 16、`duoguimk` 17、`fangjlai` 18、`fabyu` 19），0 条进前 3，full `miss=16 miss_parse=7`
仍高于 #183 的 14 / 5；冻结代码还把 `yig` 段尾的单字槽（`一,以,已,亦`）换成深度句
（`医改,易购,一更,以个`），`tests/session/cases.tsv` 从 30/30 掉到 29/30（`重打置顶-不跨串` FAIL）。
结论：那份代码不进 main。本轮只把判死结论和原始输出入库，#183 的门槛与缺口处置留给人。

## 已核实事实

- `origin/main` = `96ea376`，`VERSION=0.2.0`。
- `0831654` 的 `src/`、`tools/`、`tests/` 与 `6927f49` 逐字节相同
  （`git diff --stat 6927f49 0831654 -- src tools tests` 为空）。
- 审查在独立 worktree 复跑，数字与 #233 正文一致。同一日志、同一 `build/m9-weights`
  （先 `./build/huixin-import --from ~/.local/share/qingjian/learning --to build/m9-weights --replace`）：
  full `commits=2811 top1=0.968 top3=0.995 miss=16 miss_parse=7 deep_rescue=4`；
  holdout `commits=545 top1=0.881 top3=0.963 miss=13 deep_rescue=2`。
- session-probe：main `96ea376` 30/30；`0831654` 29/30（`重打置顶-不跨串` FAIL）。
- `0831654` 的 `docs/verification/m9g.md` 572 行，四节齐全、无「待填」。

## 要做

1. 新建 `docs/verification/m9g.md`，正文取 `0831654` 的那一份。只允许三处改动：
   - 头部「分支基点…代码取 `6927f49`…」一行改为「代码未入库：测量在 `0831654` 上完成，
     仓库里只有本文档」，不再暗示这些改动会进 main；
   - `## 1. 结论` 末尾补一段「本轮处置」：A 路线判死，深度通道代码不进 main；`yig` 段尾回归
     是冻结代码自身行为，不修；#183 的 14 / 5 门槛与 `miss_dict=9` 缺口由人决定；
   - 引用的 `build/m9g-*.tsv` 报表若没有可重生成它的命令，把对应句子改成「临时产物，未入库」。
2. 数字照 `0831654` 的实测写，不许重算、不许凑门槛。要重跑就按 #183 的四条 replay 命令重跑，
   数字变了就写新数字，并在头部注明重跑时间。
3. 只新增 `docs/verification/m9g.md` 一个文件。

## 不许

- 不许从 `6927f49`、`0831654` 或任何任务分支取 `src/`、`tools/`、`tests/`、`CMakeLists.txt`；
  `git checkout 6927f49 -- src tools tests` 一律禁止。`git diff --name-only origin/main` 出现
  这些路径就是没做完。
- 不许改 `VERSION`：本单只加文档，CI 的 version-bump 只对 `src/`、`data/`、`assets/icons/png/`、
  `CMakeLists.txt` 生效。
- 不许写「已达标」「基本达标」；不许改 #183 的门槛数字；不许 `Closes #183`，正文只写 `Refs #183`。
- 不许在仓库外写分析脚本；不许提交 `~/.local/share/qingjian/` 下的原始数据或家目录绝对路径。
- 不许出现代理/IDE 工具名；不许 `git commit`、`git push`、`gh pr create`。

## 交付物

- `docs/verification/m9g.md`，含 `## 1. 结论`（三条理由 + 本轮处置）、`## 2. 原始输出`、
  `## 3. 11 条矩阵`、`## 4. 留给人工`（#183 的两个处置原文保留）。
- PR 正文贴 `git diff --name-only origin/main` 的原始输出，必须只有 `docs/verification/m9g.md`。

## 预算

最多 20 轮，`./scripts/build.sh` 最多 1 次（只为确认 main 原样能过，不为改代码）。
第 10 轮前文档落地；到点没写完就按已有材料收尾，把缺哪节写进 `## 1. 结论`。
