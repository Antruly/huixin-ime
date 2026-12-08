# [B13] 证明学习闭环有效：退格重打让目标词前进

## 已核实（实测，别再推翻重来）

- `tests/session/cases.tsv` 已有「退格重打」「撤回重选」「拆字全拼 / 简拼」三条，`huixin-session-probe --cases`
  15/15 全过。缺的是**rank 数值**和「初始不是第一」的严格样本，不是从零开始造证据。
- 候选初始序（本机 `huixin-probe` 实测，0 起）：
  - `shijie`：世界(0)、时节(1)、师姐(2)、**视界(3)**、石阶(4)
  - `shijian`：时间(0)、实践(1)、**事件(2)**、世间(3)、是件(4)
  - `huaxue` 里**化学已经是 rank 0**，不许拿它当目标词。
- 已用 `huixin-session-probe --trace` 验证过可行路径：
  - `type shijie → backspace 6 → type shijie → select 3(视界) → 再 type shijie`：视界从 [3] 升到 [0]，
    score 0.842 → 1.421；
  - `type shijie → select 0(世界) → idle 500 → backspace 1 → type shijie → select 3(视界) → 再 type`：
    视界同样升到 [0]；
  - `type shijian → backspace 7 → type shi → select 3 → type jian → select 1 → 再 type shijian`：
    事件从 [2] 升到 [0]。
- 真实日志 `~/.local/share/qingjian/records/input-log.jsonl`：3663 行、2727 次上屏、retype=189、retract=17。
  2026-12-09 实测 `--mode base` 为 `top1=0.772 avg_rank=0.530`，`--mode session` 为
  `top1=0.772 avg_rank=0.571`（净变差，交给 B14 的会话门处理）。本单只负责把差异量出来，
  不许用探针结果掩盖这一条。

## 交付

1. `huixin-session-probe` 加 `--scenario retype|retract|split`。
   **不要改 `huixin-learn-probe`**：它是全局学习探针，只链 `huixin-core`；会话场景要在 `PinyinSession` 上跑，
   现成的 `huixin-session-probe` 才链 `LibIME::Pinyin` 与 `SessionRanker`。
   - 三个场景都用真实 `PinyinSession` + `SessionRanker` + 虚拟时钟，数据写到 `build/` 下的临时目录。
   - 取样规则：预热轮在 `select` 之前取目标词 rank（`shijie` 取视界=3，`shijian` 取事件=2），动作做完后
     再输入同一 keys 取第二次 rank。预热 rank < 1 的用例判为无效并 fail，防止「本来就第一」。
   - 固定输出（一行一例）：`case: name=retype target=视界 rank_before=3 rank_after=0 ok=1`；
     三行之后 `total=3 pass=3 fail=0`；任一 fail 退出码 1。
2. `huixin-replay` 加 `--diff <mode>`：同一条日志跑两遍（`--mode base` 与 `--diff` 指定的 mode），逐 commit
   比较「选中文本的 rank」，按事件分类打印：
   - `diff: retype n=<n> improved=<n> worsened=<n> unchanged=<n>`
   - `diff: retract n=<n> improved=<n> worsened=<n> unchanged=<n>`
   - `diff: split n=<n> …`（日志里没有拆字标记就打印 `n=0`，不许瞎猜）
   - `diff: top1 base=<x> <mode>=<y> delta=<±z>`；delta 为 0 也要打印 `delta=0.000`。
   - 分类只用日志已有的 `retype` 事件（`before` / `after` / `of`）与 `retract` 事件，不按按键去猜。
3. `docs/verification/b13.md`：贴两条命令的原始输出。若 delta 为负，如实写明，并指出「单条会话信号有效、
   全量回放净变差」与 B14 门的关系，不许粉饰。

## 硬规则

- 不运行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote`，不改 `~/.config/fcitx5`。
- `keyEvent` 里不做文件 IO。
- `VERSION` 第三位 +1。

## 做完了的标准

1. `./scripts/build.sh` 通过。
2. `./build/huixin-session-probe --scenario retype`、`--scenario retract`、`--scenario split` 三例全过，贴原始输出。
3. `./build/huixin-replay --log <日志> --mode base --diff session` 贴原始输出（含 delta 行）。
4. `./scripts/check-deb.sh <deb>` 25/25。
5. PR 正文含上述输出与 `docs/verification/b13.md`。
