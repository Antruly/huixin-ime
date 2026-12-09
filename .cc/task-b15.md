你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B9.md`、`src/pinyin_core.cpp` 里 assoc 相关段（搜 `assoc`）。

# 任务：B15 联想的两处体验问题

## 问题（用户实测）

1. 上屏「你好」之后，联想候选里又出现「你好」——把刚打的词原样重复推一遍，没用
2. 候选上的「联想」标记和候选文字混在一起，看着像「联想你好」是一整个词

## 改法

1. **去重**：联想候选生成时，过滤掉文本等于「刚上屏文本」与「最近 1 次上屏文本」的词；
   也过滤掉等于当前联想上下文的词（`ctx`）
2. **标记**：`badge` 从「联想」改成 `↳`（单个符号），并且**只在候选序号位置显示**，
   不并入候选文本；如果 fcitx5 的 custom label 会把 badge 和文字连在一起，就把 badge 置空、
   改为在 preedit 末尾显示 `↳联想` 提示
3. 联想候选**最多 3 条**（原来 5 条），宁可少也不要重复

## 验收

- `huixin-assoc-probe` 追加三条：
  - `nodup: ctx=你好 count=<n> self=<n>`，其中 `self` 必须为 0（候选里不含「你好」）
  - `marker: first=<text> label=<label>`，断言 `label` 以候选序号开头（如 `1`、`3`）
  - `limit: count=<n>`，断言 ≤3
- **候选序号必须始终可见**：`badge` 不许覆盖序号，只能拼在序号后面
  - 联想：`1↳`
  - 双轨置顶：`1●` / `2●`
  - 模糊音：`1模`
  - 短语：`1短`
  - 没有标记时就是 `1`、`2`、`3`
  - `huixin-session-probe` 加一条 `label: index=<n> label=<s> digits=<0|1>`，断言 `digits=1`
- `huixin-replay` 与 `docs/verification/m9d.md` 逐项相同
- `check-deb` 25/25
- `docs/verification/b15.md` 贴原始输出

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO
- `VERSION` 第三位 +1
