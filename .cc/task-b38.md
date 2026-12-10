# 任务：小数点只对第一段生效、删标点后要能切回（Closes #320）

## 背景

0.2.16 真机实测两处：

1. 打 `11.2424。23。123。`：第一个 `.`（`11.` 之后）是半角，正确；后面的 `.`
   （`2424` 后、`23` 后）又变回「。」。期望每一段数字后的 `.` 都是小数点，
   `11.2424.23.123.` 原样上屏。
2. 一旦某次出了「。」，退格删掉它再按 `.`，回不到小数点。期望可以来回切：
   删掉刚出的标点再按同一个键，应回到「常态判定」（数字后 = 小数点），
   而不是锁定全角。

## 已核实事实

- `src/huixin.cpp:72` `appendContextTail(state, text)` → `appendTail(state->contextTail, text)`；
  `contextTail` 上限 `kContextTailMax = 256` 字节（`src/punctuation.h`），超长从最旧字节丢。
- 标点键的上屏分支在 `src/huixin.cpp:1112` 附近，命中时**已经**调
  `appendContextTail(state, hit->text)` 并把标点交给 `session()->tracker().noteContext()`；
  数字键没候选时在 `:1195` 单独 append 一个数字字符。
  所以「尾巴没接住第二段」不是现状——问题更可能在判定顺序或 `Once/Session` 的清除。
- 情境判定入口 `punctuationForKey(key, composing, context)`（`src/punctuation.h`），
  场景由 `punctuationScenario(key, previous)` 给出，形如 `digit:.`、`letter:;`、
  `url::`、`term::`；上下文由 `src/huixin.cpp:1087` 的
  `context.previous = state->contextTail` 提供；光标行从 `surroundingText` 截取，
  `hasLine=false` 时退化为尾巴里的当前行。
- 还原档位：`RestoreMark{deletes,lastDelete,once}`、`RestoreLevel{None,Once,Session}`、
  `notePunctuationDelete()`、`takeRestoreLevel()`（`src/punctuation.h`）。
  窗口 `kRestoreEscalateWindow = 2min`；`Once` 取走即清，`Session` 到会话结束。
- 引擎侧状态：`State::punctPending / punctScenario / punctHalfwidth / punctAt`
  与 `State::restoreMarks`（`src/huixin.h:61–66`），退格时在 `:1000` 附近调
  `notePunctuationDelete()`。
- **关键现状**：`punctPending` 只在这次上屏的标点是半角时置真
  （`state->punctPending = !scenario.empty() && halfwidth`，`:1122`）。
  于是「全角结果被退格删掉」根本不会进 `notePunctuationDelete()`，
  `Session` 档一旦升上去就没有任何路径能清——这是第 2 条实测的直接原因。
  而 `punctHalfwidth=false` 的删除，原本正是「我要半角」的反向证据。
- 「多段小数点」这条 **main 上已经好了**：b31 的 `punctBeforeDigit()`（末位是半角标点、
  再往前是数字仍归 `digit:`）在 `origin/main` 0088414 上直接跑
  `multi: keys=11.2424.23.123. out=11.2424.23.123. ok=1`。
  本轮真正要交付的是第 2 条「还原可逆」，不要把 b31 的功劳算进来。
- 第 1 轮（PR #333，已关）栽在把这句改半截：`punctPending` 放开了，但把「删半角 +
  删一次性全角」当成两次删除直接升 `Session`。结果是删掉 `Once` 出的「。」再按键
  还是「。」（`punct once` 实测 `next=。`，main 上是 `next=.`），
  和 issue 里「退格再按 `.` 回不到小数点」一模一样。
- 探针现状（本机 0.2.16 构建实测）：`huixin-smartpunct-probe` `total=93 pass=93 fail=0`；
  `huixin-punct-probe` `total=75 pass=75 fail=0`。

## 要做

1. 数字后 `.` **每次都半角**，连续多段都对：`11.2424.23.123.` 原样上屏。
2. 上屏过的半角标点本身要进 `contextTail`（否则下一段的判定断了）；
   检查 `.` 上屏后是否 `appendContextTail(".")`，以及后续数字键是否继续 append。
3. **可逆**：半角/全角被退格删掉后，该场景状态回到「默认判定」；再按同一个键
   要按上下文重新判断（数字 → 小数点），不能被 `Once`/`Session` 锁死。
   - `Once` 还原出的「。」被删一次 → 下一次同键就是小数点，**不许**再升一档。
   - `Session` 还原出的「。」被删一次 → 整条记录清掉，下一次同键是小数点。
4. 「连续两次删除 → 会话级全角」保留，但**只有窗口内第二次删的是全角**才升级：
   删半角只触发 `Once`，不计入升级次数；第一次删全角 → 清 `Once`、回默认；
   窗口内第二次删全角 → `Session`。升级后删掉「。」一次即清档。
5. 中文上下文仍然「。」。
6. `huixin-smartpunct-probe` 追加断言（逐行打印，`ok=` 后缀）：
   - `multi: keys=11.2424.23.123. out=11.2424.23.123. ok=1`
   - `multi2: keys=3.14.15 out=3.14.15 ok=1`
   - `rev1: keys=1. → 点 → out=. ok=1`
   - `rev2: keys=1. bs=1（删掉句号）→ 点 → out=. ok=1`
   - `rev3: 连续两次删掉全角结果 → 全角；再删一次 → 回到小数点 ok=1`
   - `rev4: keys=1. bs=1（删掉半角）→ 点（得到全角）→ bs=1（删掉这个全角）→ 点 → out=. ok=1`
     （这一条必须走自然路径：从 `Once` 出的「。」删一次就回半角，不许先预置 `Session` 档）
   - 原有 93 条一条不改、全部仍过；末行 `total=<n> pass=<n> fail=<n>`。
7. `VERSION` 第三位 +1：按开工时 `origin/main` 上的值加一（写单时 `0.2.16`；
   若期间别的单先合入，按实际值递增，不许写更小的数。第 1 轮时是 `0.2.18` → `0.2.19`）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- `keyEvent` 里不做文件 IO、不做大分配；不碰用户桌面（不跑 `fcitx5`、不装包）。
- 不改 `mapPunctuation()` 的键表、不改标点开关与 `[`/`]` 的翻页互斥逻辑。
- 不改拼音解码、排序、学习写入侧；不动 `docs/verification/` 里其他单的文档。
- 不用仓库外的一次性程序充当验收证据；数字必须来自 `./build/` 下的探针。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/punctuation.{h,cpp}` 的还原档位修正、`src/huixin.cpp` 的标点分支与退格分支、
  `tools/smartpunct_probe.cpp` 六条新断言、`tools/key_probe.cpp` 里
  `punct once` / `punct seq decimal after once` / `punct sticky scope` 的期望值、`VERSION`。
- `docs/verification/b38.md`，必须有 `## 3. 原始输出`：
  - `./build/huixin-smartpunct-probe` 的新增六行与 `total=` 末行；
  - `./build/huixin-punct-probe`、`huixin-split-probe`、`huixin-session-probe`、
    `huixin-config-probe` 的 `total=` 末行（回归）；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full`
    的 `commits=` 行（不得低于当前 main 的值）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条写：六条新断言是否全过、尾巴里是否含标点、还原档位在「删一次 / 删两次 /
  窗口外」三种情况下的行为、以及「删掉 `Once` 出的全角后下一次就是半角」。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 审查退回（第 1 次，PR #333 已关）

本机按 PR #333 的 head 在 worktree 里真跑过：构建、`--deb`、`check-deb` 31/31、
smartpunct 98/98、punct 75/75、split 12/12、session 35/35、config 15/15、key 23/23、
`commits=2732`。数字都绿，仍是打回，因为验收点不对：

1. `huixin-key-probe` 的 `punct once` 输出 `first=. restored=。 next=。`——删掉 `Once`
   出的「。」再按同键还是「。」，main 上原本是 `next=.`。任务第 3 条要求删一次就回
   默认判定，这条路径反而被我改坏了。
2. `notePunctuationDelete()` 把「删半角 + 删一次性全角」当成两次删除升 `Session`，
   与任务第 4 条不符（只有两次删的都是全角才算升级）。
3. `smartpunct` 的 `rev2` 先用两次 `backspace()` 预置 `Session` 档再测，绕开了
   自然路径，`total=98 pass=98` 属于探针绿、需求没到。

改法：全角删除单独计数；第一次删全角 → 清 `Once`、回默认；窗口内第二次删全角 →
`Session`；删掉 `Session` 出的全角 → 整条清档（这条已对，保留）。

## 预算

最多 100 轮，构建最多 4 次。第 50 轮之前 `multi:` 与 `rev2:` 两条断言必须先打出来
（哪怕是 fail）；做不到就停下，把卡点（尾巴没接住标点、`Once` 取不走、档位判断顺序）
写进验收文档。
