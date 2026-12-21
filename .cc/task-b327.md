你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/correction.{h,cpp}`（纠错档：libime Qwerty 敲错表 37 条）、`src/core/fuzzy.*`、`src/campaign/`（若存在）`src/core/pinyin_core.*` 的简拼索引与 `简拼(声母)` 生成函数、`src/fcitx5/huixin.cpp` 里 `correction=true` 候选如何并入候选表、`tools/probe.cpp --keys` 的 `correction=`/`rule=` 输出，以及 B326 任务单 `.cc/task-b326.md`。

# 任务：B327 高频打快错纠正（jisu→就是）+ 硬约束「简拼必须一致」防误学习

## 用户原话（要点）

> 「`jiushi` 这个词 就是 但经常打快了，打成 `jisu`，也就是高频打错纠正的词，可以考虑纠正功能，添加到候选词里去，你应该可以正确识别吧，需要那种简拼必须正确的才行，要不然会误学习」

## 口径

1. **内置一批常见打快错**（放 `data/typo-common.tsv`，两列 `错串<TAB>正确词`，随包发），至少含：
   - `jisu → 就是`、`jiushi` 类：`jius→就是`、`jiush→就是`
   - `pingyin → 拼音`、`ziti/zhiti → 字体`、`shurufa → 输入法` 一类常见形近/少打多打字母
   - 每条都要**过简拼一致性校验**（见下）才允许生效
2. **硬约束：简拼必须一致**——把错串 `S` 和正确词 `W` 各取一次「简拼」（声母序列；无拼音词取字面首字母需另定，先只做词典里有拼音的）：
   - 要求 `简拼(S) == 简拼(W)`（例：`jisu` → `js`，`就是` → `js` ✔；`pingyin` → `py`，`拼音` → `py` ✔；`jaing` → `j`? `jiang` `j`? 走 B322 换位规则另算）
   - 不一致 → **拒绝**（不学、不出候选），防止把 `jisu` 学成别的词
   - 学习到的纠正对（B326 的 `typo-fix.tsv`）写入前也走同一校验，不通过就不写
3. **表现**：命中内置/学到的纠正对时，在候选表里加入 `correction=true` 的纠错候选（`rule=typo-common` 或 `typo-learned`），**排在正常候选后、不抢首条**；若原串本身解不出词，纠正候选可提前
   - **注意 `jisu` 本身是合法词「激素」**（用户原话：「激素 jisu 就会打成这个」）：`jisu` 的原本候选（激素等）必须仍然在前，`就是` 只能作为追加的纠错候选排在后面；**绝不能因为内置表就把它顶到首条**——只有走「犹豫 0.5s/多次退格」的延时通道（B325/B326）才允许把它往前挪（且仍按权重比、不强制首条）
   - 因此内置表命中默认是「追加候选、不改首条」；`jius`/`jiush` 这类本身解不出合法词的串，纠正候选才自然排到前
4. **开关**：复用 `FuzzyDelay` 总开关或加 `TypoFix=true` 默认开；配置键写进文档
5. **不干扰**：`jisu` 原本能解出的词照常在前；`jiushi` 正常打不受影响

## 要做的

1. `data/typo-common.tsv` + 加载器 + 校验（简拼一致）+ 候选并入（`correction=true`）+ 探针
2. 探针（扩 `huixin-probe --typo` 或 `fuzzy_probe`）断言：
   - `keys=jisu` → 候选含 `就是`（`correction=true`, `rule=typo-common`），且原本 `jisu` 的合法候选仍在前
   - `keys=pingyin` → 含 `拼音`；`keys=jiushi` → 首条 `就是`（不受影响）
   - 构造一条简拼**不一致**的错串（如 `abc → 就是`）→ 不出现、不写表
   - 学到的纠正对（B326 流程）若简拼不一致 → 拒绝写入
   - 开关关 → 一律不出现
3. 文档 `docs/verification/b327.md`：内置表、校验函数规则、探针输出

## 验收（硬指标，贴原始输出）

- 新探针与 fuzzy/key/session 回归探针全过（贴 total/pass 与关键行）
- `./scripts/build.sh`、`check-deb`（含 `typo-common.tsv` 在包内）、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
