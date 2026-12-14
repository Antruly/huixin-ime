# 任务：复核 #467 的 wrzs / wurzs → 无人值守并关闭（b117，Closes #467）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#467`（B73）只要求两件事：`Corrector::segments()` 的代价模型认「单字母音节缩写」，
让 `wrzs`、`wurzs` 都能解出「无人值守」，验收是「目标进候选表、≥1 条进第 1、两条都进前 5」。
这条能力后来由 b73/b84 一线的切分改动落进 main，但 `#467` 本身一直没留复核文档。
本轮不改实现，只补证据、写关闭结论。

## 已核实事实

- `origin/main = 518af47`（`VERSION` 0.3.28）。以下数字是审查侧用
  `git worktree add -q --detach` + `./scripts/build.sh`（退出码 0）编出的二进制实测，
  主工作区 `build/` 不采用。
- 默认数据根（现网 `~/.local/share/huixin`，含学习表）：

```text
0	无人值守	correction=false	rule=-	source=wrzs
1	污染指数	correction=true	rule=-	source=wrzs
2	我日杂	correction=true	rule=segment	source=wrzs
0	无人值守	correction=false	rule=-	source=wurzs
1	污染指数	correction=true	rule=-	source=wurzs
2	污染在	correction=true	rule=segment	source=wurzs
```

- 空数据根（`XDG_DATA_HOME=$(mktemp -d)`，冷启动，不读学习表）：

```text
0	污染指数	correction=true	rule=-	source=wrzs
1	无人值守	correction=true	rule=segment	source=wrzs
0	污染指数	correction=true	rule=-	source=wurzs
1	无人值守	correction=true	rule=segment	source=wurzs
```

  两串都在前 5（默认根第 0，冷启动第 1）。冷启动时目标走 `rule=segment`（切分组），
  默认根第 0 条走 `rule=-`（`appendLooseCandidates` → `decodeWide`），两条通道不同，
  文档里要分别注明，别混成一个结论。
- `#467` 里其余事项（相邻换位 `tognc`、排序权重 `dyg`、词库外 `xuxy`）原文就写明不在本单范围。
- 本单不改实现：`src/`、`data/`、`VERSION`、`tests/`、`build/m9-weights/` 一行不动。

## 要做

1. detached worktree 里 `./scripts/build.sh`，记 `git log --oneline -1`、`cat VERSION`、末尾 8 行与退出码。
2. 默认数据根跑 `./build/huixin-probe --keys wrzs | head -3` 与 `--keys wurzs | head -3`，
   原样贴；再各跑一次 `grep -n '无人值守'`，贴行号与整行（默认根第 0 条那条）。
3. 空根跑两次（`D=$(mktemp -d)`，`XDG_DATA_HOME=$D`），前 3 条原样贴，并注明两条通道的区别。
4. 跑 `--mode full --weights-dir build/m9-weights`（权重现生成：`./build/huixin-import --from
   ~/.local/share/qingjian/learning --to build/m9-weights`）与 `--holdout 0.2`，各贴
   `commits=` / `events=` / `miss_parse=` 行，作为「无回归」的原始证据（二进制即 main）。
5. `./scripts/build.sh --deb` + `./scripts/check-deb.sh build/huixin-ime_0.3.28_amd64.deb`，
   贴包名行与 `total=` 行。
6. `## 4. 结论` 逐条对 `#467` 的验收：目标进候选表、≥1 条第 1、两条都前 5（贴两行原始输出）；
   `## 5. 关闭结论` 明写「可以关闭 #467」，真机打字仍由人做。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`VERSION`、`tests/`、`tools/`；本单是纯证据单，动了代码即判废。
- 不按串特判、不改切分代价或排序；数字不达标就照实写不达标，不许改口径凑。
- 文档里不写 `/home/<用户>/` 形式的家目录绝对路径（CI `lint` 会红），用 `$HOME/...` 或 `~/.local/...`。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `docs/verification/b117.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  `git log --oneline -1` / `cat VERSION` / 构建末尾 8 行、默认根与空根各两条 `--keys` 前 3 行、
  full 与 holdout 的汇总行、deb 包名与 `total=` 行。
- `## 4. 结论` 逐条核对，`## 5. 关闭结论` 写清 `#467` 可关。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 2 次。第 3 次 Bash 之前先把 `docs/verification/b117.md` 的五节骨架与口径写出来，
第 8 次 Bash 之前必须跑完默认根与空根的 `--keys` 并把原始行落进 `## 3. 原始输出`；
收尾必须给真实输出，不许只写「自动项全过」。
