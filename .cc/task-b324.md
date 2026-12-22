你在仓库 ~/dev/huixin-ime 里工作。先读 `src/fcitx5/huixin.cpp` 里「干净才学」pending 机制、退格作废、`Delete` 降权（B29/B30）、`appendContextTail`、`surroundingText` 的使用（算式 B297 / 金额 B298 都读它）、以及 `src/core/global_learner.*` 三层权重与 `src/core/session_rank.*` 置顶。

# 任务：B324 光标回溯纠正学习——用户把光标移到已上屏的错词上删掉重打，要学「正确词」并撤销错词学习（含简拼）

## 用户原话（要点）

> 「我上屏输入：`打字都大不明白` 很明显，`大`是错了，然后我不管是鼠标移到这个`大`字位置还有左右键移动到大字位置，然后退格`大` 然后打 `这个` 打字更正之后，是不是 局部和贪心 还有应用还有全局都要记住这个词，一个是退格了取消之前的学习，然后是不是还应该纠正且大幅增加正确输出的词的权重，我应该是 `dazi dou dabumb` 这样输出的，也就是说退格的是 `dabumb` 这个字符对应的词，需要纠正学习进去正确词，且 `dbmb` 简拼也要学是不是」

## 场景

用户打 `dazi dou dabumb` → 上屏得到 `打字都大不明白`（`dabumb` 错解成「大不明白」）。用户把光标移到出错的字上（鼠标点击或 ←/→ 移动），退格删掉它，再重打正确内容上屏。期望：

1. **撤销错词的学习**：当初那次选择（`dabumb` → 大不明白）被退格删掉了 → 按既有「干净才学」规则作废；如果它已经写进全局/应用权重，要**回滚掉这次学习**（或按 Delete 降权同效，选一写清）
2. **大力学正确词**：重打上屏的正确词要在**四层同时记住**——上下文贪心（可置顶 `1●`）、应用层、全局层都给大幅加成（按「退格重打」强信号算，步长高于普通选择）
3. **学简拼**：正确词对应的简拼（例：`打不明白`？按真实重打词来；用户举例 `dbmb` → `打不明白` / 或纠正后的词）也要加权（走简拼学习表 B66/B323 的通道）
4. **前提识别**：要靠 `surroundingText` + 光标位置变化识别「光标回移到了刚才 commit 的文本内部、删掉若干字、再在同一位置输入新文本」；找不到 surroundingText 的客户端就退化为「退格删掉已上屏字符后重打」的通用路径（记原文本 → 新文本）

## 要做的

1. 新增「回溯纠正」记录：检测到（a）光标回移（`cursor` 变到已上屏文本内）或（b）直接退格删除已上屏字符，之后在 1 秒连续操作期内重新上屏（含中文词）→ 生成一条纠正记录 `{oldText, newText, keys, 简拼, app, ts}`
2. 处理：
   - 撤销 `oldText` 的那次选择学习（各层权重回退 / 或记一次 Delete 降权）
   - **大权重**写入 `newText`：context（提为首条/置顶）、app、global 三层一起加；同时其简拼（每字声母）也写入简拼学习表
   - 若随后又退格掉 `newText` → 这次纠正学习同样作废（一票否决规则不变）
3. 探针（扩 `unlearn_probe` 或新 case）：
   - 模拟 `dazi dou dabumb` 选「大不明白」→ 光标回移删「大不明白」→ 重打正确词 → 断言：旧词权重较学习前**未增加或被回退**（`old_weight_delta <= 0`）、新词四层均增加（`new_ctx>0, new_app>0, new_global>0`）、新词简拼写入（`jianpin_added=1`）；下次打 `dabumb` 首条是新词
   - 再次退格新词 → 断言 `new_ctx` 回到原值（不学）
   - 回归：`unlearn_probe`、`retop_probe`、`session_probe`、`assemble_probe`、`jianpin_probe`、`xrep_probe` 不回归
4. 文档 `docs/verification/b324.md`：识别条件、四层写入步长、回滚规则、探针输出

## 验收（硬指标，贴原始输出）

- 新探针 case 与回归探针全过（贴 total/pass 与关键断言行）
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径

## 第 2 轮（PR #1364 打回，2026-12-22）

上一轮 `a2c19a6` 本地功能面全过（build.sh rc=0；unlearn 20/20、retop 7/7、session 38/38、assemble 6/6、jianpin 11/11、xrep 7/7、deleted-memory 14/14；deb 与 check-deb 62/62、check-cli-selftest 69/69）。打回原因三条，本轮必须都改掉：

1. **冲突**：分支切自 `424e7ba`，main 之后合入 `0dc9822 feat(b323): 分段单打学整串≤10字+简拼同传 (#1363)`，与 `src/core/global_learner.h`、`src/core/global_learner.cpp`、`src/core/pinyin_core.cpp` 内容冲突。先 `git fetch && git merge --ff-only origin/main` 或在最新 `origin/main` 上重做分支并解冲突；b323 的 `noteAssembly(..., jianpin)` 与简拼同传不能丢，解完跑 `huixin-assemble-probe`（6/6）与 `huixin-jianpin-probe`（11/11）确认。
2. **`core-only` CI 红（ubuntu-24.04）**：job 日志 `b324: main sequence_failed=1 ok=0`、`b324: veto sequence_failed=1 ok=0`、`b324: fallback sequence_failed=1 ok=0`、`total=19 pass=16 fail=3`。本机 26.10（libime 1.1.15）`./scripts/check-core-only.sh` 是 20/20，说明 `tools/unlearn_probe.cpp` 的 B324 场景写死了词库排序：`commitFirst(..., "dazi", "打字")`、`"dou"→"都"`、`"dabumb"→"大不明白"` 与按文本选 `打明白`。改成从运行时 `inputContext.panel.textAt(0)` / 候选表推导目标（同文件 `runEngine()` 已有这条注释），或用跨 libime 版本稳定的串；断言语义不许改弱，改完把 24.04 `core-only` 实际输出贴进 `docs/verification/b324.md`。
3. **VERSION 撞号**：分支 `0.4.54` 与当前 main `0.4.54` 同号（#1363 刚抬过），合进去等于没递增。开工时 `cat VERSION` 现读，第三位 +1（预期 `0.4.55`）。

另：CI 的 `build (ubuntu-22.04)` 在上一轮审查时还停在「编译」步（in_progress），本轮合并前要求 CI 全绿。
