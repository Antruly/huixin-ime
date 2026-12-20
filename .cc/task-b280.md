# 任务：混输英文前缀取长——`hellozhongguo` 首条应为 `hello中国`（b280，Closes #1230）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

0.4.x 阶段验收（`docs/verification/v0.4.x.md` §6）发现 M12 中英混输（b89）遗留一例：
`hellozhongguo` 首条是 `hel咯中国`，期望 `hello中国`。`huixin-mixed-probe` 现有 14 条
没覆盖「纯英文词 + 长拼音后缀」，补用例并修正切分。

## 已核实事实

- `origin/main` 上 `./build/huixin-probe --keys hellozhongguo | head -3` 原始输出：
  `0	hel咯中国	correction=false	rule=mixed	source=hellozhongguo`
  `1	和来咯中国	correction=true	rule=-	source=hellozhongguo`
- `src/core/pinyin_core.cpp:1639` `PinyinSession::mixedSplit()`：
  - 规则 1（`:1661-1677`）最长合法拼音前缀 + 英文后缀；`hellozhongguo` 无合法拼音前缀，不命中。
  - 规则 2（`:1681-1700`）英文前缀 + 拼音后缀，循环写的是
    `for (std::size_t start = kMinSplitEnglish; start + kMinPinyinFragment <= lower.size(); ++start)`，
    **最短英文前缀优先**：`start=3` 时 `head="hel"`、`rest="lozhongguo"`，
    `lo` 被当成合法音节（咯），解码成 `咯中国` 直接 return；
    `start=5` 的 `head="hello"`、`rest="zhongguo"`（中国）永远轮不到。
  - 常量在 `:1144`（`kMinEnglishFragment=2`）、`:1148`（`kMinPinyinFragment=3`）、
    `:1152`（`kMinSplitEnglish=3`）、`:1155`（`kMaxMixedKeys=24`）。
- `tools/mixed_probe.cpp:59-74` 现有 14 条用例；`nihaovim → 你好vim` 走规则 1，
  `vimnihao → vim你好` 走规则 2。修改规则 2 时这两条必须逐字不变：
  `vimni`+`hao`、`vimnih`+`ao` 也都是合法拼音后缀，不能简单改成「最长英文前缀」。
- 逐字节对照基线（改动前在 `origin/main` 上跑，14 条 `keys=… first=…` 行）必须抄进验收文档并保持相同。

## 要做

1. 修 `mixedSplit()` 规则 2 的候选选择：在「英文前缀 + 合法拼音后缀」的多个可行切分里
   选出语义正确的一条，使 `hellozhongguo → hello中国`，同时 `vimnihao → vim你好`、
   `nihaovim → 你好vim`、`hello → hello` 等既有 14 条全部保持原样。
   判据不能只靠「最长/最短英文前缀」，要在任务单验收里写出你采用的选择规则并逐条核。
   候选可参考：解码后的句子质量/整词完整性、英文前缀是否已是完整词形；不得引入仓库外词表或联网。
2. `tools/mixed_probe.cpp` 增加 `{"mixed", "hellozhongguo", "hello中国"}`（放在既有 mixed 用例旁），
   并保留全部既有用例。探针输出行数 14 → 15。
3. 确认 `./build/huixin-probe --keys hellozhongguo` 首条为 `hello中国` 且 `rule=mixed`；
   同串后续候选（和来咯中国 等）顺序允许变化，但既有 14 条混合/纯拼音/让位用例的首条不得变化。
4. 跑全套：`./scripts/build.sh`、`./scripts/build.sh --deb`、`./scripts/check-deb.sh`、
   `./scripts/check-cli-selftest.sh`、`./build/huixin-session-probe --cases tests/session/cases.tsv`；
   把原始末尾输出贴进验收文档。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/mixed_probe.cpp`、`src/core/pinyin_core.cpp` 以外的 `src/` 逻辑；不动 `data/`、`docs/ROADMAP.md` 已合内容。
- 不把 `vimnihao`、`nihaovim`、`pure`、`yield` 任何一条首条改坏；不靠硬编码 `hello`/`hellozhongguo` 特判。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `src/core/pinyin_core.cpp` 规则 2 修正 + `tools/mixed_probe.cpp` 新用例。
- `VERSION` 第三位 +1（开工 `cat VERSION` 现读）。
- `docs/verification/b280.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./build/huixin-mixed-probe` 完整 15 条 + `total=15 pass=15 fail=0`；
  - 改动前/后 14 条逐行 diff（证明既有首条无变化）；
  - `./build/huixin-probe --keys hellozhongguo | head -3`；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=… pass=…` 行；
  - `./scripts/build.sh` 末尾 8 行、`check-deb.sh` / `check-cli-selftest.sh` 的 summary 行。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 3 次。**第 10 分钟前先建 `docs/verification/b280.md` 骨架**（节标题 + 口径写满），
再动 `src/`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
