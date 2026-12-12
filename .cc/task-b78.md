# 任务：retype 可救回前三收口——28 条判因并抬 ≥5 条进前三（b78 第 2 轮，Closes #494）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第 1 轮从 12:11:55 跑到 12:56:46，用满 45 分钟墙钟（`scripts/supervisor.sh:94` 的 `timeout 2700`）、
272 条消息，全部花在 `/tmp` 里写离线模拟脚本：`src/` 零改动、`docs/verification/b78.md` 没写，
工作区是干净的，supervisor 按「未产出改动」出队（`.cc/failed.txt` 最后一行）。

第 2 轮只换顺序，不改目标：**先把 28 行判因表落盘，再改代码**，每步都落在工作区文件里，
不许用 `/tmp` 的自造模拟程序代替真实构建与真实回放。目标仍是 `savable_top3` 13 → ≥18。

## 已核实事实

- 语料只读：`~/.local/share/qingjian/records/input-log.jsonl`（1028710 字节，mtime 2026-12-10 23:13）。
- 本轮审查在独立 worktree 上自建自跑（main `6fdaae0`，`VERSION=0.2.50`，`./scripts/build.sh` 通过）：
  ```text
  $ ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --retype-audit | tail -2
  retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
  retype_audit_savable audited=143 savable=41 savable_top3=13
  退出码 0
  ```
- 名次口径：`tools/replay.cpp:1855` `retypeRank()` → `:1834` `probeRetype()`，拿**用户打错的那个串**
  （`before`）新建会话、`setLearningEnabled(false)` 后数名次（`:1913` `runRetypeAudit()`、
  `:1963` 累加 `savableTop3`、`:1993` 打汇总行）。所以 `--keys <after>` 出来的 0 名不算数
  （`--keys jianping` 给 `简评` 0，audit 给 4），判因一律用 `--keys <before>`。
- 28 条明细（本轮审查逐条复跑；前三名后括号是 `rule,source`，名次即 `--retype-audit` 的 `rank=`）：

  ```text
  lje        连接   r8  了{-,le} 乐{-,le} 勒{-,le}
  bfarw      并发   r17 办法认为{-,bfarw} 把发热{segment,bfarw} 把让我{segment,bfarw}
  gdong      滚动   r6  广东{-,gdong} 个东{segment,gdong} 到嗯{segment,gdong}
  gztai      工作   r10 工作台{-,gztai} 个在{segment,gztai} 固态{segment,gztai}
  tiez       贴纸   r4  帖子{-,tiez} 提额则{segment,tiez} 提额砸{segment,tiez}
  anzn       按住   r12 按照你{-,anzn} 啊牛奶{segment,anzn} 啊你怎{segment,anzn}
  bjiqi      编辑   r8  编辑器{-,bjiqi} 把机器{-,bjiqi} 笔记其{-,bjiqi}
  xiaojaui   小家   r22 小聚爱{swap,xiaojuai} 小聚{segment,xiaojuai} 啸聚{swap,xiaojuai}
  zuoyixa    做一下 r5  座椅啊{segment,zuoyia} 座椅{segment,zuoyia} 做一{segment,zuoyia}
  lduang     两段   r10 路段个{-,lduang} 力度昂{segment,lduang} 撸啊嗯{segment,lduang}
  jaishang   加上   r5  阿吉上{swap,ajishang} 阿吉{swap,ajishang} 啊{swap,ajishang}
  jai        家     r16 敬爱{-,jai} 就爱{-,jai} 紧挨{-,jai}
  shji       是     r19 设计{-,shji} 杀机{segment,shji} 书{segment,shji}
  ydao       引导   r5  遇到{-,ydao} 也到{-,ydao} 大哦{segment,ydao}
  xxibidui   详细   r10 信息比对{-,xxibidui} 细细比对{-,xxibidui} 徐熙比对{segment,xxibidui}
  tjai       添加   r18 太{segment,tai} 台{typo,tai} 胎{typo,tai}
  bejing     背景   r30 鹅颈{segment,ejing} 恶警{delete,ejing} 厄境{delete,ejing}
  zzengqiang 增强   r28 在增强{-,zzengqiang} 则增强{-,zzengqiang} 自增强{-,zzengqiang}
  pign       拼     r6  平{swap,ping} 凭{swap,ping} 瓶{swap,ping}
  yxji       优先级 r5  游戏机{-,yxji} 业绩{segment,yxji} 袭击{segment,yxji}
  shru       输入   r5  收入{-,shru} 书{segment,shru} 户{segment,shru}
  jaiquan    加权   r6  阿吉全{swap,ajiquan} 阿吉{swap,ajiquan} 啊{swap,ajiquan}
  jianc      检测   r5  检查{-,jianc} 吉安{segment,jianc} 见此{-,jianc}
  jping      简评   r4  酒瓶{-,jping} 橘皮嗯{segment,jping} 鸡皮嗯{segment,jping}
  dadap      达到   r28 打打牌{-,dadap} 大打破{-,dadap} 大大批{-,dadap}
  kaifjiad   开发   r7  开发加大{-,kaifjiad} 铠甲的{segment,kaifjiad} 开发家{segment,kaifjiad}
  shijk      时间   r11 时间可{-,shijk} 时即可{segment,shijk} 是集卡{segment,shijk}
  jaigou     架构   r5  啊机构{swap,ajigou} 阿吉{swap,ajigou} 啊{swap,ajigou}
  ```

- 名次分布：`4`×2、`5`×7、`6`×3、`7`×1、`8`×2、`10`×3、`11`×1、`12`×1、`16`×1、`17`×1、
  `18`×1、`19`×1、`22`×1、`28`×2、`30`×1。19 条的前三里带 `rule=segment` 碎词；
  9 条的头名来自别的解码串（`swap` / `delete` / `typo`），目标排在变体段之后。
- 已在前三的 13 条是**不许动的底线**（`rank=0`×10、`1`×2、`2`×1），例：`部署`（`--keys bnush` 第 3）、
  `机器`（`jiqi` 第 2）、`设置`（`shz` 第 2）。
- 第 1 轮在 `/tmp` 里离线试过「按（解码串, 规则）轮转候选头部」：能抬 5 条进前三，但同时把
  `部署` 2→3、`机器` 1→3、`设置` 1→3 压出前三。**这条只有模拟、没在真实构建上验证过**，
  只当方向参考，落地前后都要用真实 `--retype-audit` 逐条对比 41 条。
- 排序入口：`src/session_rank.cpp:1053` `SessionRanker::rank()`，`src/session_rank.cpp:1154`
  `learnedInsertPosition()`；解码宽解 `src/pinyin_core.cpp:1499` `wideDecoded()`，
  合法串判定 `src/pinyin_core.cpp:770` 起。学习垫分在 `--retype-audit` 里不生效，
  改动必须落在基础排序 / 解码通道。
- 当前 full / holdout（同 main、`build/m9-weights`）：
  ```text
  commits=2832 top1=0.978 top3=0.995 mrr=0.987 avg_rank=0.132 miss=4
  events=2836 top1_all=0.977 top3_all=0.994 mrr_all=0.985
  miss_parse=1 miss_dict=3 miss_truncated=0
  retype=189 retract=17
  （holdout 0.2）commits=558 top1=0.884 top3=0.943 mrr=0.918 avg_rank=0.701 miss=3
  ```
- `VERSION` 当前 `0.2.50`；本单改 `src/` 则必须同时 `0.2.51`。

## 要做

1. `docs/verification/b78.md` 的 §2 写 28 行判因表：一行一条，列 `before` / 目标 / 当前名次 /
   前三名（文本 + `rule` + `source`）/ 没进前三的直接原因（碎词占位、同串高频词占位、
   变体串段截断、通道缺失、评分差距等）。先机械填名次与前三名，再回填原因；不许合并行、不许少行。
2. 按表落地一处通用改动（一个机制或一个常量），至少 5 条从 `rank>2` 抬到 `rank<=2`，
   `savable_top3` 13 → ≥18。改动必须是通用规则（词频 / 通道权重 / 长度或切分惩罚），
   不许出现具体键串、具体汉字、具体词的条件分支。
3. 全量核对不许倒退：41 条可救回里原本 `rank<=2` 的 13 条，改动后一条都不许掉出前三；
   full / holdout 逐项不许比上面基线差。
4. 给出改动前后 `--retype-audit` 两行汇总与逐条名次变化（`before` / 目标 / 旧 → 新），
   进前三的条目单列。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- **不许在 `/tmp` 写候选模拟器或自造评测程序代替真实构建**：判据只认 `./build/huixin-replay`
  与 `./build/huixin-probe` 的原始输出。第 1 轮的 45 分钟就是这样耗光的。
- 不改 `tools/replay.cpp`（`--retype-audit` 口径与已有输出行一条不动），不改 `tests/`、`data/`、
  `build/m9-weights/`、`.github/`。
- 不改评测命令、门槛与分母口径（`commits` / `events` / `savable` 定义）。
- 不针对具体键值、具体汉字、具体词加特判；不按 `after` 反查词典或日志来「凑」名次。
- 不许只把 5 条抬上去而让 full / holdout 任何一项倒退；`full top3` 少 1 条即判否（2818 是底线）。
- 文档、注释、提交信息里不出现代理 / IDE 工具名，不写关闭关键字以外的无关内容。

## 交付物

- `src/` 一处改动 + `VERSION` `0.2.50` → `0.2.51`。
- `docs/verification/b78.md`，五节齐全，`## 3. 原始输出`（PR 正文自动摘这一节）至少包含：
  - 改动前后 `... --retype-audit | tail -2` 的两行汇总，退出码；
  - 41 条可救回的逐条名次前后对照：掉出前三的、进前三的逐条列，其余给计数；
  - `... --mode full --weights-dir build/m9-weights` 的 `commits=` / `events=` / `miss_*` / `retype=` 行；
  - `... --mode full --weights-dir build/m9-weights --holdout 0.2` 的 `commits=` / `events=` 行；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 与
    `./build/huixin-session-probe --cases tests/session/cases.tsv` 的汇总行；
  - `./build/huixin-perf-probe --log tests/replay/sample.jsonl --repeat 3` 三轮与 `worst_p99` 行
    （忙机需与 main 同机成对量，两列并排）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 产物名、`./scripts/check-deb.sh` 汇总行。
- `## 4. 结论` 按判据逐项核对，每项「是 / 否」并指向 §3 的具体行。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

墙钟 45 分钟（`scripts/supervisor.sh:94` 的 `timeout 2700`），构建最多 3 次。
前 10 分钟必须落下 28 行判因表；第 25 分钟前 `src/` 改动要编译通过；第 40 分钟前跑完全量
`--retype-audit` 与 full / holdout 对比并写进 `docs/verification/b78.md`。
到第 40 分钟 `savable_top3` 仍 <18 或任何一项倒退没修回来，就只交判死文档
（写清卡在哪一条、差多少），不要继续试。
