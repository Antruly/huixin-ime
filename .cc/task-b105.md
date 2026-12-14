# 任务：rank=4 的少键串进前 3（b105，Refs #647 / #496）

closes: no

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#496` 的 retype 审计里 `savable_top3` 现在是 38（目标 ≥40），`savable` 61 不变。
第 4 轮（`7b2a48f`，PR #645）已经消掉 full 侧位移、保住 35 → 38，但 7 条目标串卡在第 4 名，
差 2 条就到门槛。本轮只做一件事：从这 7 条里挑一类，让至少 2 条进前 3。

## 已核实事实

`origin/main = 7b2a48f`（`VERSION` = 0.3.18）。下面是审查侧在冻结数据根下用
`./build/huixin-replay --retype-audit` 现跑出来的原始输出（`XDG_DATA_HOME` 指向只含
`huixin/learning/weights.tsv` 的拷贝，`--weights-dir` 指同一份，`--log` 同一份 `input-log.jsonl`）：

```text
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=61 savable_top3=38
```

落在第 4 名的 7 条（`rank` 0 起算）：

```text
retype bucket=redo     before=gdong     after=gundong     keys=gundong     text=滚动   rank=4
retype bucket=redo     before=henxiang  after=hengxiang   keys=hengxiang   text=横向   rank=4
retype bucket=redo     before=lduang    after=liangduan   keys=liangduan   text=两段   rank=4
retype bucket=redo     before=shanc     after=shangchuan  keys=shangchuan  text=上传   rank=4
retype bucket=redo     before=xxibidui  after=xiangxi     keys=xiangxi     text=详细   rank=4
retype bucket=redo     before=yixiea    after=yixia       keys=yixia       text=一下   rank=4
retype bucket=redo     before=zhenyi    after=zhengyi     keys=zhengyi     text=争议   rank=4
```

其余 16 条在第 5 名以后，本轮不管：`yxji` 5、`jianc` 8、`bjiqi` 8、`kaifjiad` 8、`lje` 9、
`gztai` 10、`shijk` 11、`anzn` 12、`shji` 16、`jai` 16、`bfarw` 17、`tjai` 18、`xiaojaui` 22、
`bnush` 27、`dadap` 28、`bejing` 30。

## 判因起点（先自己确认，别照抄）

- `src/core/correction.cpp` 的 `isMissingSyllableTail()`：片段是合法音节（`zhen`/`hen`/`shan`）
  或不在任何音节开头（`mk`）时一律判「不缺键」，于是 `zhenyi`/`henxiang`/`shanc` 这类
  **音节内少一个字母**的串拿不到补全路径，回落到 DP 解码，目标落在第 4。
- `gdong`/`lduang` 是首音节只剩首字母，`yixiea` 是多一个字母；它们走 `appendSegmentCandidates`
  或宽松回捞，具体落到哪一路用 `huixin-probe --keys <串>` 的 `rule=` 字段确认
  （`rule=segment` 走切分组，`rule=-` 走宽松组）。
- 第 4 轮把首部缺键整段跳过（`headMissing` 时 `return`），本轮若要动首部补全，必须证明
  不会把 `gdong`/`lduang` 这类串的既有名次弄差。

先跑一遍这 7 个串的 `huixin-probe --keys`，把每条目标的实际名次与 `rule=` 写进文档 §2，
再决定动哪一类；不要拿「第 4 名」当唯一线索直接调排序分。

## 要做

1. 在文档 §2 写清 7 条各自的解码通道与名次（`--keys` 实测）。
2. 只挑**一类**落地最小改动（建议：`isMissingSyllableTail` 对「合法音节但少一个字母」这一类
   给出受限的补全，或对尾部补全路径的落位收一个常数），不改召回面、不动权重表。
3. 每步都要有单串复跑证据，别一次改五处再量。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `pinyin_core.cpp`、学习权重、名额常量、`tests/`、`.github/`、`data/`。
- 不许按具体键串写特判分支、不许把目标词写进 typo 表或权重表。
- 不留调试残留：不许 `getenv` / `fprintf` / 环境变量开关进 `src/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名，不写本机绝对路径。
- 不做首键缺失类（`shji` / `bnush`）与整串重排类。

## 交付物

- `src/core/correction.cpp` 的改动 + `VERSION`（开工 `cat VERSION` 现读，第三位 +1）。
- `docs/verification/b105.md`，`## 3. 原始输出` 必须有：
  - 冻结命令下改前/改后 `retype_audit_savable` 两行（改前 `savable=61 savable_top3=38`）；
  - 7 条目标串改前/改后的 `--keys` 名次逐条；
  - `--report a.tsv`（main 侧同窗口）与 `--report b.tsv`（本分支）+ `--report-diff`
    的 `moved=` / `moved_out_of_top3=` / `a_top1` / `b_top1` / `a_top3` / `b_top3`，full 与
    `--holdout 0.2` 各一组；
  - 21 个既有探针的 `total=` 行；`./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对验收点；`## 5. 口径` 写清冻结权重、同一时间窗、两侧各自完整构建。

**硬门槛（缺一条按未达标结案，写清卡在哪）**：

- `savable_top3` ≥ 40，`savable` 61 不减；
- full 侧 `moved_out_of_top3=0`，`duoguimk`/`quge` 名次与 main 相同；
- 第 4 轮已变好的七条不许退：`ydao` 1、`jping` 1、`shru` 2、`gdong` 4、`lduang` 4、`xxibidui` 4、`shji` 16；
- 21 组探针 `total/pass` 与 main 逐项相同。

## 预算

最多 6 轮，构建最多 4 次。

**第 3 次 Bash 之前先写出 `docs/verification/b105.md` 骨架**（六节标题 + 口径写满），
第 8 次工具调用之前改过 `src/`。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，
代码连同工作区一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
