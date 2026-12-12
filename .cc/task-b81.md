你在仓库 ~/dev/huixin-ime 里工作。先读 `src/global_learner.{h,cpp}`（b66 的跨表示传权）、`src/session_rank.cpp`（b18 置顶、b66 降权）、`src/pinyin_core.cpp`（b35 简拼补档 `kMaxAbbrevSupplements`、`matchesKeys()`）。

# 任务：B81 实测两个不生效——全拼选的词简拼里没有；重打纠正没顶上去

## 用户实测（装 0.2.50，真实敲键）

### 现象 A：跨表示传权没生效

1. 打 `yigu` 选「一股」→ 成功
2. 打 `ygu`（半全拼）也出「一股」→ 成功
3. **打 `yg`，「一股」根本没出现在候选里**（不是名次靠后，是没有）

预期：`yg` 的候选里要有「一股」，且排在前列（b66 要求「名次上升」，b35 要求「补档进候选表」）。

### 现象 B：重打纠正没有生效

1. 打 `my` → 第一条「密钥」，用户没注意，上屏了「密钥」
2. 回到那个位置退格删掉，重新打 `my` → 选了「没有」
3. **下次再打 `my`，第一条还是「密钥」**

预期：`my` 上「没有」应被顶到第一（这是最典型的退格重打纠正，b18 的置顶机制本该覆盖）。
补充要求：上下文相关时（例如前 4 个词匹配）应优先「没有」——即「前词 → 后词」的短程匹配要参与，而不只是键位权重。

## 定位方向（按顺序查，别猜）

1. **候选表里压根没这个词**：`yg` 的候选来自简拼展开 + b35 补档，若 `一股` 不在 `seen` 里被加入，那么无论权重多高都排不出来。先用 `./build/huixin-probe --keys yg | head -30` 确认「一股」是否在表内。
2. **传权键算错**：「yigu」的首字母串是不是算成了 `yg`？用音节切分验证（`yi`+`gu` → `y`+`g`），不许用「每段取首字符」硬凑；`ygu`（半全拼）也要能映射到 `yg`。
3. **写盘/读盘时机**：b66 的加权是否在 `keyEvent` 后立即对同会话生效，还是只在下次启动生效？会话内必须立即可见。
4. **置顶失效**：`my` 的 retype 是否被判定为「重新起了串」而丢了置顶键？检查 `(keys→target)` 的键是不是用了含上下文/含索引的复合键，导致第二次打 `my` 时命中不到。
5. **上下文匹配**：现有上下文键是否是「上屏末词」，而用户期待「前 4 个词」的短程 bigram——确认 b19 的多词长匹配是否真的接进了这条路径。

## 要做的

1. 修好 A：`yigu` / `ygu` 选「一股」后，`yg` 的候选表里必须有「一股」，且进前 3
2. 修好 B：`my` 退格重打选「没有」后，同会话再打 `my` 第一条必须是「没有」；跨会话（重启）也要保持
3. 上下文：若上文末 1–4 词与 `(没有)` 有匹配，优先级再上调；无匹配时按学习权重
4. 不许把「密钥」删掉，只降位

## 验收（硬指标，逐行贴原始输出）

- `cross: keys=yigu pick=一股 → keys=yg first3=[...] contains=一股 ok=1`
- `cross: keys=ygu  pick=一股 → keys=yg contains=一股 ok=1`（半全拼同样生效）
- `retype: keys=my first=密钥 → bs → my pick=没有 → my first=没有 ok=1`
- `retype: persisted restart=1 keys=my first=没有 ok=1`（重启后仍生效）
- `ctx: prev=我真的 keys=my first=没有 ok=1`（前 4 词上下文）
- `nocontam: keys=my word=密钥 presents=1 ok=1`（原词仍在候选）
- `total=<n> pass=<n> fail=<n>`

另需：replay full top1 ≥ 0.978、holdout ≥ 0.884、miss ≤ 4 不许回退；session 35/35、learn/settings 探针不回归；check-deb ≥ 36/36；`docs/verification/b81.md` 贴原始输出（含 `--keys yg` 的候选前 10 条）。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO；同会话必须立即可见
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
