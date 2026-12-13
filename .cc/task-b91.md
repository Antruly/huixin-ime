你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/pinyin_core.{h,cpp}`（候选组装、`matchesKeys()`、`Corrector` 入口）、`src/fcitx5/huixin.cpp`（`keyEvent` 字母分支）、`AGENTS.md`。

# 任务：B91 中英混输（M12 第一单）

## 目标

一段输入里同时有英文和中文时，不用切输入法、不用手动分段，直接混着打。

例（左边是现 main 的实测结果，右边是本单要达到的）：

| keys | main 现状 | 本单目标 |
| --- | --- | --- |
| `vim` | `避免`（`rule=neighbor source=bim`） | `vim` |
| `hello` | `和来咯`（`rule=-`） | `hello` |
| `npm` | `那么`（`rule=delete source=nm`） | `npm` |
| `nihaovim` | `你好避免` | `你好vim` |

基线出处：`./build/huixin-probe --keys <串>` 在 `origin/main = 0.3.1` 上逐条跑出来的首条，开工先复跑核对。

## 缓冲区只接受 ASCII（写死，不许绕）

`PinyinSession` 的 ascii buffer 对非 ASCII 直接抛 `std::invalid_argument`——实测
`./build/huixin-probe --keys 'hello中国'` 打印 `terminate called after throwing an instance of 'std::invalid_argument'` /
`what():  ascii only buffer only accept ascii only string`。

所以：

- 「中英混输」一律用 **ASCII 串** 表达，禁在探针里给含中文的 keys，禁为它加 catch/旁路/特判；
- 不许把上屏后的文本反喂回 buffer 来假装覆盖了 `hello中国`；
- 验收只用 ASCII 串，中文只出现在期望的上屏结果里。

## 规则（必须写死，不许自由发挥）

1. **英文片段判定**：连续 ASCII 字母 ≥2 个，且在该位置不构成任何合法拼音音节切分时，按英文处理（`vim`、`npm`、`ok`、`api`、`hello`）
2. **混合串切分**：按「拼音片段 / 英文片段」切开，各自走各自通道：
   - 拼音片段 → 现有候选通道
   - 英文片段 → 原样输出，保留用户输入的大小写
   - 切分取**最长合法拼音前缀**（`nihaovim` → `nihao` + `vim`），不许切成 `ni` + `haovim`
3. **不许因此变慢**：只在串里出现「不合法拼音片段」时才走混输路径，纯拼音路径一个分支都不许多
4. **纠错/模糊通道不许抢**：`vim` 现在被 `Corrector` 改成 `bim` 再给「避免」，混输判定必须先于纠错生效
5. 现有纯拼音行为**一字节不许变**：`nihao`、`zhongguo`、`ji'an` 结果与 main 完全一致
6. 大小写：用户按 Shift 打的大写要保留（`Vim` 上屏 `Vim`，不转小写）

## 节奏硬约束（本轮特别要求，违反即判废）

- **第 6 分钟前**必须有一次对 `src/core/` 或 `src/fcitx5/` 的写入（不许只读不写）
- **第 8 次 Bash 之前必须改过 `src/`**；Bash 总调用上限 **30 次**，Write/Edit 至少 8 次，一次 Bash 只跑一条命令
- **第 10 分钟前**必须落 `docs/verification/b91.md` 五节骨架（节标题 + 口径写满）
- 到第 40 分钟还没达标：把实测值与差值写进 §5 交判死文档，收工，不许继续试、不许改范围

## 验收（硬指标，逐行贴原始输出）

新增 `huixin-mixed-probe`：

- `mixed: keys=vim first=vim ok=1`
- `mixed: keys=Vim first=Vim ok=1`（大小写保留）
- `mixed: keys=npm first=npm ok=1`
- `mixed: keys=hello first=hello ok=1`
- `mixed: keys=nihaovim first=你好vim ok=1`
- `mixed: keys=vimnihao first=vim你好 ok=1`
- `pure: keys=nihao first=你好 ok=1`（纯拼音不回归）
- `pure: keys=zhongguo first=中国 ok=1`
- `pure: keys=ji'an first=吉安 ok=1`（撇号分词仍生效）
- `total=<n> pass=<n> fail=<n>`

另需：replay full `top1` 与 main 逐项相同（纯拼音不许动）；session 37/37、correction 34/34、split 12/12、smartpunct 99/99 不回归；`check-core-purity: ok`；check-deb ≥ 36/36；`docs/verification/b91.md` 含五节与原始输出。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `src/core/` 不许 include fcitx5 头文件（b90 之后已分层，别破坏）
- `keyEvent` 里不许文件 IO
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别照抄文中的 0.3.1）

## 审查意见（第 1 次打回，2026-12-13）

上一轮 PR #557（分支 `task/task-b91-1213014913`，commit `3570d9f`）判打回，PR 已关、分支保留。
用户可见的判据是下面两条；与上文冲突时以本节为准。

复核口径：`/tmp/hx-rev-1` detach 在 `3570d9f`，基线 `/tmp/hx-rev-base` = `origin/main a66edc8`（0.3.1），
两边各自 `./scripts/build.sh` 后跑同一批探针。已过项见「已复核通过」一节，不得回退。

### 打回项 1：默认配置下混输候选重复

`src/core/config.h:40` 的 `Learning{false}` 是默认值（隐私默认关）。此时 `ranked_` 为空，
`candidates()` 里按同名剔除的代码被 `ranked_.size() == cache_.size()` 挡掉，混输条目插到第 1 条后，
原串碎片还留在表里：

```text
$ ./build/huixin-probe --keys vim | grep -n 'vim'
0	vim	correction=false	rule=mixed	source=vim
11	vim	correction=false	rule=-	source=vim

$ ./build/huixin-probe --keys vvv
0	vvv	correction=false	rule=mixed	source=vvv
1	vvv	correction=false	rule=-	source=vvv
```

基线 `--keys vim` 只有 `10 vim` 一条，`--keys vvv` 只有 `0 vvv` 一条。`docs/verification/b91.md`
§2.2 写的「混输文本与已有候选同名时只留混合那条」在默认配置下不成立。

### 打回项 2：「整串含 v 就判英文」越过规则，抢掉纠错与 libime 自身解码

规则 1/2 只允许「片段 ≥2 个字母、且该片段不构成合法拼音」判英文。实现另加了
`looksLikeEnglish()`：整串含 `v` 就原样上屏。`lv`/`nv` 本身是合法拼音（ü），于是多打一个键整串变拉丁：

| keys | 基线首条 | 本 PR 首条 |
| --- | --- | --- |
| `lvx` | `旅行` | `lvx`（rule=mixed） |
| `nvx` | `女性` | `nvx`（rule=mixed） |
| `nihaov` | `你好` | `nihaov`（rule=mixed） |
| `hev` | `和` | `hev`（rule=mixed） |
| `vde` | `的` | `vde`（rule=mixed） |
| `dvde` | `的vde` | `dvde`（rule=mixed） |

`lvx`/`nvx` 原来是 libime 自己的解码结果，也被一并夺走。这是规则 4（纠错/模糊通道不许抢）
和规则 2 切分口径的违反，不是「英文片段判定」。

### 需补 3：纯拼音按键路径新增每键两次拷贝

`type()` 现在每键都 `toLowerAscii(text)` 构造一次 `std::string`，再 `rawKeys_ += text` 一次。
规则 3 要求「纯拼音路径一个分支都不许多」，`AGENTS.md` 第 6 条「keyEvent 里不做大分配」。
改法二选一：大小写信息只在真出现大写时才另存（小写时直接引用 `keys()`），
或补 `huixin-perf-probe` 前后数字说明影响可忽略。

### 已复核通过（不得回退）

- `./scripts/build.sh`、`--deb` 出 `huixin-ime_0.3.2_amd64.deb`、`check-deb.sh` `total=36 pass=36`、`check-core-purity: ok`。
- `huixin-mixed-probe` 9/9，逐行与上文验收一致。
- `huixin-session-probe --cases tests/session/cases.tsv` `total=37 pass=37`；
  `huixin-probe --cases tests/correction/cases.tsv` `total=34 pass=34`；两者与基线**逐行 diff 为空**。
- split 12/12、smartpunct 99/99、punct 75/75、emoji 9/9、fuzzy 17/17、jianpin 11/11、xrep 6/6、
  retop 7/7、context 4/4、assoc 14/14、phrase 10/10、undo 16/16、coexist 5/5、smartset 13/13、
  shuangpin 92/92、paging 8/8、assemble 6/6。
- `huixin-replay --log tests/replay/full.jsonl --mode full --weights-dir tests/replay/full-weights`
  → `commits=29 top1=0.897 top3=1.000 mrr=0.943 avg_rank=0.138 miss=1`，与基线逐项相同。
- `VERSION` 0.3.1→0.3.2 只动第三位，署名正确，无夹带文件。

### 本轮判定线

1. 默认 `Learning=false` 下混输条目在候选表里只出现一次：贴 `--keys vim`、`--keys vvv` 的完整输出，
   并额外贴一条 `--keys hello`（同名碎片表现同上）。
2. 上表 6 条串首条回到基线（`旅行`/`女性`/`你好`/`和`/`的`/`的vde`）；
   若认为某条应判英文，必须按规则 1/2 讲清是哪一段片段、长度多少、为何不是合法拼音。
3. 删掉「整串含 v / 含双写辅音 / 长度 3 无元音」这类形态捷径，英文判定只走片段规则；
   `vim`/`npm`/`hello` 仍要按片段规则判成英文（这三条是上文验收硬项，不许为此放宽成捷径）。
4. 纯拼音按键路径不再新增每键堆分配，或附 perf 数字。
5. 已复核通过一节全部重跑并贴原始输出。

## 审查意见（第 2 次打回，2026-12-13）

上一轮 PR #575（分支 `task/task-b91-1213085252`，末次提交 `a8fdfcd`）判打回，PR 已关、分支保留。
方向不改：第 1 次打回的三条已经修好并复核过，本轮只补一处编译错误。

### 打回项：`pinyin_core.cpp` 用了 `libime::getPinyinMap()` 却没 include `pinyindata.h`

CI 两套构建同时失败：

```text
build (ubuntu-22.04)  2026-12-13T01:40:08Z src/core/pinyin_core.cpp:1082:42: error: ‘getPinyinMap’ is not a member of ‘libime’
build (ubuntu-24.04)  2026-12-13T01:40:06Z src/core/pinyin_core.cpp:1082:42: error: ‘getPinyinMap’ is not a member of ‘libime’
```

`isPinyinInitialChar()` 里 `for (const auto &entry : libime::getPinyinMap())` 的声明在
`<libime/pinyin/pinyindata.h>`。该文件现在 include 了 `pinyinencoder.h`、`pinyinime.h`，
本机这两条头把声明间接带了进来，所以本地全绿；CI 的 libime 不带这条传递包含。

`origin/main` 同一个 API 在 `src/core/correction.cpp:5`、`src/core/session_rank.cpp:5` 都是先显式
`#include <libime/pinyin/pinyindata.h>` 再用，照抄这一行即可。

### 本轮判定线（第 2 次打回）

1. `src/core/pinyin_core.cpp` 顶部显式 `#include <libime/pinyin/pinyindata.h>`；
   本地验证必须 `rm -rf build/` 全量重编（增量构建看不出这类缺 include）；
   `docs/verification/b91.md` §3 写明「22.04 / 24.04 编译以 CI 为准，本地通过不算证据」。
2. 首次打回的三条继续贴原始输出：默认 `Learning=false` 下 `--keys vim`/`vvv`/`hello` 各只一条混输候选；
   六个含 v 串首条回基线（`旅行`/`女性`/`你好`/`和`/`的`/`的vde`）；纯拼音按键路径零新增堆分配。
3. 基线取 `origin/main`（当前 `0.3.1`），`VERSION` 开工现读 +1，只动第三位。
4. 「已复核通过」一节的重跑项（build/deb 36/36、core-purity、mixed 9/9、session 37/37、correction 34/34、
   replay full 逐项相同）照原样贴输出，不许回退。
