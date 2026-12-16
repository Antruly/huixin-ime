# 任务：简拼同键按「词频 / 拼音长度」归一排序（task-b175，Closes #721）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

issue #721（B124）：简拼同键候选沿用了全拼口径，`zg` 首条是「中国」而不是更常用的
「这个」。同键内要按「归一化词频 / 拼音长度^β」重排，学过的选择仍优先于静态序。
当前 main（`origin/main bbe8b4c`，`VERSION=0.3.41`）尚未修，现状实测如下。

## 已核实事实

以下均在 `origin/main bbe8b4c`（`VERSION=0.3.41`）的 `build/` 二进制上实测：

- 改造前 `./build/huixin-probe --keys zg | head -6`：
  `0 中国 / 1 这个 / 2 资格 / 3 主管 / 4 中共 / 5 最高`。
- 非回归锚当前实测（逐字节记下，改完必须一致）：
  - `./build/huixin-probe --keys sm | head -6` → `署名 / 什么 / 生命 / 说明 / 上面 / 睡眠`；
  - `./build/huixin-probe --keys sj | head -6` → `收集 / 时间 / 世界 / 设计 / 数据 / 手机`；
  - `./build/huixin-probe --keys zhongguo | head -3` → 首条 `中国`；
  - `./build/huixin-probe --keys shihou | head -3` → 首条 `时候`。
- `./build/huixin-jianpin-probe` 现为 `total=11 pass=11 fail=0`；
  `--list` 给 `zg/sm/sj` 的前两条为 `中国 这个` / `什么 生命` / `时间 世界`。
  注意 issue #721 正文写的「sm 什么 > 生命、sj 时间 > 世界」锚在 jianpin 探针（不挂用户词库）成立；
  `huixin-probe` 挂了用户词库，sm 首条现为「署名」。两个探针的现状都要保持，别把 sm 的
  「署名」首条当回归改掉。
- 简拼索引排序：`src/core/pinyin_core.cpp:480` `sortAbbrevForms()` 按 `prob` 降序、文本升序
  排 `AbbrevForm`；系统词库 `prob` 恒为 0，同键退化为 UTF-8 文本序。索引构造在
  `buildDictionaries()`（`src/core/pinyin_core.cpp:499` 起），简拼补档在 `:3125` 与 `:3728`
  两处读取 `abbrevIndex_`。
- 词频数据源现成：`huixin::languageModelFrequency(const libime::PinyinIME&, std::string_view)`
  （`src/core/smartset.h:104` 声明，`src/core/smartset.cpp:137` 实现），内部
  `ime.model()->singleWordScore(word)`，按 `kFrequencyLow=-8.0` / `kFrequencyHigh=-2.0`
  （`smartset.cpp:29-30`）归一化到 0–1；模型缺失或非有限值返回 0。
- issue #721 的模型实测表（0.3.31 量得，同一份 LM）：`zg` 前六 score 与字母数：
  中国 -2.83885/8、这个 -3.39767/5、资格 -4.12005/4、主管 -4.16355/4、中共 -4.20608/4、
  最高 -4.22684/4；β=0.3 时归一分值依次为 这个 .47330 > 中国 .46099 > 资格 .42656 >
  主管 .42185 > 中共 .41717 > 最高 .41489。β 可行区间约 (0.2438, 0.42)。
- 现有探针与构建脚本：`./scripts/build.sh`、`./scripts/build.sh --deb`、
  `./scripts/check-deb.sh build/huixin-ime_0.3.42_amd64.deb`、
  `./scripts/check-delivery.sh origin/main`；`huixin-probe` 挂用户词库，
  `huixin-jianpin-probe` 不挂；`docs/verification/b174.md` 可作验收文档格式样板。

## 要做

1. 简拼同键重排（只作用于「整串切不出音节、长度 2–6、命中简拼索引」的键，与
   `isAbbreviatedKeys()` / `kMinAbbrevKeys` / `kMaxAbbrevKeys` 同口径）：
   - 同一简拼键下的静态候选，按 `归一化词频 / 全拼字母数^β` 降序排，β 取 0.3，
     词频用 `languageModelFrequency` 口径（归一化 0–1；字母数取该词全拼读法去掉分隔符后的字母数）；
     同分时保留原文本升序，保证结果确定。
   - 只改简拼同键的静态相对顺序；全拼串、单音节串、带分隔符串、非简拼串的候选表逐字节不变。
   - 学习/全局权重、重打置顶、撤销抑制、上下文等既有通道仍排在静态序之上，不要硬钉第 1 条。
   - 不要引入每次按键读盘或大分配：按词缓存字母数/分值，或建索引时预算好，keyEvent 路径只查内存。
2. `zg` 验收序必须变成：`0 这个 / 1 中国 / 2 资格 / 3 主管 / 4 中共 / 5 最高`；
   `sm`、`sj` 在 `huixin-probe` 下保持上面记录的首六条，`zhongguo`、`shihou` 首条不变。
3. `VERSION` 第三位 +1：`0.3.41` → `0.3.42`（动了 `src/`）。
4. 补/改测试：`tools/jianpin_probe.cpp` 增加简拼归一序断言（至少 `zg` 前六顺序、`sm`/`sj` 首条不变），
   自检总数相应增加且全过；不改旧断言口径。
5. 新建 `docs/verification/b175.md`，按模板四节写全并贴原始输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`scripts/`、`.github/`、`CMakeLists.txt`（除非新增源文件必须注册；本任务不需要新增文件）、
  其它 `tools/*` 的行为与输出。
- 不改全拼/纠错/学习/智能候选的排序、JSON 口径与退出码；不改 `sortAbbrevForms()` 的学习词形前置口径。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：夹具放 `mktemp -d` 临时目录，贴输出时把 `$HOME` 路径改写成 `~` 并注明已脱敏。

## 交付物

- `src/core/` 改动（简拼同键归一排序）、`tools/jianpin_probe.cpp` 新断言、`VERSION` 升到 `0.3.42`。
- `docs/verification/b175.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - 改造后 `./build/huixin-probe --keys zg | head -6`、`--keys sm | head -6`、`--keys sj | head -6`；
  - `./build/huixin-probe --keys zhongguo | head -3`、`--keys shihou | head -3`；
  - `./build/huixin-jianpin-probe` 末行（新总数全过）；若加了 `--list` 基线，贴 `diffs=0` 行；
  - 简拼学习回归：带权重目录的 `huixin-jianpin-probe --weights <目录>` 原样输出，证「学过的选择优先于静态词频」；
  - `./scripts/build.sh --deb` 汇总行、`./scripts/check-deb.sh build/huixin-ime_0.3.42_amd64.deb` 末行、
    `./scripts/check-delivery.sh origin/main` 无输出说明；
  - `cat VERSION`。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 20 轮，构建最多 3 次。第 3 次 Bash 前写出 `docs/verification/b175.md` 骨架，第 10 轮前改过
`src/core/` 与 `tools/jianpin_probe.cpp`。禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b175.md` 骨架**（节标题 + 口径写满），再动 `src/`。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
