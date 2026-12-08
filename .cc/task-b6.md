你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B6.md`。

# 任务：B6 表情与符号（v 前缀触发）

一单一件事：**`v` 开头的别名出表情/符号候选**，绝不污染正常拼音。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。
- **不许 git commit / push / 开 PR / 合 PR**。
- `keyEvent` 里不许文件 IO：两个表在引擎构造时加载一次，之后的查询只走内存。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须把 `VERSION` 第三位 +1。

## 实现要点

### 1. 数据

- `data/emoji.tsv`：`别名1,别名2<TAB>emoji<TAB>中文名`；≥200 条，覆盖常见情绪、手势、物品、天气
- `data/symbols.tsv`：`别名<TAB>内容<TAB>说明`；四组别名 `vbd`/`vsx`/`vjt`/`vxh`，每组一行内容用空格分隔的符号串
- CMake `install(FILES ... DESTINATION share/huixin)`

### 2. 查找表 `src/emoji_table.{h,cpp}`

```cpp
class EmojiTable {
public:
    bool load(const std::string &path);      // 缺失/坏行都只是少几条
    bool enabled() const;
    // keys 以 'v' 开头时按别名精确匹配
    std::vector<Candidate> lookup(std::string_view keys, bool symbolsOnly) const;
};
```

- 只在 `keys.size() > 1 && keys[0] == 'v'` 时查询
- 查到后 `badge` 分别为 `"表情"` / `"符号"`，`phrase` 与 `correction` 都为 false
- 不进入 `session_rank` 的加权与学习

### 3. 接入 `src/pinyin_core.cpp`

候选拼装最前面插入（和用户短语同一层，短语优先于表情，两者都在拼音候选之前）。

### 4. 探针 `tools/emoji_probe.cpp` → `huixin-emoji-probe`

固定前缀：
- `emoji: keys=vweixiao count=<n> first=<e> badge=<表情|->`
- `isolate: keys=weixiao emoji=<n>`（必须 0）
- `single: keys=v emoji=<n>`（必须 0）
- `symbols: keys=vsx count=<n> first=<text>`
- `bad: loaded=<n> bad=<m>`、`missing: enabled=0`
- `total=<n> pass=<n> fail=<n>`

### 5. 文档

`docs/verification/b6.md`（命令 + 原始输出 + `check-deb` 的 `total=` 行，含 deb 内文件清单里两个 tsv）；
`docs/PLAN.md` 功能表加一行。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-emoji-probe` 全过（贴原始输出）
3. `huixin-replay` 与 `docs/verification/m9d.md` 逐项相同
4. `./scripts/check-deb.sh <deb>` 25/25，且 deb 里有 `usr/share/huixin/emoji.tsv`、`symbols.tsv`
5. `VERSION` 第三位已 +1
6. PR 正文含上述原始输出与 `docs/verification/b6.md`
