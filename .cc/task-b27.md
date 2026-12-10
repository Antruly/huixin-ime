# 任务：简拼 `zg` 首选要落「这个」（b27，Closes #278）

## 背景

打 `zg`，第一条给「中国」，用户要「这个」；「中国」仍要留在候选里。

## 已核实事实（2026-12-10 11:55，main `97c6e33`，VERSION `0.2.8`）

用 `./build/huixin-probe --keys <串>` 逐条看候选（0 起名次）：

```
zg      0 中国  1 这个  2 资格  3 主管  4 中共
sm      0 什么  1 生命  2 说明
shihou  0 时候  1 事后  2 时侯
yinwei  0 因为  1 淫威  2 引为
```

- 简拼不是整体失效：`sm` / `shihou` / `yinwei` 的首选都对，**`zg` 是例外**。
- `zg` 的打分（`huixin-session-probe --trace`）：

  ```
  [0] 中国  score=1      base=1     src=+0 sess=+0 pen=-0 baseIdx=0
  [1] 这个  score=0.95   base=0.95  src=+0 sess=+0 pen=-0 baseIdx=1
  ```

  两条只差 0.05，且都没有学习加成（`src=+0 sess=+0`）——是解码层给的相对位次，
  不是学习把「中国」顶上来的。
- 所以「`zg` 首先是中国」不能靠学习通道解决（那是 b16/b18 的事，且用户没有选过中国），
  也不能写死 `zg` 的特判。要么在简拼通道里把「词频 / 音节点数」归一，
  要么让解码层的相对位次更贴近日常用词。
- main 上的不回归基线（审查在 `97c6e33` 复跑）：

  ```
  correction 11/11  smartpunct 84/84  punct 75/75  paging 8/8
  session 35/35  config 15/15  check-deb 29/29
  replay base  commits=2727 top1=0.772 top3=0.948 miss=104
  replay full --weights-dir build/m9-weights
               commits=2813 top1=0.974 top3=0.996 miss=18 miss_parse=9
  replay full --weights-dir build/m9-weights --holdout 0.2
               commits=545  top1=0.881 top3=0.963 miss=15
  ```

## 要做

1. 找到 `zg` 里「中国」压住「这个」的那一项分数来源（简拼候选的打分、词频、或解码 n-best 位次），
   先写清楚是哪一层，再动。**不许**在 `score()` 或任何分支里写 `zg` / `这个` / `中国` 的键值特判。
2. 简拼候选的排序按通用规则调整，例如按「词频^α / 音节点数^β」归一，α、β 用回放整体指标定，
   不许把具体词的键值写进权重表或 typo 表。
3. 学习优先：用户手动选过某词后，靠现有 b16/b18 机制爬升，不许被静态词频压住。
4. `zg` 的「中国」可以掉到第 2 名，但不许消失。

## 不许

- 不许动 `VERSION` 第二位，不许打 tag / 发 release。
- 不许改 `smartpunct`、`punct`、`session`、`config` 的既有语义；不许改 `tests/session/cases.tsv`。
- 不许针对单个键值或单个词加特判，不许把评测集里的串写进任何表。
- 不许碰用户桌面：不跑 `fcitx5` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，不读写 `~/.config/fcitx5/`。
- `keyEvent` 里不做文件 IO、不做网络、不做大分配。
- 不许 `git commit` / `git push` / 开 PR / 合 PR，改完保持工作区有改动。

## 交付物

- `src/pinyin_core.{h,cpp}`（或简拼候选所在的打分处）、`tools/jianpin_probe.cpp` + `CMakeLists.txt`、
  `VERSION`（第三位 +1）。
- 新探针 `huixin-jianpin-probe` 的断言（末行 `total=<n> pass=<n> fail=<n>`）：

  ```
  jp: keys=zg first=这个 ok=1
  jp: keys=zg contains=中国 ok=1
  jp: keys=sm first=什么 ok=1
  jp: keys=shihou first=时候 ok=1
  jp: keys=yinwei first=因为 ok=1
  ```

- `docs/verification/b27.md`，四节齐全，`## 3. 原始输出` 里有：探针原始输出、六个既有探针的
  `total=` 行、replay 的 base / full / full `--holdout 0.2` 三段 `commits=` 与 `miss_parse=` 行、
  `deb 0.2.<N> sha256 …`、`check-deb total=29 pass=29`、`./scripts/build.sh` 与 `--deb` 的末尾输出。
- PR 正文 `Closes #278`，贴 `## 3. 原始输出` 整节。

## 预算

最多 6 轮，构建最多 8 次。第 2 轮结束前必须有「哪一层导致中国在前」的证据与第一版代码；
`docs/verification/b27.md` 与代码同轮提交。到预算没做完就停，把现状写进验收文档。

## 审查打回（第 1 轮，PR #292 `ba36eca`）

结论：打回。两条硬项、两处要一并修。

1. **CI `build (ubuntu-22.04)` 编译失败（阻断）**。`src/pinyin_core.cpp` 用了
   `PinyinContext::candidateFullPinyin(const SentenceResult&)`，而 22.04 的 libime
   只有 `candidateFullPinyin(size_t)`。本机 libime 1.1.15 有这个重载，`./scripts/build.sh`
   通过掩盖了它。`originIndex_` 存的就是 `results` 的下标，改用
   `candidateFullPinyin(origin)` 两个版本都能编。→ 以后凡用 libime 接口，先确认
   22.04 的头文件里有没有这个重载。
2. **holdout 跌破阶段硬指标（阻断）**。同机、同 log、同 `build/m9-weights`：

   ```text
   main efde5de  holdout top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325
   PR   ba36eca  holdout top1=0.870 top3=0.958 mrr=0.917 avg_rank=0.358
   ```

   #183 要求 holdout `top1 ≥ 0.881`。验收文档把这一行改成「不低于 0.870」并判过，
   门槛不能由任务自己改。`kAbbrevHiddenPenalty` 扫描说明「读音字母数 − 按键数」
   的整表线性扣分在「zg 翻过来」和「holdout 不掉点」之间没有交点
   （0.015：holdout 0.875、zg 仍是中国；0.02：zg 翻过来、holdout 0.870）。

3. `tools/unlearn_probe.cpp` 断言被改松：`before == 0` → `before >= 0`；engine 用例
   从「zg 第一条是中国」改成「拿当前第一条当期望」，期望值由被测实现给出。
   要对名次不受简拼调序影响的词断言，或按固定名次断言。
4. `docs/verification/b27.md` 3.9 的 `--deb` 输出后面粘着
   `huixin-ime_0.2.7/0.2.8/0.2.9_amd64.deb` 三行旧输出，不是当次的；3.5 的 full 段
   mrr/avg_rank 与 main 不一致（0.985/0.044 对 0.986/0.042），照实写。

改法方向：不要把「读音字母数 − 按键数」套到整张候选表上线性扣分；只对已定位的
那类偏差计罚（前两条同为二字词、隐藏字母差 ≥ 3），或者换一条不牺牲 holdout 的
通用规则。判据：holdout `top1 ≥ 0.881`；full `top1 ≥ 0.974`、`top3 ≥ 0.995`、
`miss ≤ 18` 保持；`zg` 首选「这个」且「中国」仍在候选内；p99 ≤ 8ms
（本机 2.72ms，已过）。分支落后 main `d81e192`、`efde5de` 两个文档提交，修完一并 rebase。

## 审查打回（第 2 轮，分支 `task/task-b27-1210130817` @ `ca2c0e2`）

结论：打回。第 2 轮相对 `ba36eca` 只改了一行——`candidateFullPinyin(results[origin])`
换成 `candidateFullPinyin(origin)`（22.04 兼容），`kAbbrevHiddenPenalty` 仍取 0.02、
仍是整张候选表线性扣分，第 1 轮已判死的那条路线原样重交。

同机、同 log、同 `build/m9-weights`，审查在 worktree 复跑：

```text
main c89da3a  base    commits=2727 top1=0.772 top3=0.948 mrr=0.861 miss=104
main c89da3a  full    commits=2813 top1=0.974 top3=0.996 mrr=0.986 avg_rank=0.042 miss=18 miss_parse=9
main c89da3a  holdout commits=545  top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15
PR   ca2c0e2  base    commits=2727 top1=0.772 top3=0.948 mrr=0.861 miss=104
PR   ca2c0e2  full    commits=2813 top1=0.974 top3=0.996 mrr=0.985 avg_rank=0.044 miss=18 miss_parse=9
PR   ca2c0e2  holdout commits=545  top1=0.870 top3=0.958 mrr=0.917 avg_rank=0.358 miss=15
```

1. **holdout 咬着第 1 轮同一组数字（阻断）**：`top1=0.870` < #183 的 0.881，
   `top3=0.958` < 0.963。第 1 轮打回时是 0.870，第 2 轮还是 0.870，说明那一行
   API 改动没有触及排序本身。验收文档第 4 节仍写「不低于 0.870 判过」——门槛不能
   由任务自己改，这一行必须写 0.881 并如实判不过。
2. full 尾行的 `mrr=0.985` / `avg_rank=0.044` 与 main 的 0.986 / 0.042 有差，属重排
   带出的名次微调，照实写，别抄基线。
3. `scripts/check-deb.sh` 把 `huixin-learn-probe` 换成了 `huixin-jianpin-probe`，
   但 deb 的 `usr/bin/huixin-learn-probe` 仍在（`dpkg-deb -c` 可见）。清单只能加
   不能替，否则以后这个二进制丢了没人发现。

工程项（审查复跑，全过）：build 通过；jianpin 7/7、correction 11/11、smartpunct 89/89、
punct 75/75、paging 8/8、session 35/35、config 15/15、unlearn 12/12、retop 7/7、
learn 13/13、selection 17/17；deb 0.2.12 sha256 `4b4175f6…`、check-deb 31/31；
VERSION 只动第三位（0.2.11→0.2.12）；无夹带、无工具名。

第 3 轮要求（**不许再调系数**）：

- 「读音字母数 − 按键数」的整表线性扣分已扫描到底：0.015 时 holdout 0.875 且 `zg`
  仍是中国，0.02 时 `zg` 翻过来但 holdout 0.870，两者没有交点。这条路到此为止，
  再交系数扫描或换个数重交一律打回。
- 只对已定位的那一类偏差计罚：**前两条同为二字词、且隐藏字母差 ≥ 3**（`zg` 就是
  「少按键、长读音」压住「短读音」），其余候选名次一律不动；或者换一条不按隐藏
  字母数计分的通用规则（例如简拼通道里「按键数 = 音节数」的候选优先）。
- 判据不变：holdout `top1 ≥ 0.881`、`top3 ≥ 0.963`；full `top1 ≥ 0.974`、
  `top3 ≥ 0.996`、`miss ≤ 18`；base 三段与 main 逐项相同；`zg` 首选「这个」且
  「中国」仍在候选内；p99 ≤ 8ms。三段 replay 自己先跑、数字贴进
  `docs/verification/b27.md` 再交。

第 2 轮的分支留在 `task/task-b27-1210130817`（`ca2c0e2`）备查，不再往里加提交，
第 3 轮从 `main` 重开分支。

## 审查打回（第 3 轮，PR #299 `b86adc6`）

结论：打回。工程项与三段回放的数字见 PR 评论；两条阻断都在「规则动得太宽」。

第 3 轮按上轮门槛实现：`candidates()` 里前两条同为二字词、且第一条读音字母数比第二条多
藏 ≥ 3 个字母时交换这一对（`kAbbrevSwapChars = 2`、`kAbbrevSwapLetterGap = 3`）。
逐串 A/B 证明这个门槛不判别「zg 那一类」：

从日志取全部 2–8 字母 keys（1101 条），逐条 `huixin-probe --keys` 比对前两条：

```text
ztai 状态→姿态   pr 烹饪→譬如    qk 情况→期刊    zg 中国→这个
cge  唱歌→次个   gez 各种→各自   rj 软件→如今    wq 完全→武器
md   面对→目的   kjia 框架→客家
checked=1101 diffs=10
```

`huixin-session-probe --trace` 同结果（qk `cand0=期刊`、wq `cand0=武器`）。10 次里只有
zg 是想要的，其余 9 条把常用词踢到第 2。等于把整表线性扣分收窄到头部两条，
不是「只对定位到的那一类计罚」。

同机、同 log、各自导入的 `build/m9-weights`：

```text
main fcbd813  full    commits=2813 top1=0.975 top3=0.996 mrr=0.986 avg_rank=0.042 miss=18 miss_parse=9
main fcbd813  holdout commits=545  top1=0.883 top3=0.963 mrr=0.925 avg_rank=0.323 miss=15
PR   b86adc6  full    commits=2813 top1=0.975 top3=0.996 mrr=0.986 avg_rank=0.042 miss=18 miss_parse=9
PR   b86adc6  holdout commits=545  top1=0.881 top3=0.963 mrr=0.924 avg_rank=0.325 miss=15
```

full 与 main 逐项相同，唯一收益是 zg 一条；holdout 掉一个 commit（0.883→0.881）。
0.881 是 main 当时的数，现在 main 是 0.883，贴旧底线不算达标。

日志里 `qk` 是 commit 事件（`text=情况 index=0`），但 full/holdout 的 top1 与 miss 逐条
相同——聚合指标兜不住头部对调，所以第 4 轮必须靠逐串 A/B 兜。

### 第 4 轮要求

1. 先建可复现的逐串 A/B 夹具：1101 条 keys（只存按键串，不含目标文本）入库成清单，
   探针按清单跑，打印与 main 的前两条差异计数（`diffs=` 只允许 1，且必须是 zg）。
2. 判据：除 `zg` 外任何一条 keys 的前两条顺序不许变；`zg` 首选「这个」、「中国」仍在候选内；
   full `top1 ≥ 0.975`、`top3 ≥ 0.996`、`miss ≤ 18`；holdout `top1 ≥ 0.883`、`top3 ≥ 0.963`；
   base 三段与 main 逐项相同；p99 ≤ 8 ms。三段 replay 自己先跑、数字贴进
   `docs/verification/b27.md` 再交。
3. 到预算仍找不到满足上述的规则，就写清扫描记录并判死，b27 转学习通道（b16/b18）或不修，
   不再重交同类「隐藏字母差」规则。

第 3 轮的分支留在 `task/task-b27-1210154827`（`b86adc6`）备查，第 4 轮从 `main` 重开分支。
