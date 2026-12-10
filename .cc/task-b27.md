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
