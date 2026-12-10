# 任务：撇号分词已验证可用，缺的是「分隔符打过的词能被无分隔符串复用」（b28，Closes #279）

## 背景

#279 原写「撇号不被当作分隔符，切不出两音节」。审查在 main 上实测这条**不成立**：
撇号分词已经能用，`ji'an` / `xi'an` / `chang'e` 的首选都对。真正缺的是后半句：
「打过一次 `ji'an` 并选中「吉安」后，下次直接打 `jian`，前两条要有「吉安」」——这条现在不成立。

别把时间花在重新实现分词上；这单只剩跨形态复用。

## 已核实事实（2026-12-10 11:55，main `97c6e33`，VERSION `0.2.8`）

`./build/huixin-probe --keys <串>`（0 起名次）：

```
ji'an     0 吉安  1 积案  2 几案  3 集安
xi'an     0 西安  1 西岸  2 锡安  3 醯胺
chang'e   0 嫦娥  1 常娥  2 长
jian      0 见    1 件    2 间    3 建
```

- 撇号已经是音节边界：三段都直接切对，首选即目标词，不需要改切分。
- 撇号不直接上屏（`--keys ji'an` 的候选来自切分，而不是把 `'` 当标点打出去）。
- `huixin-session-probe --trace`：

  ```
  type ji'an
  backspace 1        → expect-buffer ji'a   PASS
  backspace 2        → buffer ji'           （撇号本身要再退一次才掉，符合「先删字符再删分隔符」）
  ```

- 学习不跨形态（这是本单要修的点）：

  ```
  case learn-ji-an
  type    ji'an
  select  0          （选中「吉安」）
  type    jian
  ```

  实测 `jian` 前 19 条里没有「吉安」：`见 件 间 建 兼 剑 渐 键 煎 减 肩 尖 剪 捡 箭 简 碱 健 舰 浅`。
  原因方向：学习记的是 `(ji'an → 吉安)`，`jian` 的键串不同，检索对不上；
  而 `jian` 的严格解码只给单音节字，所以吉安根本不进候选表。
- main 上不回归基线（审查在 `97c6e33` 复跑）：correction 11/11、smartpunct 84/84、punct 75/75、
  paging 8/8、session 35/35、config 15/15、check-deb 29/29；
  replay base `commits=2727 top1=0.772 top3=0.948 miss=104`；
  full（`--weights-dir build/m9-weights`）`commits=2813 top1=0.974 top3=0.996 miss=18`；
  full `--holdout 0.2` `commits=545 top1=0.881 top3=0.963 miss=15`。

## 要做

1. **学习键串归一**：上屏时把带分隔符的键串归一成不带分隔符的形式记（`ji'an` → `jian`），
   读回时两种写法都能命中；只影响学习与检索，不改切分本身。
2. **无分隔符串的补候选**：`jian` 解码后，如果学习表里有 `jian → 吉安` 这条，
   把「吉安」补进候选（不前置到第 1，落在前 2 即可），且不带修正标记。
3. **不许反噬**：没有学习记录时 `jian` 的第 1 条仍是「见」；`ji'an` 的第 1 条仍是「吉安」。
4. **回归锁定**：撇号分词的现有行为原样保留（`ji'an` / `xi'an` / `chang'e` 首选不变、
   撇号不上屏、退格顺序不变），新增断言只是防回归。

## 不许

- 不许动 `VERSION` 第二位，不许打 tag / 发 release。
- 不许改撇号分词的切分规则与 `mapPunctuation()` 的十个键行为（标点开关关着时 `'` 仍交给应用）。
- 不许针对 `ji'an` / `吉安` 这类具体键值写特判；归一要按「分隔符」这一通用规则做。
- 不许改 `tests/session/cases.tsv`、`smartpunct` / `punct` / `config` 的既有语义。
- 不许碰用户桌面：不跑 `fcitx5` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，不读写 `~/.config/fcitx5/`。
- `keyEvent` 里不做文件 IO、不做网络、不做大分配。
- 不许 `git commit` / `git push` / 开 PR / 合 PR，改完保持工作区有改动。

## 交付物

- `src/pinyin_core.{h,cpp}`、`src/global_learner.{h,cpp}`（归一落点）、`src/session_rank.cpp`（补候选）、
  `tools/split_probe.cpp` + `CMakeLists.txt`、`VERSION`（第三位 +1）。
- 新探针 `huixin-split-probe`（末行 `total=<n> pass=<n> fail=<n>`），既有行为是回归断言：

  ```
  split: keys=ji'an first=吉安 ok=1
  split: keys=xi'an first=西安 ok=1
  split: keys=chang'e first=嫦娥 ok=1
  split: keys=jian first=见 ok=1
  split: apostrophe_not_committed out=吉安 ok=1
  split: bs_after_sep keys=ji'an bs=1 buffer=ji'a ok=1
  split: learned_plain keys=jian after_select=吉安 rank<=1 ok=1
  split: learned_plain_keeps_jian_0 contains=见 ok=1
  ```

  最后两条要按真实 `Engine` / 会话跑（照 `tools/selection_probe.cpp` 的脚手架，或 session 探针的
  脚本驱动），不许只测纯函数。
- `docs/verification/b28.md`，四节齐全；`## 3. 原始输出` 含：两条学习断言的完整输出、
  六个既有探针的 `total=` 行、replay 三段 `commits=` / `miss_parse=` 行、`deb 0.2.<N> sha256 …`、
  `check-deb total=29 pass=29`、两次构建的末尾输出。
- PR 正文 `Closes #279`，贴 `## 3. 原始输出` 整节。

## 预算

最多 5 轮，构建最多 6 次。第 1 轮就必须先复跑上面四条 `--keys` 输出确认前提（撇号已可用），
再动学习通道；`docs/verification/b28.md` 与代码同轮提交。到预算没做完就停，把现状写进验收文档。
