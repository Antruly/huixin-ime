你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/PLAN.md（§4.2 模块、§4.3 打分、§3.3 信号分级、§3.4 会话的定义、§3.5 拆字拼装）、.github/issues/M4.md。对应 issue：https://github.com/Antruly/huixin-ime/issues/19

# 任务：会话学习（M4）

把「这一次的改法」留在会话里，下一次按键体现；会话结束即丢弃，不写盘。

## 允许改动的文件

- `src/session_rank.{h,cpp}`（新增）
- `src/huixin.{h,cpp}`
- `src/pinyin_core.{h,cpp}`
- `tools/session_probe.cpp`（新增，可执行 `huixin-session-probe`）
- `tests/session/cases.tsv`（新增）
- `CMakeLists.txt`、`VERSION`（改成 `0.1.4`）

**不要**动 `docs/`、`assets/`、`.github/`、`scripts/`、`tests/replay/`、`data/`。

## 执行预算（硬性）

这一单只有 200 轮。上一轮把 200 轮全花在读 LibIME 头文件和 `/tmp` 里写一次性原型，仓库里一行没改，整轮白跑。按下面走：

- **第 1–20 轮：只读** `src/pinyin_core.{h,cpp}`、`src/huixin.{h,cpp}`、`tools/probe.cpp`、
  `docs/PLAN.md` 的 §3.3–§3.5 与 §4.2–§4.3。不要通读 LibIME 头文件、不要读 `~/.local/opt` 下的库源码。
- **禁止在 `/tmp` 写原型程序**。要试行为就直接写进 `src/`，用 `./scripts/build.sh`
  加 `./build/huixin-probe --keys shijian` 看结果。
- 顺序固定，先接线后写逻辑：
  1. 建 `src/session_rank.h` 与 `src/session_rank.cpp`（只放类声明 + 空实现，能编译）；
  2. 立刻把 `src/session_rank.cpp` 加进 `CMakeLists.txt` 的 `huixin-core` 源文件列表；
  3. 跑 `./scripts/build.sh` 变绿，`grep -n session_rank CMakeLists.txt` 有输出；
  4. 之后才填逻辑，每加一段就重新构建一次。
  骨架没进构建之前不要写第二块逻辑——上一轮就是全写完才链接，三个错误挤在一起，三轮修不完。
- 每 20 轮 `git status --porcelain` 自查一次；出现 `src/session_rank.cpp` 而 `CMakeLists.txt`
  没改，就是漏注册，立刻补上。
- 第 150 轮起停止加功能，只跑文末「交付检查表」；第 190 轮前必须全部通过。
  连续两轮没有任何文件改动就停下，把卡点写进最后输出，不要空转。

## 已核实的事实（本机实测，直接用，别再探）

- 词库与语言模型加载已经在 `PinyinCore` 里：`src/pinyin_core.cpp:33-45` 是路径表，
  本机命中 `/usr/share/libime/sc.dict` 与 `/usr/lib/x86_64-linux-gnu/libime/zh_CN.lm`；
  加载写法是 `PinyinDictionary::load(PinyinDictionary::SystemDict, path, PinyinDictFormat::Binary)`
  （同文件 106-108 行）。
- **`tools/session_probe.cpp` 不要自己写 libime 加载代码**。照 `tools/probe.cpp:6-7`
  引 `../src/pinyin_core.h`，用 `huixin::PinyinCore` 建 `huixin::PinyinSession`
  （同文件 65-69 行）。上一轮在这里写了四个 `/tmp/pytest*.cpp`，纯浪费轮次。
- `PinyinSession` 现有接口：`type` / `backspace` / `clear` / `candidates` / `select` /
  `preedit` / `keys`，见 `src/pinyin_core.h:61-80`。`candidates()` 是 `const`，缓存成员都是
  `mutable`；ranker 要改缓存时同样用 `mutable`，或在 `cacheValid_` 重算那段里做完。
- 原始串候选来自 `context_->candidates()`，每条是 `libime::SentenceResult`：
  `toString()` 取文本，`size() > 1` 判多字。合并顺序见 `src/pinyin_core.cpp:234-289`。
- 全拼切音节可用 `libime::PinyinEncoder::parseUserPinyin`（`pinyinencoder.h:251`）；
  它把简拼 `sj` 切成 `s`/`j` 单字母，简拼的首字母比较自己算。

## 已知基线（本机实测，别自己另立标准）

先跑 `./scripts/build.sh`，再用 `./build/huixin-probe --keys <串>` 抽验两三条。对不上就在输出里说明并停下，
不要改验收、不要改常量。

- `shijie`：0 世界、1 时节
- `shijian`：0 时间、1 实践、2 事件
- `sj`：0 时间、…、7 事件
- `jian` 前 20 条里没有「检」；`waijian` 的 0/1 是 外间/外键，**没有「外检」**。
  PLAN 里的 `waijian → 外检` 是示意，要等 M5 有用户词库才可能出现。本阶段验收用 `shijian → 事件`。

## 步骤

1. 跑 `./scripts/build.sh` 确认基线能编译。当前 `src/` 有 huixin、pinyin_core、correction、log 四组，
   M3 的 `Corrector` 在 `PinyinCore` 里，候选合并见 `src/pinyin_core.cpp` 的 `candidates()`。
2. `src/session_rank.{h,cpp}`：
   - 会话键 = (app_id, InputContext*, 空闲 < 5 min)，一个 InputContext 一份；
   - 会话证据表：候选文本 → 累积权重与最近时间，`w_ev = Σ exp(-(t-t_i)/180s)`；
   - 打分 `S = s_norm + 0.20·B_src + 0.60·B_sess - 0.50·B_pen`，`B_sess = 1-exp(-w_ev/60)`；
   - 对外只暴露：`observe(信号)`、`rank(基础列表)`、`evidenceCount()`、`reset()`。
   - **`CMakeLists.txt` 里把 `src/session_rank.cpp` 加进 `huixin-core` 的源文件列表**。
     新文件不注册就不会被编译，构建照样「通过」——这种通过不算数，见文末检查表。
3. `src/huixin.cpp`：采集四类信号（前缀截断只记不学、retype、retract、split），
   维护 run 与 `abandoned`，整句删除 > 8 字直接丢**并结束当前会话（证据清零）**。时间用 `steady_clock`。
   `SessionRanker` 挂到每个 `InputContext` 的会话状态上，`reset` / 失焦 / 切应用 / 空闲 5 分钟清空。
4. `src/pinyin_core.cpp`：`SessionRanker` 作为 `PinyinSession` 的成员，在 `candidates()`
   返回前调用 `rank()`；没有证据时返回原列表，**逐条与关闭学习一致**（硬条件）。同分保持原顺序。
   这个文件只允许动 `candidates()` 及其新增的成员，**不许改任何常量值**。
5. `tools/session_probe.cpp` → `huixin-session-probe`，按 `.github/issues/M4.md` 第 4 条实现
   `--trace` / `--cases`，带可注入的虚拟时钟（`idle`），退出码 0/1/3。
   走插件同一套代码，不要在 probe 里另写判定。TSV 指令在 issue 表格之外另加两条：

   - `delete <n>`：模拟一次删掉 n 个已上屏字符，走与会话同一套「整句删除」判定（n > 8 结束会话、清零证据）。
   - `expect-list <文本,...>`：按顺序断言当前整条候选列表（逗号分隔），用于回归用例。

   `tests/session/cases.tsv` 就按下面这份写（制表符分隔，`#` 开头是注释）：

   ```text
   case	退格重打
   type	shijie
   backspace	6
   idle	500
   type	shijie
   select	1
   idle	500
   type	shijie
   expect-top1	时节

   case	拆字全拼
   type	shijian
   backspace	7
   idle	500
   type	shi
   select	3
   type	jian
   select	1
   idle	500
   type	shijian
   expect-top1	事件

   case	拆字简拼
   type	sj
   backspace	2
   idle	500
   type	shi
   select	3
   type	jian
   select	1
   idle	500
   type	sj
   expect-top1	事件

   case	整句删除
   type	shijie
   backspace	6
   idle	500
   type	shijie
   select	0
   delete	12
   expect-empty-evidence

   case	baseline-nihao
   type	nihao
   expect-list	你好,拟好,你,拟,泥,逆,腻,呢,尼,倪,祢,溺,铌,伱,匿,昵,妮,睨,霓,坭

   case	baseline-zhongguo
   type	zhongguo
   expect-list	中国,中过,种果,种过,中,种,重,终,众,钟,肿,忠,冢,盅,仲,忪,夂,衷,踵,锺

   case	baseline-de
   type	de
   expect-list	的,得,地,德,底,旳,嘚,锝,徳,鍀,悳,淂,惪,恴,蚮,脦,棏,㝵,㥁,䙸

   case	baseline-shi
   type	shi
   expect-list	是,时,使,事,市,十,诗,饰,世,食,师,试,石,氏,实,视,失,式,室,始
   ```

   **`CMakeLists.txt` 里 `add_executable(huixin-session-probe tools/session_probe.cpp)`，
   链接 `huixin-core` 与 LibIME 的 Pinyin 目标，并随 deb 安装到 `/usr/bin`**（看现有 `huixin-probe` 怎么写的，照着来）。
6. `VERSION` 改 `0.1.4`。

## 拆字拼装的口径（issue 里这条已改写，照这个实现）

`sim` = 音节序列最长公共子序列长度 / 较长者长度。触发：`now - a.ts < 20s`、同 run、目标文本长度 ≥ 2，
且满足下面任一条：

- 全拼 `sim >= 0.85`，置信度按 `sim`（完全相等记 0.95）；
- 放弃的串与 run 文本首字母序列全等（简拼，如 `sj` 对 `shi'jian`），置信度 0.6。

一个 run 最多产出一条 split。

## 交付检查表（缺一条就算没做完，提交前自己逐条跑）

```bash
# 0. 交付自检：新文件是否注册、版本号是否升，一条命令查完（无输出且 exit=0 才算过）
./scripts/check-delivery.sh origin/main; echo "exit=$?"
# 1. 新代码真的进了构建：两个符号都要有输出
grep -n 'session_rank\|session_probe' CMakeLists.txt
# 2. 重排真的接上了：results 不能为空
grep -rn 'SessionRanker' src/pinyin_core.cpp src/huixin.cpp
# 3. 版本真的改了
cat VERSION                      # 必须是 0.1.4
# 4. 产物真的存在
./scripts/build.sh && ls -l build/huixin-session-probe
# 5. 用例真的跑过：8 条全 PASS，退出码 0
./build/huixin-session-probe --cases tests/session/cases.tsv; echo "exit=$?"
# 6. 包里有东西
./scripts/build.sh --deb && dpkg-deb -c build/huixin-ime_0.1.4_*.deb | grep -E 'libhuixin\.so|huixin-addon\.conf|huixin\.conf|huixin-session-probe'
```

任何一条没有预期输出，就继续改，不要提交。

## 明确禁止

- 不要改 `kMaxCandidates`、`kMaxDecodedVariants` 这类与本任务无关的常量。候选不够就换用例，
  不许把列表撑大来凑验收。
- 不要只新增文件而不接进 `CMakeLists.txt`；没编译的代码等于没写。
- 不要用「构建通过」当完成证据——构建通过不代表新代码被编译。
- **不要读 `.cc/` 下的队列、状态、日志**。那是调度器的运行态，上一轮有人翻历史日志把自己带偏了。
  只读任务单、issue、`docs/`、源码。

## 硬规则

- C++20，4 空格缩进，不用制表符，行尾不留空白；中文注释，句子短。
- libime / fcitx5 接口先读头文件（`~/.local/opt/huixin-deps/usr/include/`），不凭记忆写。
- `keyEvent` 里不做文件 IO、不做网络、不做大分配；会话状态只在内存。
- 会话证据不写盘（落盘属于 M5），进程退出即消失。
- 不要 `git commit`、不要 `git push`、不要开 PR、不要关 issue —— 由调度器做。
- 代码、注释、提交信息里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. `./build/huixin-session-probe --trace tests/session/cases.tsv` 的原始输出（可截取到每条用例的前若干步）
4. `./build/huixin-session-probe --cases tests/session/cases.tsv` 的原始输出与 `echo $?`
5. `./scripts/build.sh --deb` 后 `dpkg-deb -c` 里与 `libhuixin.so`、两个 conf、`huixin-session-probe` 相关的行
6. 取舍说明（20 行以内）：各信号权重怎么定、哪些信号故意不收、为什么同分不换序


## 上一轮审查打回（必须修）

审查在 worktree 里跑 `./build/huixin-session-probe --cases tests/session/cases.tsv`，结果：

```
FAIL	拆字简拼	expect-top1 got=时间 want=事件
total=8 pass=7 fail=1
```

定位：`emitSplit()` 里 `parseSyllables(run_.keys)` 拿到的音节序列不对。放弃串是 `sj`，
run 侧算出来是 `sjan`（`shi` + `jian` 被拼成了非音节片段），首字母序列永远对不上，
split 证据产不出来。打开 trace 能看到该用例全程 `evidence=0`。

要改：`src/session_rank.cpp` 里 run 的 keys 记录方式与 `emitSplit()` 的音节来源，
保证分两次上屏的 run 能还原成 `shi`+`jian` → 首字母 `sj`；修好后 `sj` 的候选 0 必须是「事件」。

另外：`tests/session/cases.tsv` 补一条「撤回重选」用例；PR 正文要贴 probe 汇总
（`total=8 pass=8 fail=0`、退出码 0、全文无 FAIL）与 `dpkg-deb -c` 的关键四行。

## 禁止

不要执行 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl` —— 会打断用户正在用的输入法。
验收只跑探针。
