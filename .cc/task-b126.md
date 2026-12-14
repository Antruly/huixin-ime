# huixin-doctor：按诊断结果给出下一步建议

#724 的 `huixin-doctor` 已经能一条命令查完根 / 学习 / 词典 / 引擎 / 配置五节（`tools/doctor.h`，PR #726 已合）。
但需求原文写的是「把这些一次查完，**并给出可执行的下一步**」——现在只报事实与 ok/warn/fail，没告诉用户该做什么：
`学习/weights.tsv 缺失` 到底是坏了还是「还没学过词」，`配置/huixin.conf 缺失` 要不要修，都要用户自己判断。

本次给 `huixin-doctor` 加第七节 `建议`：只读、不改现有六节语义，把每一条 warn/fail 翻成一句可执行的做法。

## 现状（`origin/main = b9e0d6c`，`VERSION = 0.3.33`）

- `tools/doctor.h`（433 行，头文件即实现）里 `run()` 在 `:376`，五节检查依次调用在 `:396-400`，
  计数与「结论」行在 `:402-425`；`Row{section,status,item,value}` 在 `:46`，`Status{Ok,Warn,Fail}` 在 `:32`。
- 默认数据根实测输出 25 行、结论 `ok=17 warn=7 fail=0`、退出码 3；`--tsv` 每行 3 列。
- 探针 `tools/doctor_probe.cpp`（439 行）在 `build/doctor-probe-{empty,full,bad}` 造夹具，跑完删除；
  现有断言 23 条全过（`total=23 pass=23 fail=0`）。
- 结论行不计入自己的统计（`:420` 注释），建议行必须照同一口径处理。

## 验收

1. 新增第七节 `建议`，位置在 `配置` 之后、`结论` 之前；
   每行沿用 `Row`：`section="建议"`、`status` 取被建议那条自身的状态（warn/fail）、
   `item` 写原项的 `节/项`（如 `学习/weights.tsv`）、`value` 写做法。
2. 建议**只对 warn/fail 行**出现，一条 warn/fail 对应一条建议；没有任何 warn/fail 时输出一行
   `ok 建议/无 没有发现需要处理的项`。
3. 建议行**不进** `ok=/warn=/fail=` 计数（与结论行同一口径），退出码规则不变（0/3/4，用法错误 2）。
4. 规则至少覆盖这七类，措辞自己定但必须可执行（给出命令或明确「不用管」）：
   - 根/是目录 = fail → 给出 `mkdir -p <根>` 一类做法（根是文件时先说明要先挪走）；
   - 根/可写 = warn → 指出权限/只读挂载两种可能，给出 `chown` 或换 `--dir`；
   - 学习/weights.tsv、学习/undo.tsv 缺失 → 说明「还没学过词，正常打字选几次再看」，不是故障；
   - 学习/ngram.tsv、学习/typos.tsv 缺失 → 说明是可选文件（随包在 `/usr/share/huixin`），用户表可以不建；
   - 学习/坏行 > 0 → 说明坏行已被跳过、备份后可手工删除列数不对的行；
   - 词典/首个词库、词典/首个模型、引擎/ime = fail → 给出装 libime 拼音数据包后重跑的指引；
   - 配置/huixin.conf 缺失 → 说明在 fcitx5 里启用会心输入法后会自动生成。
5. 探针新增断言（写完先在**未改动**的 `tools/doctor.h` 上确认会红）：
   - 空根 `--tsv`：`建议/` 行数 == 结论行里的 `warn+fail` 数；
   - 坏行夹具：同一条「建议行数 == warn+fail」；
   - `--dir /etc/passwd`：存在一条 `value` 含 `mkdir -p` 的建议；
   - 默认根：同一条守恒断言，且结论计数与加节前逐项相同（加节前实测 `ok=17 warn=7 fail=0`；
     换机跑时以「加节前同一台机跑一遍」为准，别把 17/7 写死成断言）；
   - 建议行不计入计数：结论里三数之和 == 非 `建议` 节的输出行数。
6. `VERSION` 第三位 +1（开工时 `cat VERSION` 现读，别照抄本文的 0.3.33）。
7. `docs/verification/b126.md`：§3 贴 `./build/huixin-doctor-probe` 全量输出、
   `./build/huixin-doctor`（默认根）与 `--dir build/…`、`--tsv`、`/etc/passwd` 各一份原始输出；
   §4 按上面 7 条逐条判定；§5 写遗留。

## 不许

- 不改 `src/`、`data/`、`assets/`、既有五节的行为与措辞；不动排序、不加网络。
- 不写盘、不建目录、不加锁：建议里的命令只是**打印出来**，不许执行。
- 不改既有探针断言的期望值（只能新增）。
- 不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不改 `~/.config/fcitx5/`、`~/.local/share/huixin/`。
- 不新增仓库外一次性脚本；文档里不写 `/home/<user>/` 绝对路径（用 `~/`），否则 CI `lint` 的 docs 脱敏会红。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 预算

- 第 3 次 Bash 之前先写出 `docs/verification/b126.md` 骨架（§1 口径、§2 改动清单）；
- 第 8 次 Bash 之前必须已改过 `tools/doctor.h`；
- 剩下的时间先跑探针、再补 §3–§5；来不及就以「文档 + 探针输出」收尾，不要留空章节。
