# 任务：简拼同键按「词频 / 拼音长度」归一排序（task-b144，Closes #721）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#721`（M12 语言能力）定死的产品口径：简拼候选不许沿用全拼口径的字节序打分，
同键内按「词频^α / 拼音长度^β」归一，高频双字词（这个 / 什么 / 时间）要压过专有名词（中国），
学过的选择仍优先于静态词频。现在 `zg` 首条是「中国」只是因为 UTF-8 字节序，
本单只改简拼表内的静态排序，不碰全拼解码与学习链路。

## 已核实事实

以下均在 `origin/main 290dc04`（`VERSION=0.3.39`）上用 `./scripts/build.sh` 产物复现。

- 简排入口：`sortAbbrevForms()` 在 `src/core/pinyin_core.cpp:482-497`，比较器只有两档：
  `a.prob != b.prob` 比 `prob`，否则 `a.text < b.text`。系统词形 `prob` 恒为 0，
  于是整键退化成 UTF-8 字节序。调用点两处：`buildDictionaries()` `:567-570`、
  `loadLearnedAbbrev()` `:1571-1573`（并入学习词形后整键重排）。
- `AbbrevForm` 在 `src/core/pinyin_core.h:48-58`：`text / prob / learned / promote / rank`，
  没有存放静态分的字段。系统词形构造在 `src/core/pinyin_core.cpp:558`：
  `abbrev[abbrevKey].push_back(AbbrevForm{word, prob});`，此处 `pinyin` 是
  `libime::PinyinEncoder::decodeFullPinyin(...)` 的结果（`:531`），可用它数字母数。
- 词频入口现成：`huixin::languageModelFrequency(const libime::PinyinIME &ime, std::string_view word)`
  声明在 `src/core/smartset.h:104`，定义在 `src/core/smartset.cpp:137-150`：
  内部 `ime.model()->singleWordScore(word)`，按 `kFrequencyLow=-8.0` / `kFrequencyHigh=-2.0`
  （`smartset.cpp:29-30`）线性映射到 `[0,1]`，模型缺失或非有限值返回 0。
  `pinyin_core.cpp` 现在只 include `platform.h` / `system_data.h`，**没有** include `smartset.h`。
- `buildDictionaries()`（`:499`）的签名已经带 `const libime::PinyinIME &ime`，建表时可直接算词频；
  它在构造期执行一次，不在按键路径上。
- 冷启动基线（`T=$(mktemp -d); env XDG_DATA_HOME="$T" ./build/huixin-probe --keys <串>`）：

  ```text
  zg: 0 中国 / 1 这个 / 2 资格 / 3 主管 / 4 中共 / 5 最高
  sm: 0 什么 / 1 生命 / 2 说明 / 3 上面
  sj: 0 时间 / 1 世界 / 2 设计 / 3 数据
  ```

- 模型实测分数（issue 原文，`kLow=-8/kHigh=-2` 归一化）：

  | 词 | score | 归一化 | 拼音字母数 | β=0.3 分值 |
  |---|---|---|---|---|
  | 这个 | -3.39767 | .767055 | 5 | .47330 |
  | 中国 | -2.83885 | .860192 | 8 | .46099 |
  | 资格 | -4.12005 | .646658 | 4 | .42656 |
  | 主管 | -4.16355 | .639408 | 4 | .42185 |
  | 中共 | -4.20608 | .632320 | 4 | .41717 |
  | 最高 | -4.22684 | .628860 | 4 | .41489 |

  `字母数` = 该词全拼读音里的 a–z 字母个数（`zhe'ge`→5、`zhong'guo`→8、`zi'ge`→4）。
- 默认数据根 `~/.local/share/huixin` 有 2074 行学习权重（含 `sm` 的 suppress 行），
  当前 `--keys sm` 第 0 是「署名」、`--keys sj` 第 0 是「收集」——学习/抑制优先于静态词序。
- 启动耗时：`T=$(mktemp -d); env XDG_DATA_HOME="$T" ./build/huixin-probe --keys zg >/dev/null`
  连测 3 次 0.16–0.17 s（`/usr/bin/time -f "%e s"`）。
- 探针基线：`./build/huixin-session-probe --cases tests/session/cases.tsv` → `total=38 pass=38 fail=0`。

## 要做

1. 给 `AbbrevForm`（`src/core/pinyin_core.h:48`）加一个静态分值字段（如 `float freq = 0.0f;`），
   不改现有字段语义；学习词形该字段为 0。
2. `buildDictionaries()` 建简拼表时（`:558` 附近）用
   `languageModelFrequency(ime, word) / std::pow(字母数, 0.3)` 算出静态分填进去，
   字母数按上面口径从 `pinyin` 数（至少 1，除零要挡）。需要 include `smartset.h`。
   `loadLearnedAbbrev()` 追加的学习词形保持 `freq = 0`。
3. `sortAbbrevForms()` 比较器改成三档，且学习优先不变量不变：
   ① `learned` 的永远排在非 `learned` 之前；② 同为学习词形仍按 `prob` 降序、`text` 升序（与 main 相同）；
   ③ 同为系统词形按 `freq` 降序、`text` 升序。分解 `sortAbbrevForms` 后 `loadLearnedAbbrev()`
   里的整键重排同样走这套规则，不许再退回按 `prob` 排系统词形。
4. 调完后在**空 `XDG_DATA_HOME`** 下复测验收表（见交付物），`zg` 前 6 必须逐项等于
   `这个 / 中国 / 资格 / 主管 / 中共 / 最高`；`sm` 第 0 仍为「什么」、`sj` 第 0 仍为「时间」。
5. 学习优先夹具：临时根写 `huixin/learning/weights.tsv` 一行
   `shuming\t署名\t1.0000\t1\t1\t2026-12-07T21:06:42\t2026-12-07T21:06:42\timport\t0`
   （制表符分隔），`env XDG_DATA_HOME=<该根> ./build/huixin-probe --keys sm` 第 0 必须是「署名」；
   再核默认数据根 `sm` 第 0 仍「署名」、`sj` 第 0 仍「收集」。
6. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，现在是 0.3.39 → 0.3.40，写前再核一遍）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/core/smartset.{h,cpp}`、`src/core/pinyin_core.cpp` 之外的 `src/` 文件、`data/`、`tools/`、`tests/`、`CMakeLists.txt`；
  只动 `src/core/pinyin_core.h`、`src/core/pinyin_core.cpp`、`VERSION`、`docs/verification/b144.md`。
- 不改 `languageModelFrequency` 的映射常数、不改 β=0.3、不改学习前置门槛、`promote` 判定与 `candidates()` 前置逻辑。
- 不写特判词表（不许把「这个 / 中国 / 资格」写死），不为了夹具改解码顺序。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径（脱敏写 `~/…`）。
- 不碰 `~/.config/fcitx5/`，不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。

## 交付物

- `src/core/pinyin_core.h` / `src/core/pinyin_core.cpp` 的改动。
- `VERSION` 第三位递增。
- `docs/verification/b144.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 空 `XDG_DATA_HOME` 下 `--keys zg` 前 10 行、`--keys sm` 前 4 行、`--keys sj` 前 4 行；
  - 学习夹具（`shuming → 署名`）下 `--keys sm` 前 4 行，以及默认根 `--keys sm` / `--keys sj` 前 3 行；
  - `huixin-session-probe --cases tests/session/cases.tsv` 末行；
  - `huixin-replay --mode full --report a.tsv` 与 `huixin-replay --mode full --holdout 0.2 --report b.tsv`
    的改动前/后四行汇总与 `commits/top1/rank0` 逐行对比（开工先各存一份）；
  - 启动耗时改动前后各 3 次 `%e s`；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b144.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `src/core/pinyin_core.cpp`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
