你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md 和 `.github/issues/B1.md`（issue 全文）。对应 issue：https://github.com/Antruly/huixin-ime/issues/69

# 任务：修「回车不出英文」与「不能分次选字」

两个都是用户真机试用报上来的，根因已定位，不要重新探索。

## 根因

1. `src/huixin.cpp` 的 `keyEvent` 只处理了 `Escape` / `BackSpace` / `space` / `1–5` / `a-z`，
   **没有 `Return` / `KP_Enter`**。
2. `src/pinyin_core.cpp:503`：
   ```cpp
   context_->select(origin);
   if (!context_->selected()) { return false; }   // 部分选择被当成失败
   ```
   调用方 `commitCandidate` 拿到 false 就 `session->clear()`，剩余拼音全丢。

## 改法

### A. 回车原样上屏（src/huixin.cpp）

在 `space` 分支之后加：

```cpp
if (key.check(FcitxKey_Return) || key.check(FcitxKey_KP_Enter)) {
    if (session->empty()) return;          // 空缓冲不吞回车
    inputContext->commitString(session->keys());
    session->clear();
    state->composing = false;
    updateUI(inputContext);
    keyEvent.filterAndAccept();
    return;
}
```

日志：记 `commit` 事件，`source=raw`，`text` 为原始按键串（沿用 `logCommit` 的字段，`index` 传 -1 或 0 均可，别让下游解析崩）。

### B. 分次选择（src/pinyin_core.*、src/huixin.cpp）

1. `PinyinSession::select(std::size_t idx, std::string &text, bool *complete = nullptr)`：
   - `context_->select(origin)` 之后**不再**因 `!selected()` 返回 false；
   - `text = context_->selectedSentence()`（可能只是已完成的部分）；
   - `if (complete) *complete = context_->selected();`
   - 只有 `context_->selected()` 时才 `tracker_.noteCommit(...)`。
2. `Engine::commitCandidate`：
   - 传 `&complete`；`text` 非空就 `commitString(text)`；
   - `complete == true`：`session->clear()`、结束组句、按原样记日志；
   - `complete == false`：**不清缓冲**，把剩余拼音留在 session 里，`updateUI` 继续显示剩余候选；
     不写 commit 日志（或写 `source=partial`，二选一，写清楚）。
3. 确认 `updateUI` 用的是 `session->preedit()` 与 `session->candidates()`，部分选择后能正确刷新。

### C. 用例

`tests/session/cases.tsv` **只追加**，不动已有 13 条：

- `waijian` → 选到「外」→ 断言缓冲剩余（现有 case 语法若不支持，就加最小字段，如 `expect-buffer jian`）；
  再选「间」→ `expect-commit 外间`。**不要期望「外检」**：实测 `huixin-probe --keys jian` 的前 20 条
  候选里没有「检」（`grep -c 检` 为 0），那是候选覆盖问题，不在本单。
- `nihao` + 回车 → `expect-commit nihao`。
  语法以 `tools/session_probe.cpp` 现有解析器为准，新增字段要一起加解析与断言。

## 允许改动的文件

`src/**`、`tools/session_probe.cpp`、`tests/session/cases.tsv`（仅追加）、`CMakeLists.txt`、`VERSION`（第三位 +1，当前 main 是 0.1.14 → 0.1.15；不要写死）

## 预算

120 轮。先读上面两个文件的相关函数再动手，不要读 libime 头文件（不需要）。

## 验收（贴原始输出）

```bash
./scripts/build.sh
./build/huixin-session-probe --cases tests/session/cases.tsv     # 新增用例 + 原 13 条全 PASS
git diff origin/main -- tests/session/cases.tsv | head -40        # 只应有新增行
```

## 硬规则

C++20、4 空格、无制表符；禁止 `fcitx5` / `dpkg -i` / `apt` / `systemctl`；不要 commit/push/开 PR/关 issue；不要改已有用例的期望值。
