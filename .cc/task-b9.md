你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B9.md`。

# 任务：B9 联想（下一词）

一单一件事：**上屏之后，按上文给几条下一词**；不要动拼音候选的排序。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。
- **不许 git commit / push / 开 PR / 合 PR**。
- `keyEvent` 里不许文件 IO；联想表在启动时加载，查询只走内存。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须把 `VERSION` 第三位 +1。

## 实现要点

### 1. 数据：复用 `BigramModel`，不另建读盘的表

`src/session_rank.h` 里的 `BigramModel` 已经加载 `~/.local/share/huixin/learning/ngram.tsv`
（`huixin-import` 从 `user-ngram.tsv` 生成的产物，3 列 unigram 前文 / 4 列 bigram 前文），引擎里已有实例。
**不要新建 `AssocTable` 再读一遍盘**，直接给它加反查：

```cpp
// src/session_rank.h，BigramModel 内
/// 前文 ctx 之后次数 ≥2 的后词，按次数从大到小。
std::vector<std::pair<std::string, std::uint64_t>>
next(std::string_view ctx, std::size_t limit) const;
```

- 运行时只有 `learning/ngram.tsv`，没有 `user-ngram.tsv`；缺文件 / 空表即联想关闭，不报错
- 会话内 bigram（本次上屏历史）在 `State` 里单独攒，不进这张表、不落盘

- 上下文取上屏文本的**最后 1–2 个字**（1 字优先，命中不足再退到 2 字）
- 只保留出现次数 ≥2 的组合；同分按最近使用优先

### 2. 状态

`State` 加 `assocActive`、`assocCtx`。上屏完成后若 `Assoc` 开且有候选，则：
- 不 `panel.reset()`；改为设置一个「空缓冲但有候选」的面板，preedit 为空
- 候选 `badge="联想"`，`assoc=true`，`index` 从 0 开始

### 3. 选择与退出

- 选择：`commitString(词)`，`assocCtx` 更新为该词，重新查一次（链式，最多两跳）
- 任何字母/退格/Esc/空格/失焦：`assocActive=false`，走原有逻辑

### 4. 日志

`source="assoc"`，`pinyin` 字段记上下文，`text` 记上屏词；**不写** learning 信号。

### 5. 探针 `tools/assoc_probe.cpp` → `huixin-assoc-probe`

按 issue 里的固定前缀输出；自带临时 ngram 夹具，不读用户真实数据。

### 6. 文档

`docs/verification/b9.md`（命令 + 原始输出 + `check-deb` 的 `total=` 行）；`docs/PLAN.md` 加一行。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-assoc-probe` 全过，贴原始输出
3. `huixin-replay` 与 `docs/verification/m9d.md` 逐项相同
4. `./scripts/check-deb.sh <deb>` 25/25
5. `VERSION` 第三位已 +1
6. PR 正文含上述原始输出与 `docs/verification/b9.md`
