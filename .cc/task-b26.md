# 任务：翻页到头吞键 + 标点还原只对当下一次生效（b26，Closes #274）

## 背景

用户实测两条，都在日常打字里卡住：

1. **翻页越界漏字符**：候选翻到最后一页（或第一页）后再按 `-` / `=`，输入框里直接打出 `-` `=`。
   到头就不该再翻，按键必须被吃掉。
2. **标点还原过头**：数字后面按 `.` 出过「。」之后，**后面每次**都一直是「。」，回不到小数点。
   退格还原只应对当前这一次生效；同一场景连续两次「删掉 → 重打」才升级为会话级。

第 2 条会把小数点长期锁死，属于用户能天天遇到的回归，优先级高于 #183 的召回收口。

## 已核实事实（2026-12-10 11:30，main `68449db`，VERSION `0.2.8`）

### 翻页

- 翻页键只有 `-` `=` `[` `]` PageUp / PageDown，见 `src/huixin.cpp:1096-1101`。
  **`,` / `.` 不是翻页键**（它们在 `src/huixin.cpp:1013` 起走标点分支），上一版任务单写的「`,.` 若也做翻页」不成立，不要为它改行为。
- `[` / `]` 在 `Punctuation=True` 时先被标点分支吃掉（`src/huixin.cpp:1011` 注释、`src/punctuation.cpp` 的 `kRules`），只有标点开关关着才轮到翻页分支。
- 越界漏字符的机理：`src/huixin.cpp:1102-1115` 只在 `hasPrev()` / `hasNext()` 为真时
  `filterAndAccept()` 并 `return`；越界时两个 `if` 都不进，函数继续往下走，落到
  `src/huixin.cpp:1240-1244`（`appendTailKey` 把 `-` / `=` 写进 `contextTail`），再到
  `:1246` 的 Passthrough，键就交给应用了。
- 实测（审查在 `68449db` 上用真实 `Engine` + 假输入框，逐键走 `Engine::keyEvent`）：
  ```
  at_last hasNext=0 filtered_equal=0 leak=(none) tail==
  at_first filtered_minus=0 leak=(none) tail==-
  ```
  `filtered=0` 就是没吞键；`tail` 末尾被写进了 `=` / `-`，之后的标点判定还会被它带偏。

### 标点还原

- 退格记场景在 `src/huixin.cpp:984-986`：把场景塞进 `State::fullWidthScenarios`
  （`src/huixin.h:64`，`std::unordered_set<std::string>`，只在会话结束时整体丢弃）。
- 判定在 `src/huixin.cpp:1043-1045`：`preferFullWidth = fullWidthScenarios.count(scenario) > 0`，
  于是同场景此后**每一次**都优先全角，没有过期、没有一次性。
- `halfPunctPending` 的窗口本身是对的：`:937-939` 任何非退格键都会清掉它，`:983-985` 只认
  `kRetractWindow`（`src/huixin.cpp:59`，5 秒）内的那一次退格。缺的是「一次性」与「升级」两档。
- 场景名由 `punctuationScenario()` 给出，形如 `digit:.`、`letter:;`、`url::`、`term::`
  （`src/punctuation.cpp`）。`term::` 是中文等本来就全角的上文，不参与还原。
- 实测（同上探针，`Punctuation=True`、`SmartPunctuation=True`，PageSize=5）：
  ```
  period-1  filtered=1 out=.
  period-2  filtered=1 out=。   ← 退格一次后的下一次，符合预期
  period-3  filtered=1 out=。   ← 应回到半角 .，实测仍是全角
  period-4  filtered=1 out=。   ← 同上
  ```

### 探针现状（决定断言写在哪）

- `tools/paging_probe.cpp` 只测 `fcitx::CommonCandidateList` 的翻页语义，**不经过 `Engine::keyEvent`**，
  没法断言「吞键 / 漏字符」；在那里面加 `key=-` 的断言是测不到的。
- `tools/smartpunct_probe.cpp:39-60` 的 `Session` 自己复制了一份 `fullWidthScenarios` 逻辑。
  如果只改引擎不改这份复制品，探针会绿而线上仍错；只改复制品则相反。新逻辑必须放在 `src/`
  里，引擎与探针共用同一份。
- `tools/selection_probe.cpp:2-13,45-80` 已有现成脚手架：真实 `Engine`、`FakeInputContext`、
  `press()` 返回 `event.filtered()`、`commitStringImpl` 记上屏文本，XDG 目录指向临时目录。
  引擎级断言照它写。

### main 上复跑基线（审查实测，用作不回归门槛）

```
huixin-probe --cases tests/correction/cases.tsv        total=11 pass=11
huixin-smartpunct-probe                                total=84 pass=84
huixin-punct-probe                                     total=75 pass=75
huixin-paging-probe                                    total=8 pass=8
huixin-session-probe --cases tests/session/cases.tsv    total=35 pass=35
huixin-config-probe --cases tests/config/cases.tsv      total=15 pass=15
huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base
  commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104
  miss_parse=74 miss_dict=30 miss_truncated=0
huixin-replay ... --mode full
  commits=2727 top1=0.796 top3=0.950 mrr=0.875 avg_rank=0.498 miss=104
huixin-replay ... --mode full --holdout 0.2
  commits=545 top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15
deb 0.2.8 sha256 252799191d5f3af3dcb39cc045753958e8853042880b21e24e16719a6c7673f8
check-deb total=29 pass=29
```

（上一版任务单写的 `full top1 ≥ 0.974` 在 main 上复跑不出来，不要沿用；门槛用上表实测值。）

## 要做

1. **翻页键一律吞掉**：`src/huixin.cpp:1086-1118` 里，只要有 `pageable` 且这一键是翻页键
   （`-` `=` `[` `]` PageUp PageDown），无论 `hasPrev()` / `hasNext()` 真假，都
   `filterAndAccept()` 并 `return`；能翻就翻，不能翻就只吞键、不动候选、不写 `contextTail`。
   只有「当前没有候选列表」才让键照常透传给应用。
2. **标点还原分两档**：把 `State::fullWidthScenarios` 换成按场景记录的还原档位，
   放在 `src/punctuation.{h,cpp}` 里做成引擎与探针共用的类型与函数，例如
   ```
   struct RestoreMark {
       int deletes = 0;                       // 窗口内连续退格次数
       std::chrono::steady_clock::time_point lastDelete;
   };
   enum class RestoreLevel { None, Once, Session };
   ```
   - 窗口内**第一次**退格删掉半角标点 → `Once`：只对**下一次**同场景生效，这次用完立刻清空。
   - 同一场景在 **2 分钟**内**第二次**被退格删掉 → `Session`：之后该场景一直全角，
     直到会话结束（不改配置、不落盘）。
   - 超过 2 分钟的第一下重新按 `Once` 算。
   - 判定优先级：`Session` > `Once` > 行级代码判定 / 尾巴规则（B20 / B21 / B23 的规则不动）。
   - 场景粒度沿用 `punctuationScenario()`：`digit:.`、`letter:;`、`url::`、`term::`。
     `term::` 不参与（中文本来就全角）。
3. **探针**：
   - `tools/smartpunct_probe.cpp`：删掉自己那份 `fullWidthScenarios` 复制品，改成调用 `src/` 的新函数；
     补断言 `bs1`（一次退格后下一次全角）、`bs1next`（再下一次回半角）、
     `bs2` + `bs2keep`（连续两次后保持全角）、`bs2scope`（数字场景升级不影响 `letter` 场景）。
   - 引擎级断言放进 `tools/selection_probe.cpp` 同一套脚手架（或新增一个 `tools/key_probe.cpp`，
     CMake 里登记）：翻到末尾按 `=`、翻回首页按 `-`，断言 `filtered()==1`、
     `contextTail` 末尾不出现 `-` / `=`、应用没收到字符；标点走「一次退格 → 全角一次 → 回半角」的序列。
4. `VERSION` 第三位 +1。

## 不许

- 不许动 `VERSION` 第二位，不许打 tag、不许发 release。
- 不许改 `PageSize`、候选条数、数字选择的语义；不许把翻页键扩展成 `,` / `.`。
- 不许改 B20（数字小数点、ASCII 后 `;:`、scheme）、B21（行级代码判定）、B23（大写 scheme）的既有规则，
  现有 `smartpunct` 84 条、`punct` 75 条必须继续全过。
- 不许碰用户桌面：不跑 `fcitx5` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，不读写 `~/.config/fcitx5/`。
- `keyEvent` 里不做文件 IO、不做网络、不做大分配。
- 不许 `git commit` / `git push` / 开 PR / 合 PR，改完保持工作区有改动。
- 不许改 `.cc/queue.txt`、`.cc/state.json` 等运行态文件。

## 交付物

- `src/huixin.{h,cpp}`、`src/punctuation.{h,cpp}`、`tools/smartpunct_probe.cpp`、
  `tools/selection_probe.cpp`（或新增的 key 探针）、`CMakeLists.txt`、`VERSION`（第三位 +1）。
- `docs/verification/b26.md`，四节齐全：背景 / 改了什么 / **`## 3. 原始输出`** / 结论逐条。
  原始输出必须包含：
  - 翻页到头两条引擎级断言的完整输出（`filtered=`、`tail=`、`leak=`）；
  - `smartpunct` 全部 `bs*` 行的输出与 `total=` 行；
  - 复跑基线（correction / punct / paging / session / config 的 `total=` 行；replay 的 base、full、
    full `--holdout 0.2` 三行 `commits=` 与 `miss_parse=` 行）；
  - `deb 0.2.<N> sha256 …`、`check-deb total=29 pass=29`；
  - `./scripts/build.sh` 与 `./scripts/build.sh --deb` 的末尾输出。
- PR 正文 `Closes #274`，贴 `## 3. 原始输出` 整节。

## 预算

最多 6 轮，构建最多 8 次。第 2 轮结束前必须落地：翻页吞键 + 标点一次性/升级两档代码，
以及两个探针的引擎级断言；`docs/verification/b26.md` 与代码同轮提交，不许留到最后补。
到预算还没做完就停，把现状与失败的具体断言写进验收文档，不硬撑。
