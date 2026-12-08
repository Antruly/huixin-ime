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

### 1. 数据 `src/assoc.{h,cpp}`

```cpp
class AssocTable {
public:
    bool load(const std::string &ngramPath);   // user-ngram.tsv，缺文件即关闭
    std::vector<std::pair<std::string,int>> next(std::string_view ctx, int limit) const;
    void note(std::string_view ctx, std::string_view word);  // 会话内 bigram
};
```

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
