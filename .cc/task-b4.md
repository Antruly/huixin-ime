你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`docs/PLAN.md`、`.github/issues/B4.md`。

# 任务：B4 模糊音（可开关，默认关）

一单一件事：**把 zh/z、ch/c、sh/s、n/l、前后鼻音做成可选开关**，别顺手改排序器。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。真机打字由人做，你只用探针。
- **不许 git commit / push / 开 PR / 合 PR**，调度器来做。
- `keyEvent` 里不许文件 IO、网络、大块分配。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须同时把 `VERSION` 第三位 +1。

## 实现要点

### 1. 配置

`src/config.cpp` 里照 `PageSize` 的写法加三个 `fcitx::Option<bool>`：
`FuzzyZhiChiShi`、`FuzzyNL`、`FuzzyNasal`，默认 `false`，都要有中文描述与 `setToolTip`。

### 2. 展开规则（新增 `src/fuzzy.{h,cpp}`）

```cpp
// 把 keys 展开成等价写法（含自身），去重、保序、上限 8 条
std::vector<std::string> expand(std::string_view keys, const FuzzyOptions &opt);
```

- `FuzzyZhiChiShi`：zh→z、ch→c、sh→s 逐段替换（含反向：z→zh 只在后接 h 时不成立，按音节边界判断）
- `FuzzyNL`：n↔l 首字母替换
- `FuzzyNasal`：en↔eng、in↔ing、an↔ang
- 结果按「离原文最近优先」排序（替换字符数少的在前）
- 只处理 ASCII；含非 ASCII 的串原样返回

### 3. 接入 `src/pinyin_core.cpp`

- 候选生成时，若任一开关打开，对 keys 逐个展开写法查询，合并结果
- 去重键用 `text + 音节位置`，保留最先出现的那条；模糊来源的候选 `badge="模糊"`
- **精确写法的那一组保持现有顺序在前**，模糊组追加在后
- 总候选数上限：现有上限 × 1.5，超出截断

### 4. 探针 `tools/fuzzy_probe.cpp` → `huixin-fuzzy-probe`

输出固定前缀，便于 grep：
- `rule: name=<zcs|nl|nasal> on=<0|1> keys=<k> variants=<n> first=<v>`
- `merge: keys=<k> exact=<n> fuzzy=<n> first=<text> badge=<text|->`
- `perf: expand_us=<n> max=<n>`
- 全部符合预期才 0

### 5. 文档

- `docs/verification/b4.md`：命令、原始输出、`check-deb` 的 `total=` 行
- `docs/PLAN.md` 功能表补「模糊音（可开关）」

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-fuzzy-probe` 全过，贴原始输出
3. `huixin-replay` 开关全关时与 `docs/verification/m9d.md` 逐项相同（贴原始输出）
4. `./scripts/check-deb.sh <deb>` 25/25
5. `VERSION` 第三位已 +1
6. PR 正文有上述四项原始输出，`docs/verification/b4.md` 存在
