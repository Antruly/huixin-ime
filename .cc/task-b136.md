# 任务：度量口径固化——一条命令出全套原始输出（b136，Refs #767）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

复核侧每轮都要手工拼同一套命令，数字口径跟着写的人变：b99 因 `weights.tsv` 被改写致口径漂判废、
b119 的 `avg_rank` 0.106 是 `commits=2826` 旧分母、b134 要另测「干净数据根口径」、b119 §3.5 要同时贴
`events==0/1` 两种报表数。回放日志还在旧品牌目录，学习表在新目录，两处都手写绝对路径。本单把这些收进一条命令。

## 已核实事实

- 数据根两处，都实测过：

  ```text
  $ wc -l ~/.local/share/qingjian/records/input-log.jsonl ~/.local/share/huixin/learning/weights.tsv
     3670 /home/zwy/.local/share/qingjian/records/input-log.jsonl
     2074 /home/zwy/.local/share/huixin/learning/weights.tsv
  $ md5sum ~/.local/share/qingjian/records/input-log.jsonl ~/.local/share/huixin/learning/weights.tsv
  834027700d419afe7e6eb0dd357f6767  /home/zwy/.local/share/qingjian/records/input-log.jsonl
  5eed26deded98aee0c19dc1ff9edf8fc  /home/zwy/.local/share/huixin/learning/weights.tsv
  ```

- 学习根规则在 `src/core/platform.h:11`：`$XDG_DATA_HOME/huixin`，缺省 `~/.local/share/huixin`；
  `tools/import_core.cpp:68-72` 同一套。回放日志不在这个根下（`qingjian` 是旧品牌目录），
  所以 `--log` 必须能显式覆盖，不能只靠 `XDG_DATA_HOME` 推。
- 现有脚本：`scripts/build.sh`、`check-deb.sh`、`check-core-purity.sh`、`check-delivery.sh`、`review-gate.sh`，
  没有度量入口。`scripts/check-deb.sh` 用法是 `check-deb.sh <deb 路径>`，退出 0/1/2。
- 工具与参数（都在 `CMakeLists.txt` 里，已确认签名）：
  - `huixin-import --from <learning 目录> [--to <root>] [--replace]`（`tools/import.cpp:2-3`，产物 `<root>/learning/weights.tsv`）
  - `huixin-replay --log <jsonl> --mode full [--weights-dir <root>] [--holdout 0.2] [--report <tsv>] [--retype-audit]`
  - `huixin-perf-probe --log <jsonl> --repeat 3`
  - `huixin-session-probe --cases tests/session/cases.tsv`
  - `huixin-probe --keys <串>`
- `docs/verification/b135.md` §3.3 的 24 键固定为：
  `nihao women jintian gongzuo xiexie shijian zhongguo panduan huixin shurufa beijing tongxue kaifa wancheng xiangmu diaoshi ruanjian ceshi wangluo xitong anquan sudu tishi wenzhang`
  （24 个，本轮把它落到 `tests/smoke/keys.txt`，一行一个，顺序不变）。
- `docs/verification/b119.md` §3.5 证明报表有两种分母口径（全行 vs 候选通道 `events==1`），
  第 7 列 `full_rank`、第 8 列 `events`；`huixin-replay --report-diff` 是唯一允许的比名次手段。

## 要做

1. 新增 `tests/smoke/keys.txt`：上面 24 个键，一行一个，顺序照抄，末尾无空行。
2. 新增 `scripts/measure.sh`，参数 `--log <jsonl>`、`--weights-root <dir>`、`--out <md>`、`--keys <file>`：
   - 缺省 `--weights-root` 按 `platform.h` 规则解析；缺省 `--log` 用 `~/.local/share/qingjian/records/input-log.jsonl`；
     缺省 `--out` 写 `build/measure.md`；缺省 `--keys` 用 `tests/smoke/keys.txt`。
   - 开跑前打印并校验：`git rev-parse HEAD`、`VERSION`、`uptime`、`/proc/pressure/cpu`、`/proc/pressure/io`、
     两个数据路径的存在性 + 字节数 + 行数 + `md5sum`。任一缺失：打一行 `measure: 缺 <路径>`，退出 2。
   - 顺序执行并逐节把**原始输出**写进 `--out`：`build.sh` → `--import --from <weights-root>/learning --to <临时目录>`
     （**不许写到真实 `learning/`**）→ `replay --mode full --weights-dir <临时目录>` → 同一权重 `--holdout 0.2` →
     `perf-probe --repeat 3` → `session-probe` → `replay --retype-audit` → 24 键逐个 `--keys | md5sum` →
     `build.sh --deb` → `check-deb.sh build/huixin-ime_<VERSION>_amd64.deb`。
   - 每节标题形如 `#### 3.N <步骤名>`，正文一个 ```text 围栏，贴原样输出（不裁剪、不重排）。
   - 任一步非零：写 `MEASURE_FAILED=<步骤名>` 到 `--out` 末尾并退出 1，后续步骤不跑。
   - 全过：`--out` 末尾写 `MEASURE_DONE=1`，打印 `measure: ok -> <out>`，退出 0。
3. `docs/DEVELOPMENT-PROCESS.md` §4 门禁表的「名次位移清单」一行补一句：两侧基线都先用
   `./scripts/measure.sh --out <a.md>` / `--out <b.md>` 取数，再 `--report-diff` 比。
4. `docs/verification/b136.md` 按模板写，`## 3. 原始输出` 贴本机真跑一次 `build/measure.md` 的关键节原文
   （至少：开跑前那段环境、`full` 汇总行、`holdout` 汇总行、`perf` 的 `worst_p99` 行、`session` 的 `total=38` 行、
   24 行 md5、`check-deb` 的 `total/pass` 行），`## 4. 结论` 逐条核对本单验收。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不写真实学习表：`--import` 的输出必须落到 `mktemp -d` 的临时目录，跑完删掉；
  跑前跑后对 `~/.local/share/huixin/learning/weights.tsv` 各记一次 md5，必须相同。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`（本单只加脚本、测试数据与文档）。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `tests/smoke/keys.txt`（24 行）、`scripts/measure.sh`（可执行位 `chmod +x`）。
- `docs/DEVELOPMENT-PROCESS.md` 两行补充。
- `docs/verification/b136.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/measure.sh --out build/measure.md; echo exit=$?` 的退出码与 `tail -3 build/measure.md`；
  - 连跑两次的 `--keys` 24 行 md5 与 `full` 报表 md5 对照（相同）；
  - `weights.tsv` 跑前/跑后 md5 对照（相同）；
  - 缺日志夹具：`--log /nonexistent` 的退出码 2 与单行诊断；
  - 非零步骤夹具：把 `check-deb.sh` 临时换成 `exit 1` 后的 `MEASURE_FAILED=` 行与退出码（跑完还原）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 100 轮，构建最多 4 次。第 40 轮前 `scripts/measure.sh` 必须能跑完整条序列；第 70 轮前 `docs/verification/b136.md` 要有真实原文。

**第 10 分钟前先建 `docs/verification/b136.md` 骨架**（节标题 + 口径写满），再动脚本。交付自检只认
`docs/verification/b136.md` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
