# 任务：切分代价认「单字母音节」——救回 wrzs / wurzs → 无人值守（task-b73，closes: no）

Refs #183。b71 已把 6 条解析类 miss 逐条判清（`docs/verification/b71.md` §2），结论是：
`wrzs` / `wurzs` 只需要切分认「一个字母 = 一个音节的首字母」，`xuxy` 在词库外、`dyg` 救回也只在第 21 名。

本单只做 **`wrzs` / `wurzs` 这一档**：`Corrector::segments()` 的代价函数接受单字母音节缩写，
让整串按 `wu'ren'zhi'shou` 解出「无人值守」。相邻换位（`tognc`）、排序权重（`dyg`）、词库外（`xuxy`）
**都不在本单范围**。

## 已核实事实（`origin/main = d131c25`，`VERSION=0.2.47`，2026-12-12 05:0x）

基线整行（本机，`--holdout 0.2`）：

```text
commits=554 top1=0.883 top3=0.939 mrr=0.916 avg_rank=0.890 miss=7
miss_parse=6 miss_dict=1 miss_truncated=0
```

6 条 `--miss-audit`（原样）：

```text
key=dyg     target=第一个     cat=parse dict=miss nbest=1  triple=-
key=xuxy    target=虚席以待   cat=parse dict=miss nbest=-1 triple=-
key=dyg     target=第一个     cat=parse dict=miss nbest=1  triple=-
key=tognc   target=通常       cat=parse dict=hit  nbest=-1 triple=通常
key=wurzs   target=无人值守   cat=parse dict=miss nbest=-1 triple=-
key=wrzs    target=无人值守   cat=parse dict=miss nbest=-1 triple=-
```

行级绝对数（`--report`，判据用）：holdout 588 行、`full_rank==0` 490、`<=2` 522、`<0` 8；
full 2941 行、`full_rank==0` 2780、`<=2` 2828、`<0` 33。

b71 §5 已判明的机理（照抄，不要再重复判一遍）：

- `wrzs`：四键全是首字母；切分 DP 的音节长度只在完整音节 ±2 内，`shou` 对 `s` 差 3 位，直接被拒。
- `wurzs`：`wu` 是完整音节，后三键 `r`/`z`/`s` 是单字母缩写，同样被长度窗口拒掉；
  按 `wu'ren'zhi'shou` 解，第 1 条就是目标——缺的是切分，不是词库。
- 单纯放开长度窗口会先给出 `sa`/`se`，需要音节先验（`s` 在 `shou` 位置优先多字母音节）。

## 判据（绝对条数为主）

1. `wrzs`、`wurzs` 两条的「无人值守」必须**出现在候选表**，且 **≥1 条进第 1、两条都进前 5**。
2. holdout `--report`：`full_rank==0` ≥ 490、`<=2` ≥ 522（不许把别的行挤下去）。
3. full `--report`：`full_rank==0` ≥ 2780、`<=2` ≥ 2828、`<0` ≤ 33；`avg_rank` ≤ 0.136；holdout `avg_rank` ≤ 0.890。
4. 逐行 worse = 0：`main` 上 rank ≤2 的同一 `keys+text`，改动后必须仍在 ≤2。有位移就逐条列出来。
5. `huixin-perf-probe --repeat 3` 最差一轮 p99 ≤ 8.00 ms；测前确认机器空闲（无并行构建/回放），
   并贴同机 `main` 的 p99 作对照。**判定线不因此放宽**，`main` 自身超标另案处理。
6. 合法拼音串的解码结果与现在逐字节一致（合法串不许走新分支）。

## 硬节奏（违反即停）

1. 第 1 次写文件在第 10 次 Bash 之前：先 `Write` 建 `docs/verification/b73.md` 骨架
   （§1 口径、§2 机理、§3 原始输出、§4 改动与效果、§5 没做到的事）。
2. 先把 §3 的基线整行与 `--report` 绝对数贴进去，再动代码。
3. 改完立刻 `./scripts/build.sh`，然后重跑：两条探针（`--keys wrzs`、`--keys wurzs`）、
   两份 `--report`、`--miss-audit`、`--repeat 3` 的 perf。原始行都贴进 §3。
4. 预算用完还没达标：把已改的与实测数字落进文档，写清差多少、下一步该动哪里。

## 交付物

- `docs/verification/b73.md`（含上面 5 节，§4 要写「改了哪个函数、哪一行、代价怎么算」）。
- `wrzs` / `wurzs` 的探针原始输出（改动前后各一份）。
- `./scripts/build.sh` 与 `./scripts/build.sh --deb` 的末 8 行。
- 动 `src/` 必须同时改 `VERSION`（第三位 +1；开工时按当时 `origin/main` 的 `VERSION` 核对基数）。

## 不许

- 不许试相邻换位、不许碰 `variants()`、不许调排序权重、不许动词库内容（那是 b74 及其它单的范围）。
- 不许为凑数把 miss 从分母剔除、不许改 `--holdout` 比例、不许改门槛数字。
- 不执行 `git push`、`gh pr create`、`gh pr merge`、`git switch main`；
  不许跑 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不许动 `~/.config/fcitx5/`。
- 不改 `~/.local/share/qingjian/records/input-log.jsonl`（真实语料，只读）。
- 文档、注释、提交信息里不出现任何代理/IDE 工具名。

## 交付状态

closes: no
