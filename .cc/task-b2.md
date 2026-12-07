你在仓库 ~/dev/huixin-ime 里工作。先读 AGENTS.md 和 `.github/issues/B2.md`（issue #81 全文）。

# 任务：B2 候选翻页与按页选词（重做）

上一版 PR #82 已打回。下面「上一版错在哪」是在 libfcitx5core 上跑出来的实测语义，
直接照改，不要再按「全局下标」的思路推。

## 上一版错在哪（实测）

`fcitx::CommonCandidateList`（`updateUI()` 里用的就是它）的语义：

```
fresh      cursorIndex=-1 size=5 cand=c0 c1 c2 c3 c4  prev=0 next=1
next()     cursorIndex=-1 size=5 cand=c5 c6 c7 c8 c9  prev=1 next=1
next() x2  cursorIndex= 2 size=5 cand=c10 c11 c12 c13 c14  prev=1 next=0
```

- `size()` 返回**当前页**条数（15 条候选、每页 5 条时是 5，不是 15）；
- `candidate(i)` 的 i 是**页内**下标：翻到第 2 页时 `candidate(0)` 是全局第 6 条；
- `cursorIndex()` 也是页内下标，页首没有光标时是 **-1**（不是 0）；
- `next()` / `prev()` 翻页并把光标复位成 -1；`setGlobalCursorIndex(n)` **不翻页**，
  n 不在当前页时光标变 -1。

由此上一版两处都错：

1. 翻页后调 `updateUI()`（`src/huixin.cpp:534`），它 `panel.reset()` 后新建列表并
   `setGlobalCursorIndex(0)`（407–416 行），页号只活在列表对象里，重建即归零 →
   按 `=` 画面不动，只是把 `=` 从应用手里吞掉。
   实测：`before cursorIndex=0 hasNext=1 / after next() cursorIndex=-1 / rebuilt cursorIndex=0 pageStart=0`。
2. 数字键 `target = (cursor / pageSize) * pageSize + index` 再 `candidate(target)`：
   `candidate` 是页内下标，第 2 页上 target 算出 5–9，`target >= size()`（5）直接 `return`，
   连当前页都选不了；`max(cursorIndex(), 0)` 在页首也是 0。
   另外原来那句 `candidateList->candidate(index)` 在翻页真生效后本来就选当前页，
   issue 里「数字键用全局下标」的根因判断不成立，不要按那个思路写。

## 改法

### A. 翻页（`src/huixin.cpp` 的 `keyEvent`）

- 键位：`-` / `[` / `PageUp` 上一页，`=` / `]` / `PageDown` 下一页。
- 只在「缓冲非空 + 候选列表非空 + `PageableCandidateList` cast 成功 + 对应方向 `hasPrev()` / `hasNext()` 为真」时吞键；
  其余情况一律放行，`-` / `=` 要能照常交给应用。
- 翻页后**不要** `updateUI()`（会重建列表、页号归零），只调
  `inputContext->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);`
  然后 `keyEvent.filterAndAccept(); return;`

### B. 数字键（页内下标）

```cpp
const int index = selectionIndex(key);
if (index >= 0) {
    auto candidateList = inputContext->inputPanel().candidateList();
    if (!candidateList || candidateList->empty() || session->empty()) return;
    if (index >= candidateList->size()) return;          // 越界放行
    candidateList->candidate(index).select(inputContext); // 页内下标
    keyEvent.filterAndAccept();
    return;
}
```

### C. 空格

`cursor = candidateList->cursorIndex();`，`cursor < 0 || cursor >= size()` 时按 0 处理。

## 加一个能自动跑的探针（必须）

新增 `tools/paging_probe.cpp` → 目标 `huixin-paging-probe`，`#include <fcitx/candidatelist.h>`，
自己定义一个最小 `CandidateWord` 子类（`select()` 空实现），构造 `fcitx::CommonCandidateList`
（页大小 5、15 条假候选），按上面语义断言并输出 `PASS` / `FAIL` 行：

```
fresh             cursorIndex=-1 size=5 candidate(0)=c0
after next()      candidate(0)=c5  hasPrev=1
after next() x2   candidate(0)=c10 hasNext=0
after prev()      candidate(0)=c5
页内 index=0 选中 c5（第 2 页第 1 条，不是 c0）
```

`CMakeLists.txt` 里加这个目标（链接 `Fcitx5::Core`），末尾打印 `total=N pass=N fail=N`。

## 允许改动的文件

`src/huixin.cpp`、`tools/paging_probe.cpp`（新增）、`CMakeLists.txt`、
`VERSION`（第三位 +1，当前 main 是 0.1.16 → 0.1.17；读文件确认，不要写死）

## 预算

150 轮。先读 `src/huixin.cpp` 的 `updateUI()` 与 `keyEvent()`，不要读 libime 头文件。

## 验收（贴原始输出）

```bash
./scripts/build.sh
./build/huixin-paging-probe
./build/huixin-session-probe --cases tests/session/cases.tsv     # 15 条不回归
./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_*.deb
```

真机（人工）：输入一个候选很多的串（如 `shi`），按 `=` 翻到第 2 页，画面要变；再按 `1`，
上屏的应是第 2 页第 1 条；按 `-` 能翻回来。

## 硬规则

C++20、4 空格、无制表符；禁止 `fcitx5` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`；
不要 commit/push/开 PR/关 issue；不改 `tests/session/cases.tsv` 已有用例的期望值。
