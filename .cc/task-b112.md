# 任务：复核 #527 七条冷启动目标，落一份关闭证据（b112，Closes #527）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#527`（B86）从 0.3.10 起一直开着，当时七条目标里只剩 `suca→素材`、`qunju→全局` 在候选表里
根本不存在。此后 b107/b108/b111 三张单陆续落地（换位补读、冷启动落位），本单只做一件事：
在**当前 main** 上用冷启动数据根把七条逐条复测，把原始输出写进验收文档，作为关闭 `#527` 的证据。
不改实现。

## 已核实事实

- `origin/main = b675711`（`VERSION` 0.3.27）。冷启动口径：**空数据根**（不读现网学习数据），
  探针用 detached worktree 编出来的二进制（主工作区 `build/` 可能残留别的分支的产物）：

```bash
git worktree add -q --detach ~/.hermes/cache/scratch/hx-b112 origin/main
cd ~/.hermes/cache/scratch/hx-b112 && ./scripts/build.sh
D=$(mktemp -d)
XDG_DATA_HOME=$D ./build/huixin-probe --keys <串> | head -3
```

- 上面命令在本轮（2026-12-14，`b675711`）实测，输出原样照抄：

```text
### dianda
0	电大	correction=false	rule=-	source=dianda
1	颠倒	correction=true	rule=insert	source=dianda
2	电打	correction=false	rule=-	source=dianda
### prefix tuan
0	团	correction=false	rule=-	source=tuan
1	揣	correction=false	rule=-	source=tuan
2	图案	correction=false	rule=segment	source=tuan
### suca
0	素擦	correction=false	rule=-	source=suca
1	素材	correction=true	rule=insert	source=suca
2	素	correction=false	rule=-	source=suca
### jiek
0	接口	correction=true	rule=-	source=jiek
1	即可	correction=true	rule=swap	source=jike
2	即刻	correction=true	rule=swap	source=jike
### jdie
0	间谍	correction=false	rule=-	source=jdie
1	金蝶	correction=false	rule=-	source=jdie
2	记得	correction=true	rule=swap	source=jide
### laingji
0	来嗯及	correction=false	rule=-	source=laingji
1	两级	correction=true	rule=swap	source=liangji
2	良机	correction=true	rule=swap	source=liangji
### qunju
0	群居	correction=false	rule=-	source=qunju
1	全局	correction=true	rule=insert	source=qunju
2	群聚	correction=false	rule=-	source=qunju
```

- 即七条目标全部在候选表前 3 内（名次 0 起算：1/2/1/1/2/1/1），`#527` 的「至少 3 条进前 10」早已超出。
- `dianda`、`tuan` 两条是日志里敲错/缺撇号的串（颠倒 = `dian`+`dao`、图案 = `tu'an`），
  正确写法下的名次要一并贴：`diandao` 第 0 条 `颠倒`、`tu'an` 第 0 条 `图案`（本轮同机实测）。

## 要做

1. 按「已核实事实」的命令重建 detached worktree 并全量构建一次，把 `./scripts/build.sh` 末尾 8 行
   原样贴进 `docs/verification/b112.md` 的 `## 3. 原始输出`。
2. 冷启动根（`XDG_DATA_HOME` 指空目录）逐条跑 9 个串：`dianda`、`diandao`、`tuan`、`tu'an`、
   `suca`、`jiek`、`jdie`、`laingji`、`qunju`，每条贴 `--keys` 前 3 行原始输出（带 `correction=`、
   `rule=`、`source=` 三列）。
3. 用 `## 3. 原始输出` 的数字做成一张七行表：目标词 / 本次名次 / `#527` 原始症状（absent 或名次） /
   是否达标。名次按行首 0 起算。
4. `## 4. 结论` 里逐条写清：七条全部进前 3；两条（`dianda`/`tuan`）属纠错通道，正确写法下也是第 0 条；
   因此本单不改 `src/`、`data/`、`VERSION`。
5. `docs/verification/b112.md` 的 `## 5.` 一节写明关闭结论：「`#527` 七条目标已全部覆盖，证据见本节」。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`tools/`、`VERSION`、`build/m9-weights/`；本单是纯证据单，任何实现改动都算超范围。
- 不改 `--retype-audit` 口径，不跑 `--mode full` 报表（与本单无关）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户>/.*` 绝对路径。
- 不执行 `fcitx5`、`dpkg`、`apt`、`systemctl`。

## 交付物

- `docs/verification/b112.md`，六节齐全（`## 1.` 口径、`## 2.` 命令、`## 3. 原始输出`、`## 4. 结论`、
  `## 5.` 关闭结论、`## 6.` 未覆盖项），`## 3.` 必须全是命令原始输出，不许「待填」或空代码块。
- 无 `src/` 改动，无 `VERSION` 改动。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 1 次。**第 3 次 Bash 之前先写出 `docs/verification/b112.md` 骨架**，
第 5 次之前跑完九个串的 `--keys`。数字边跑边填，收尾必须给真实输出，不许只写「全部达标」。
