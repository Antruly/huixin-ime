你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B5.md`。

# 任务：B5 中文标点

一单一件事：**中文状态下把半角标点换成全角**。别顺手改候选或学习。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。真机打字由人做。
- **不许 git commit / push / 开 PR / 合 PR**。
- `keyEvent` 里不许文件 IO、网络、大块分配。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须把 `VERSION` 第三位 +1。

## 实现要点

### 1. 新增 `src/punctuation.{h,cpp}`

```cpp
// 半角 → 全角；不认识返回空 optional
std::optional<std::string> mapPunctuation(const fcitx::Key &key);
```

映射表按 issue 里的表格，**只在没有 Shift / Ctrl / Alt 时生效**。

### 2. 接入 `src/huixin.cpp` 的 `keyEvent`

放在「处理字母之前、处理退格之后」：

- 若 `config_.Punctuation` 为真且 `mapPunctuation(key)` 有值：
  - 缓冲非空：先 `commitCandidate(0)` 上屏当前首选（复用现有逻辑，走日志），再 `commitString(全角)`
  - 缓冲为空：直接 `commitString(全角)`
  - `keyEvent.filterAndAccept(); return;`
- Shift + 该键一律不拦，交回应用

### 3. 配置

`src/config.cpp` 加 `fcitx::Option<bool> Punctuation`，默认 `true`，中文描述「中文标点」+ tooltip。

### 4. 探针 `tools/punct_probe.cpp` → `huixin-punct-probe`

固定前缀输出，便于 grep：
- `punct: key=comma shift=0 composed=0 out=，`
- `punct: key=comma shift=1 composed=0 out=<none>`
- `punct: key=period shift=0 composed=1 action=commit-then-punct`
- `total=<n> pass=<n> fail=<n>`

### 5. 文档

`docs/verification/b5.md`：命令 + 原始输出 + `check-deb` 的 `total=` 行；`docs/PLAN.md` 功能表加一行。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-punct-probe` 全过，贴原始输出
3. `huixin-replay`（全量与留出段）与 `docs/verification/m9d.md` 逐项相同
4. `./scripts/check-deb.sh <deb>` 25/25
5. `VERSION` 第三位已 +1
6. PR 正文有上述原始输出，`docs/verification/b5.md` 存在
