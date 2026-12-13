# 任务：数字金额大写通道——`1234.56` 候选「壹仟贰佰叁拾肆元伍角陆分」（b92，Closes #573）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

M12 第二单。报账、写合同、填表都要金额大写，现在只能原样上屏数字，用户得另找工具换算。
现状是数字键完全没有候选通道：空缓冲时数字直接交给应用；组句时数字用来选候选。
本单加一条独立通道，不碰排序、不碰学习、不碰标点判定。

## 已核实事实

- 数字键入口：`src/fcitx5/huixin.cpp:1654`，`if (const char digit = digitOf(key); digit != 0)` 只做
  `appendContextTail()`，随后落到函数末尾把键原样交给客户端；空缓冲时这一步都不做。
- `digitOf()` 在 `src/fcitx5/huixin.cpp:180`，返回 `'0'`–`'9'`，`0` 表示不是数字键。
- 组句状态看 `session->empty()`（`src/core/pinyin_core.h:162` 的 `PinyinSession`，`keys()` 见 `:181`，
  `candidates()` 见 `:184`，`type()` 见 `:176`）。
- `src/core/` 已与宿主解耦（#546）：core 不许 include fcitx 头文件，`scripts/check-core-purity.sh` 会查。
- 现 `origin/main` = `VERSION 0.3.1`；`tests/session/cases.tsv` 37 条、`tests/correction/cases.tsv` 34 条。
- 纯拼音基线自己取（本轮主工作区在跑别的单，不要拿它的 `build/` 当基线）：

  ```bash
  git worktree add -q --detach /tmp/b92-base origin/main && cd /tmp/b92-base
  ./scripts/build.sh
  for k in nihao zhongguo ji-an womende yigu yg dale xianzai shangdian gongzuo \
           meiyou zhongwen shurufa qianming jine daxie baogao hetong tianbao \
           shuzi jiaoyi kuaiji; do printf '%s\t' "$k"; ./build/huixin-probe --keys "$k" | head -1 | cut -f2; done \
    | tee ~/b92-baseline-keys.tsv
  ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode session \
    --weights-dir /home/zwy/dev/huixin-ime/build/m9-weights | tail -3 | tee ~/b92-baseline-replay.txt
  ```

  这两份结果照原样贴进文档 §2、§3，改完再跑一遍 `diff`，必须为空。

## 要做

1. **新增 `src/core/money.cpp` + `src/core/money.h`**（纯标准库）：
   `std::optional<std::string> moneyUpper(std::string_view digits);`
   输入是「数字 + 至多一个 `.`」的串，输出金额大写；不合规返回 `nullopt`。
   口径按 #573 正文那张表写死：零壹贰叁肆伍陆柒捌玖 / 拾佰仟万元亿；四位一组；
   零不单独出字（`1005`→`壹仟零伍元整`）；整元加「整」，有角无分不加；
   整数为 0 只出角分（`0.05`→`伍分`）；小数第三位起截断；`12.` 按 `壹拾贰元整`。
2. **`src/fcitx5/huixin.cpp` 数字键分支**（第 1654 行附近）：
   `session->empty()` 时把数字与 `.` 收进 `state` 里的数字缓冲（上限 20 字符，
   结构体加 3 个字段即可），缓冲非空时把 `moneyUpper()` 结果作为唯一候选挂进候选窗
   （序号 1，带可见标记）、`updateUI()` 后 `filterAndAccept()`；
   数字键在候选窗开着时仍是选候选；`Backspace` 退缓冲尾部，删空即收窗；
   `Esc` 与其它非数字可见键先收窗再把键原样交给客户端；上屏后清空缓冲。
   仍然 `appendContextTail()` 记数字（标点判定不能坏）。
3. **`tools/money_probe.cpp` + `CMakeLists.txt`**：新探针 `huixin-money-probe`，
   逐行打印 `money: keys=<串> first=<期望上屏> ok=<0|1>`，末行 `total=<n> pass=<n> fail=<n>`；
   用例至少 8 条正常（#573 正文那 8 条）+ 8 条边界（全零 `0`、`0.00`、`00.5`、两个小数点 `1.2.3`、
   21 位截断、纯 `.`、纯 `.5`、`0001234`）。
4. **`docs/verification/b92.md`** 五节齐全，第 1 节写口径与工期、第 3 节原始输出、第 4 节逐条结论。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改排序 / 学习权重 / 标点规则 / 其它探针；不写盘、不联网。
- 不自动上屏：没有按 1 就不许把大写塞进应用。
- 不执行 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 新文件必须注册进 `CMakeLists.txt`（没注册的源文件等于没写）；`VERSION` 现在读后第三位 +1。

## 交付物

- `src/core/money.{h,cpp}`、`src/fcitx5/huixin.cpp` 改动、`tools/money_probe.cpp`、`CMakeLists.txt`、`VERSION`。
- `docs/verification/b92.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `huixin-money-probe` 全部行（含 `total=`) ；
  - 纯拼音 20 条首条 `diff` 为空、session 37/37、correction 34/34、replay session/full 逐项相同；
  - `./scripts/build.sh` 与 `--deb` 末尾 8 行、`check-deb.sh`、`check-core-purity`。
- `## 4. 结论` 逐条核对，未达标的写「未达标，差 X」。
- 预算用完仍没达标的：只交判死文档（实测值 + 差值 + 卡在哪一步），不许继续试。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 200 轮，Bash 最多 40 次（一次一条命令），构建最多 4 次。

**第 3 次 Bash 之前必须写出 `docs/verification/b92.md` 骨架，第 8 次 Bash 之前必须改过 `src/`。**
交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。
到第 40 分钟还没让 `huixin-money-probe` 全绿：把实测值与差值写进 §5 交判死文档，收工。

## 验收（逐条给数字，缺一条就是没做完）

1. `huixin-money-probe`：`total>=16 pass=total fail=0`，逐行贴。
2. 纯拼音 20 条首条与 §2 基线 `diff` 为空；`huixin-probe --keys 1234` 与 `--keys 12.3` 不 panic、行为按「无合法串」处理。
3. session `total=37 pass=37`、correction `total=34 pass=34`，与基线逐行相同。
4. replay `--mode session` 与 `--mode full` 的 `commits/top1/top3/miss` 与 main 逐项相同。
5. `./scripts/build.sh` 通过、`--deb` 出包、`check-deb.sh` ≥36/36、`check-core-purity: ok`。
6. `VERSION` 第三位 = 开工时 +1，只动第三位。
7. `grep -rn "fcitx" src/core/money.*` 为空（core 不许碰宿主）。
8. p99：`uptime` load < 2 时按 ≤8.00 ms；否则贴同窗口 main/branch 配对并写「未验证」。
9. `docs/verification/b92.md` 五节齐全，§3 有原始输出。
