# 任务：复核 #527 七条冷启动目标，落一份关闭证据（b112，Closes #527）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#527`（B86）从 0.3.10 起一直开着，当时的症状是七条常用词在冷启动候选表里根本不存在。
b107/b108/b111 三张单陆续落地（换位补读、冷启动落位）后，七条都已回到候选表内。
本单只做一件事：在**当前 main** 上用空数据根把七条逐条复测，把原始输出写进验收文档，
作为关闭 `#527` 的依据。不改实现。

## 已核实事实

- `origin/main = cb2b8af`（`VERSION` 0.3.27，开工先 `cat VERSION` 现读）。冷启动口径：
  **空数据根**（不读现网学习数据），探针用 detached worktree 编出来的二进制
  （主工作区 `build/` 可能残留别的分支的产物）：

```bash
W=$(mktemp -d)/hx-b112
git worktree add -q --detach "$W" origin/main
cd "$W" && ./scripts/build.sh
D=$(mktemp -d)
XDG_DATA_HOME=$D ./build/huixin-probe --keys <串> | head -5
```

- 上面命令在 2026-12-14（`b675711` 树）实测，输出原样照抄：

```text
### dianda
0	电大	correction=false	rule=-	source=dianda
1	颠倒	correction=true	rule=insert	source=dianda
2	电打	correction=false	rule=-	source=dianda
### diandao
0	颠倒	correction=false	rule=-	source=diandao
1	点到	correction=false	rule=-	source=diandao
2	电刀	correction=false	rule=-	source=diandao
### tuan
0	团	correction=false	rule=-	source=tuan
1	揣	correction=false	rule=-	source=tuan
2	图案	correction=false	rule=segment	source=tuan
### tu'an
0	图案	correction=false	rule=-	source=tu'an
1	途安	correction=false	rule=-	source=tu'an
2	屠岸	correction=false	rule=-	source=tu'an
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
3	两极	correction=true	rule=swap	source=liangji
4	量级	correction=true	rule=swap	source=liangji
### qunju
0	群居	correction=false	rule=-	source=qunju
1	全局	correction=true	rule=insert	source=qunju
2	群聚	correction=false	rule=-	source=qunju
```

- 名次（行首 0 起算）：`dianda→颠倒` 1、`tuan→图案` 2、`suca→素材` 1、`jiek→即可` 1、
  `jdie→记得` 2、`laingji→量级` **4**、`qunju→全局` 1。**六条在 top 3，`laingji` 在第 4**。
- `laingji` 要跑到第 5 行（`head -5`）：`量级` 前面隔着另一条换位读法 `两级`，b111 的形状门
  有意不动它，名次与 b111 验收文档记录的下标 4 相同，未变差。
- `#527` 的验收线是「至少 3 条进前 10」，七条全在前 5，这条线早已达成；本单只补证据，
  不追「七条全进前 3」，也不许在文档里那么写。
- `dianda`、`tuan` 两条是日志里敲错/缺撇号的串（颠倒 = `dian`+`dao`、图案 = `tu'an`），
  正确写法下的名次要一并贴：`diandao` 第 0 条 `颠倒`、`tu'an` 第 0 条 `图案`（同机实测）。

## 要做

1. 按「已核实事实」的命令重建 detached worktree 并全量构建一次，把 `./scripts/build.sh` 末尾 8 行
   原样贴进 `docs/verification/b112.md` 的 `## 3. 原始输出`。
2. 冷启动根（`XDG_DATA_HOME` 指空目录）逐条跑 9 个串：`dianda`、`diandao`、`tuan`、`tu'an`、
   `suca`、`jiek`、`jdie`、`laingji`、`qunju`，原样贴 `--keys` 输出（带 `correction=`、`rule=`、
   `source=` 三列）：`laingji` 贴前 5 行，其余贴前 3 行。
3. 用 `## 3. 原始输出` 的数字做成一张七行表：目标词 / 本次名次 / `#527` 原始症状（absent 或名次） /
   是否达 `#527` 的线（≥3 条进前 10）。名次按行首 0 起算。
4. `## 4. 结论` 逐条写清：七条均已在冷启动候选表内；六条在 top 3，`laingji→量级` 第 4
   （b111 形状门所限，未变差）；两条（`dianda`/`tuan`）属纠错通道，正确写法下第 0 条；
   因此本单不改 `src/`、`data/`、`VERSION`。**不许写「七条全部进前 3」**，实测是 6/7。
5. `docs/verification/b112.md` 的 `## 5.` 一节写明关闭结论：「`#527` 七条目标已全部回到冷启动
   候选表内，『至少 3 条进前 10』已达成，证据见本节」。
6. `## 6.` 一节写未覆盖项：`量级` 停在名次 4 的原因归属（b111 的形状门），提不提位另开单。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`tools/`、`VERSION`、`build/m9-weights/`；本单是纯证据单，任何实现改动都算超范围。
- 不改 `--retype-audit` 口径，不跑 `--mode full` 报表（与本单无关）。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户>/.*` 绝对路径，
  临时目录一律写成 `$(mktemp -d)`。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不读写 `~/.config/fcitx5/`。
- 数字不许照抄本单了事：每个名次必须是本轮在本机跑出来的；与上面的数字不一致时以实测为准，
  并在 `## 4. 结论` 里写清差在哪。

## 交付物

- `docs/verification/b112.md`，六节齐全（`## 1.` 口径、`## 2.` 命令、`## 3. 原始输出`、`## 4. 结论`、
  `## 5.` 关闭结论、`## 6.` 未覆盖项），`## 3.` 必须全是命令原始输出，不许「待填」或空代码块。
- 无 `src/` 改动，无 `VERSION` 改动。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 1 次。**第 3 次 Bash 之前先写出 `docs/verification/b112.md` 骨架**，
第 5 次之前跑完九个串的 `--keys`。数字边跑边填，收尾必须给真实输出，不许只写「全部达标」。
