# 任务：智能备用候选集——`↑` 切到「你可能要打的词」（b37，Closes #318）

## 背景

用户要「打字框上方再出现一行可选字」。fcitx5 的 `InputPanel` 只有一个候选列表，
加第二行要自绘窗口（layer-shell/X11），本项目明确不做。用同一行切换做等价体验：

- 平时显示主候选，行为完全不变；
- 条件满足时候选行换成备用集（SmartSet），preedit 末尾标 `·备`；
- 再按 `↑` 或 `↓` 切回主候选；
- 备用集里选中之后与主候选一致：上屏、学习、会话置顶。

本单是第 1 轮，边界收在「展示层 + 按键 + 选中路径」，不动解码与基础打分。

## 已核实事实

- 候选表在 `src/huixin.cpp:776 Engine::updateUI` 建：`panel.reset()`（:780）→
  `CommonCandidateList` → `setPageSize(session->pageSize())`（:814）→ 逐条
  `append<HuixinCandidateWord>` → `setGlobalCursorIndex(0)` → `panel.setCandidateList`（:822）。
  联想分支在 :781–798，`setPageSize(assocWords.size())`。
- `HuixinCandidateWord::select`（`src/huixin.cpp:208`）直接把 `index_` 交给 `commitCandidate`，
  而 `commitCandidate`（:546）取 `session->candidates()[index]` 再
  `session->select(index, text, &complete)`（:575）。**备用集不能只换 list 里的文本**：
  必须带来源标记，否则数字键选到的是主候选那一条。
- `PinyinCore::select` 只有按下标的版本（`src/pinyin_core.h:123`），没有按文本选。
  备用集里主候选没有的词，选中只能整段上屏（`session->clear()` + `commitString`），
  日志 origin 记 `smart`；主候选里已有的词仍走 `session->select`，保留分次选择语义。
- 翻页键只有 `-`/`[`/PageUp 与 `=`/`]`/PageDown（`src/huixin.cpp:1162–1177`），
  走 `toPageable()->prev()/next()`。`grep FcitxKey_Up src/` 为空——`↑`/`↓` 目前完全
  没被引擎处理，本单是第一处。
- `PageableCandidateList` 有 `hasNext()`（`candidatelist.h:164`）、`currentPage()`（:172）。
  「主候选翻过页」用 `currentPage() > 0` 判定；`updateUI` 每次 `panel.reset()`，
  翻页位置要自己记进 `State`，否则重建后判定恒为 0。
- 上下文只读接口已有：`ContextPredict`（`src/session_rank.h:129`）、
  `BigramModel::next(ctx, limit)`（:154）、`SessionTracker::noteContext`（:415）。
- 学习权重已有只读接口：`GlobalLearner::targets(pattern)`（`src/global_learner.h:155`）、
  `promotionLevel(pattern, target)`（:151）、`find(pattern, target)`（:130）。
  按键路径只查内存表，不许读盘。
- `PinyinSession` 接受可注入时钟 `SessionClock`（`src/pinyin_core.h:100`，注释写明
  「probe 注入虚拟时钟」）；引擎自身的 `steady_clock::now()`（`src/huixin.cpp:846`）
  不可注入，所以 3 s / 10 s 空闲判定要做成由调用方传时间的接口，探针不许真睡 10 秒。
- 候选条数不保证 5–9：`candidates()` 按文本去重、上限 20（`src/pinyin_core.h:116`），
  可能少于 5 条。备用集为空时不许硬凑，直接不进备用模式。
- 定时器可用：`instance_->eventLoop().addTimeEvent(clockid_t, usec, accuracy, cb)`
  （`Fcitx5/Utils/fcitx-utils/eventloopinterface.h:144`），10 s 到期退回用它，不开线程。

## 要做

1. 新文件 `src/smartset.h` / `src/smartset.cpp`，加进 `CMakeLists.txt` 的 `huixin-core`
   （不碰 `huixin` 模块源列表）。核心是一个不依赖面板的状态机 `SmartController`：
   输入是主候选、keys、上文、学习器与 bigram 的只读接口、当前时间；
   输出是「是否进备用模式」「备用集词表」「↑/↓ 是否消费」。
2. 备用集构建 `buildSmartSet`：只用内存数据，按来源合并、按文本去重（主候选已有的词不重复收）：
   - 学习过的目标：`targets(keys)` + 会话置顶；
   - 简拼/全拼同键的其它词形（`jie` → 吉安 这类切分变体）；
   - 上下文相关：上文末 1–4 词的条件概率靠前的词，只在与本 keys 兼容时纳入；
   - 同键高频词（词频靠前但主候选没排进来的）。
   排序 `0.4 × 学习 + 0.3 × 上下文 + 0.2 × 词频 + 0.1 × 拼音相似度`，四个系数写成具名常量，
   旁边注释来源与可调范围。
3. 触发与退出：`session` 非空；主候选翻过页或空闲 ≥ 3 s；且备用集至少有一条主候选没有的词。
   空闲 > 10 s 自动退回。时间由调用方传入，状态机内部不取 `now()`。
4. `src/huixin.h` 的 `State` 加备用模式字段（模式开关、备用集缓存、主候选页、上次动作时间）；
   `updateUI` 在备用模式下用备用集建同一份 list，preedit 末尾追加 `·备`；主候选分支原样。
5. `keyEvent` 在组句分支最前面处理 `FcitxKey_Up` / `FcitxKey_Down`：`↑` 主→备（仅备用集非空），
   已在备则无操作；`↓` 备→主；两个键都 `filterAndAccept()`，不许落到应用里，非组句时照常放过。
   任何字母/数字/标点键、空格、回车、鼠标选词、10 s 超时 → 先退出备用模式再走原逻辑。
6. `HuixinCandidateWord` 加 `smart` 标记：备用集选中走 `commitSmartCandidate`（照 :546 的
   日志、弱学习、置顶、联想逻辑，文本取备用集那一条）。
7. 新探针 `tools/smartset_probe.cpp` + `CMakeLists.txt` 目标 `huixin-smartset-probe`，
   用虚拟时间直接驱动 `SmartController`（不建 InputContext、不睡真实时间），断言见交付物。
8. `docs/verification/b37.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不 `git add -A`，只加自己改的文件（避免把未跟踪任务单卷进提交）。
- 不改解码器、`rerank()` 与基础打分权重；备用集只影响展示与选中路径。
- `keyEvent` 里不读文件、不联网、不做大分配；学习表只在启动/设置改动时读。
- 不动用户桌面（不起 fcitx5、不装包、不碰 `~/.config/fcitx5/`）。
- 不做第二行自绘窗口，不改 fcitx5 面板实现。
- 不出现任何代理/IDE 工具名。
- 不改 `VERSION` 第二位；`src/` 有改动就把第三位 +1。

## 交付物

- 备用集、按键切换、选中路径代码（第 1–6 条）。
- `huixin-smartset-probe` 逐行打印（数值按实际）：
  - `smart: keys=jian idle=3500 set=1 size=<n> ok=1`
  - `smart: keys=jian set=1 contains=吉安 ok=1`
  - `smart: keys=jian up=1 back=0 ok=1`
  - `smart: keys=jian timeout=10500 set=0 ok=1`
  - `smart: keys=jian set_empty=1 mode=0 ok=1`
  - `smart: pick=1 learned=1 ok=1`
  - `smart: adaptive size_main=<n> size_smart=<n> forced=0 ok=1`
  - `total=<n> pass=<n> fail=<n>`
- 回归：`punct 75/75`、`smartpunct 93/93`、`session 35/35`、`paging 8/8`、
  `split 8/8`、`config 15/15`；`replay` full top1 ≥ 0.799、holdout ≥ 0.883；
  `./scripts/check-deb.sh` ≥ 30/30。
- `docs/verification/b37.md`：`## 3. 原始输出` 贴上面全部原始行与 `./scripts/build.sh`
  末尾 8 行；`## 4. 结论` 逐条写八条断言的实际数字、回归数字、非组句时 `↑` 是否照常传给应用。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 100 轮，构建最多 4 次。第 60 轮之前 `up=1 back=0`、`timeout=10500`、`set_empty=1`
三条断言必须先打出来（哪怕 fail）；做不到就停下，把卡点写进验收文档，不要留半成品。
