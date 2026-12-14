# 任务：简拼同键按「词频 / 拼音长度」归一排序——`zg` 首条换成「这个」（b124，Closes #721）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

产品规则（用户定死的口径）：简拼候选不许沿用全拼口径打分，同键内按「词频^α / 拼音长度^β」归一，
高频双字词要压过专有名词；学过的选择优先于静态词频。

现在系统词库词形进简拼表时 `AbbrevForm.prob` 实际恒为 0（`trie->foreach` 回调给的 `prob` 在
`/usr/share/libime/sc.dict` 上实测每条都是 0），`sortAbbrevForms()` 的 prob 分支形同虚设，同键顺序退化成
UTF-8 文本升序。实测（`origin/main = 624659d`，`VERSION = 0.3.31`）：

```
$ ./build/huixin-probe --keys zg | head -3
0	中国	correction=false	rule=-	source=zg
1	这个	correction=false	rule=-	source=zg
2	资格	correction=false	rule=-	source=zg

$ ./build/huixin-probe --keys sm | head -2
0	什么	correction=false	rule=-	source=sm
1	生命	correction=false	rule=-	source=sm
```

「中国」当首条只是因为「中」(U+4E2D) 的 UTF-8 字节序小于「这」(U+8FD9)，与频率无关。
按语言模型的绝对词频，中国（-2.83885）也确实高于这个（-3.39767），所以**只填 prob 不改公式仍换不掉首条**，
必须叠加长度归一。

## 已核实事实

- `src/core/smartset.cpp:137-150`：`double languageModelFrequency(const libime::PinyinIME &ime, std::string_view word)`，
  内部 `ime.model()->singleWordScore(word)`，按 `kFrequencyLow = -8.0` / `kFrequencyHigh = -2.0`
  （`smartset.cpp:29-30`）线性归一到 0–1；模型缺失或空词返回 0。备用集那一路已在用（`smartset.cpp:258-263`、
  `src/fcitx5/huixin.cpp:1099`），是仓库里现成的真实词频数据源，不许另造词频表。
- 同一份模型（`/usr/lib/x86_64-linux-gnu/libime/zh_CN.lm`，本机）上 `zg` 前六的原始分：
  中国 -2.83885、这个 -3.39767、资格 -4.12005、主管 -4.16355、中共 -4.20608、最高 -4.22684。
  `sm`：什么 -3.13395、生命 -3.71470。`sj`：时间 -3.05350、世界 -3.25876。
- `src/core/pinyin_core.h:48-58`：`struct AbbrevForm { std::string text; float prob = 0.0f; bool learned = false; bool promote = false; int rank = 0; }`。
- `src/core/pinyin_core.cpp:476-489`：`sortAbbrevForms()` 先比 `prob` 降序、再比 `text` 升序，随后按文本去重。
- `src/core/pinyin_core.cpp:499`：`const auto *trie = dict->trie(libime::PinyinDictionary::SystemDict);` 是取系统词库的入口；
  `:505` 起 `trie->foreach([&chars, &index, &abbrev, &seen, trie](float prob, std::size_t len, std::uint64_t pos) {…})`
  的回调参数 `prob` 实测恒 0，**不要拿它当词频**。
- `src/core/pinyin_core.cpp:552`：系统词形入表点 `abbrev[abbrevKey].push_back(AbbrevForm{word, prob});`。
- `src/core/pinyin_core.cpp:563`：`buildDictionaries()` 末尾整表重排一次。
- `src/core/pinyin_core.cpp:1556-1567`：学习词形入表 `AbbrevForm{target, w, true, promote, rank}`，之后整表重排；
  `promoteMinWeight()` 在 `:700`。学习优先的语义不许动。
- `src/core/pinyin_core.cpp:330`：`kMaxAbbrevSupplements = 128`。
- `huixin-jianpin-probe` 现成能力：`--list <keys>`、`--baseline <tsv>`、`--dump <tsv>`；`tests/jianpin/keys.txt`
  1101 行，2026-12-15 本机 `--dump` 也是 1101 行、exit=0。
- 长度归一的可行区间是本机按上表实算的：`这个 > 中国` 要求 β > 0.2438，`这个 > 资格` 要求 β < 0.7651，
  `中国` 保持前 3 要求 β < 约 0.42。**取 β = 0.3**，此时 zg 期望次序是
  这个 / 中国 / 资格 / 主管 / 中共 / 最高。别自己另调 α、β 去凑，先把这组数跑出来对齐。
- 全拼候选不走 `abbrevIndex_`：`zhongguo` 首条「中国」、`zhege` 首条「这个」由解码器给，本单不许碰。

## 要做

1. 给系统词库词形的 `AbbrevForm.prob` 填「归一化词频 / 字母数^β」：
   `prob = languageModelFrequency(ime, word) / pow(字母数, 0.3f)`，`字母数` 取该词全拼拼音里 ASCII 字母的个数
   （撇号不计；`pinyin` 变量就在同一回调里，直接数即可）。β 写成具名常量并加注释说明取值依据。
   `learned` / `promote` / `rank` 保持原值，学习词形的 prob 仍是权重 `w`（不许被新公式改写）。
2. 排序判据不动：继续用 `sortAbbrevForms()`（prob 降序、同 prob 文本升序、按文本去重）。
3. 新建 `tools/jianpin_freq_probe.cpp`，target `huixin-jianpin-freq-probe`，只链 `huixin_core`，
   输出沿用现有探针格式（每行 `PASS\t<名字>\t…`，末尾 `total=N pass=N fail=0|…`，退出码 0/1）。断言：
   - `zg` 前 3 恰为 这个 / 中国 / 资格（逐条比对文本）；
   - `zg` 前 10 的 prob 单调不增；
   - `sm` 首条 = 什么、`sj` 首条 = 时间（同为 2 字母，长度归一不改变它们的次序）；
   - `zhongguo` 首条 = 中国、`zhege` 首条 = 这个（全拼侧零变化）；
   - 学习优先：`build/` 下造夹具（`learning/weights.tsv`，`zg → 资格 1.0000`，9 列格式照 `global_learner.cpp:1447-1470`），
     重新构造后 `zg` 首条是学习过的词（静态词频不许压过学习选择）；
   - 空数据根（`build/` 下空目录）构造不崩、候选表与不带学习数据时一致。
4. `CMakeLists.txt` 补 target 与 `install(TARGETS ...)`。
5. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别抄本单的 0.3.31）。
6. `docs/verification/b124.md` 必须有 `## 3. 原始输出`。

## 不许

- 不许自造词频表、不许往 `data/` 加词频文件、不许解析 libime 二进制词典；词频只走
  `languageModelFrequency()` / `ime.model()->singleWordScore()`。
- 不许用 `trie->foreach` 的 `prob` 参数当词频（实测恒 0）。
- 不许改学习逻辑（`loadLearnedAbbrev()`、`promoteMinWeight()`、`global_learner.*`）、
  不许改 `sortAbbrevForms()` 的判据、不许改 `kMaxAbbrevSupplements`。
- 不许改全拼候选、宽松回捞（`appendLooseCandidates`）、`decodeWide`、纠错与标点任何一处。
- 不许改既有探针的期望值来让它们变绿；某个探针红了先收窄改动，再解释原因。
- 不写盘、不建目录、不加锁；不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；
  不改 `~/.config/fcitx5/`、`~/.local/share/huixin/`。
- 不提交、不推送、不开 PR；改完保持工作区有改动即可。

## 交付物

- `src/core/pinyin_core.cpp`（prob 公式 + β 常量与注释）。
- `tools/jianpin_freq_probe.cpp` + `CMakeLists.txt` 的 target 与 install。
- `VERSION`。
- `docs/verification/b124.md`，`## 3. 原始输出` 必须贴：
  - `./build/huixin-jianpin-freq-probe` 全量输出；
  - `./build/huixin-probe --keys zg | head -10`、`--keys sm | head -3`、`--keys sj | head -3`、
    `--keys zhongguo | head -3`、`--keys zhege | head -3`；
  - **1101 键全量对照**：改动前后各 `--dump` 一份（先建夹具目录、再 `--dump`），`diff` 的完整原始输出，
    并列出变化键数；对每个变化键给出新旧首条的 `singleWordScore` 与字母数（证明换上去的那条确实更「高频/短」）；
  - `./build/huixin-jianpin-probe --list tests/jianpin/keys.txt --baseline <改动前 tsv>` 的汇总行；
  - `huixin-session-probe --cases tests/session/cases.tsv`、`huixin-config-probe --cases tests/config/cases.tsv`、
    `huixin-phrase-probe`、`huixin-xrep-probe`、`huixin-learn-probe`、`huixin-assemble-probe`、`huixin-punct-probe` 的尾行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 最后一行、`./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条核对验收点；`## 5. 遗留` 写清没覆盖到的部分（三字以上简拼、α/β 的进一步调参空间）。

## 预算

最多 30 轮，构建最多 5 次。

**第 3 次 Bash 之前先写出 `docs/verification/b124.md` 骨架**（节标题写满），**第 8 次 Bash 之前必须已经改过
`src/core/pinyin_core.cpp`**。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
