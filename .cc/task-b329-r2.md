# 任务：B329-r2 设置中心学习页搜索/筛选/批量修改 + 真实贪心衰减条目

## 背景

上一轮交付（PR #1371，commit `27584bb`）把搜索、筛选、排序、批量改权重、简拼键编辑、重置默认、详情面板都做了，但「贪心衰减」这一块是假数据源：设置中心去读写 `learning/decay.tsv`，而仓库里没有任何代码写这个文件——B328 的 `SessionRanker::decay_` 是进程内存态（`src/core/session_rank.h` 写着「只活进程内存，不落盘」，`docs/verification/b328.md` 也明确记了「不写文件」）。所以「贪心衰减中」筛选在真实机器上永远为空，「立即清除衰减条目 / factor 重置为 1」只改一份自造文件，输入法里的衰减表一条都不动。PR #1371 已打回，未合入 main。

## 已核实事实

- 当前 `origin/main` = `a83b22b`，`VERSION` = 0.4.59。
- 上一轮的 UI 实现在提交 `27584bb` 里（PR #1371 分支保留）：`tools/settings_ui/main.cpp`（1842 增 158 删）、`docs/verification/b329.md`。开局先取回，不要从零重写：
  `git checkout 27584bb -- tools/settings_ui/main.cpp docs/verification/b329.md`
  然后只改衰减这一段，其余功能与断言保持原样。
- 衰减表在引擎内存：`SessionRanker::decay_`（`std::vector<GreedyDecayEntry>`，`src/core/session_rank.h`）；已读接口 `greedyDecayEntries()` / `greedyDecayFactor(word)` / `greedyDecayCount()` 在 `src/core/session_rank.cpp`。
- 插件已有本地 socket：`src/fcitx5/panel_notify.{h,cpp}` 的 `openPanelPickListener` / `acceptPanelPickLine`（`$XDG_CACHE_HOME/huixin/panel-pick.sock`，当前只收一行、不回包）；监听回调在 `src/fcitx5/huixin.cpp`（`acceptPanelPickLine` → `handlePanelPickLine`），已在事件循环里，不在 keyEvent。
- `~/.local/share/huixin/learning/` 实际只有 `weights.tsv` / `app-weights.tsv` / `undo.tsv` / `ngram.tsv`，没有 `decay.tsv`。
- B328 的取舍是衰减态不落盘（隐私），本单不许推翻这条。

## 要做

1. **引擎侧导出与操作真实衰减条目**
   - `SessionRanker` 新增 `removeGreedyDecay(const std::string &word)`（删掉该词条目，返回是否删到）与 `resetGreedyDecayFactor(const std::string &word)`（`time` 模式把 `started` 置为 `now()`，`chars` 模式把 `chars` 置 0，使 factor 回到 1；返回是否命中）。
   - `src/fcitx5/` 在现有本地 socket 上支持请求-应答（只作用于当前会话内存，不写任何学习文件）：
     - `decay list` → 回多行 TSV，每行 `word\tpattern\tweight\tfactor\teffective\tpinned\telapsed\tchars\n`，末尾一行 `end\n`；没有条目就只回 `end\n`。
     - `decay clear <word>` / `decay reset <word>` → 执行后回 `ok\n` 或 `err <原因>\n`。
     - 写回包后关闭连接；插件侧设收发超时，读不完不能卡住输入法。动作对象取当前已聚焦输入上下文的会话（和面板取目标上下文同一路径）。
   - 不许在 `keyEvent` 里做 socket IO；沿用现有事件循环 IO 回调。
2. **设置中心学习页接线**
   - 删掉 `decay.tsv` 的读写（`parseDecayRows` / `decayPath` / 写 `decay.tsv` 的函数），改成连 `panel-pick.sock` 发 `decay list` 取真实条目；factor / 剩余时间用回包里的 `factor`、`elapsed`、`chars` 与配置算。
   - 「贪心衰减中」筛选显示真实条目；「立即清除衰减条目」「衰减 factor 重置为 1」发命令给插件并回读确认；socket 连不上时显示「输入法未运行，读不到会话衰减条目」，不许回退到任何本地文件。
   - 刷新时机：打开学习页、点刷新、筛选/作用域切换后、清除/重置之后。详情面板与表格列同时用这份真实数据。
   - 在页面提示或文档里写清：衰减条目只活在当前输入法会话内存，设置中心是实时查询，关掉输入法/重启会话后清空。
3. **`--selftest` 断言（都要真验证，不许只测自造文件）**
   - 引擎：`removeGreedyDecay` 后 `greedyDecayCount()` 减一；`resetGreedyDecayFactor` 后 `greedyDecayFactor(word) == 1.0`。写进 `huixin-context-probe --decay` 或单独断言，贴原始输出。
   - 设置中心：测试里起一个假 socket 服务（临时 `XDG_CACHE_HOME`）回两条 `decay list` 记录 → 勾「贪心衰减中」后行数 = 2、factor 与剩余列有值；点清除/重置后服务端确实收到 `decay clear <word>` / `decay reset <word>`；socket 不存在时页面显示提示、不崩、不新建或读取 `decay.tsv`。
   - 原有 35 条断言与其余页断言不回归。
4. **验收文档 `docs/verification/b329-r2.md`**
   - 贴 `huixin-settings-ui --selftest`、`huixin-context-probe --decay`、`./scripts/build.sh --deb` + `check-deb.sh`、`check-cli-selftest.sh`、`check-core-only.sh` 的原始输出（带 `total=… pass=…`）。
   - §4 逐条对 issue #1348 的六项：搜索、查询/筛选、修改能力、贪心衰减条目、保存重载与 toast、selftest。

## 不许

- 不许造 `learning/decay.tsv` 或任何无生产方的文件来冒充引擎状态；
- 不许把衰减条目落盘（B328 明确不落盘）；
- 不许在 keyEvent 里做 IO/网络；不许改 `VERSION` 第二位；不许碰用户桌面；不许 git commit/push/开 PR/合 PR；
- 代码、注释、文档里不许出现工具名与家目录点目录绝对路径（写 `~`）。

## 交付物

- `src/core/session_rank.h`、`src/core/session_rank.cpp`
- `src/fcitx5/panel_notify.h`、`src/fcitx5/panel_notify.cpp`、`src/fcitx5/huixin.cpp`
- `tools/settings_ui/main.cpp`（从 `27584bb` 取回后改衰减段）、`tools/context_probe.cpp`（或等价探针）
- `VERSION`：开工时 `cat VERSION` 现读，第三位 +1
- `docs/verification/b329-r2.md`
- 若 selftest 条数变化，同步 `scripts/check-cli-selftest.sh` 里的期望值

## 预算

最多 200 轮，构建最多 8 次。第 3 次 Bash 之前写出 `docs/verification/b329-r2.md` 骨架；第 10 轮前完成引擎接口与 socket 应答；第 25 轮前 UI 接线与 selftest 跑通。到预算没做完就停，把现状写进验收文档。
