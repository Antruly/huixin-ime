# 任务：复核 #647 七条少键串与 savable_top3 并关闭（b115，Closes #647）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

`#647` 要求 `savable_top3` 由 38 提到 ≥40，并让 7 条 `rank=4` 的少键串里至少 2 条进前 3。
b105（PR #652）、b105-r3、g107（PR #664）、b110（PR #683）四轮全判废；随后 b110-r2（PR #688）
把 `savable_top3` 提到 53，b113 已复核。本轮不改实现，只按 `#647` 原文逐条补证据：
若 7 条现状都满足、汇总也过门槛，就写关闭结论。

## 已核实事实

- `origin/main = b699ace`（`VERSION` 0.3.28）。以下数字均为审查侧在这棵树上用
  `git worktree add -q --detach` + `./scripts/build.sh` 编出的二进制实测。
- 冻结数据根 `R = $HOME/.local/share/huixin-frozen/b110`，`sha256sum $R/huixin/learning/weights.tsv`
  = `98eeffd172214aa510e62878f1507d6b3746b3881e18c76f410f7f7101ceaa88`
  （与 `docs/verification/b113.md` §3.1 逐字相同，对不上就不是同一份数据）。
- 汇总（`XDG_DATA_HOME=$R ./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl
  --retype-audit --weights-dir $R` 末两行）：

```text
retype_audit total=189 truncated=46 extended=8 typo=17 redo=118
retype_audit_savable audited=143 savable=65 savable_top3=53
```

- `#647` 原文那 7 条（名次 0 起算，`rank` 字段原值），当前全在 ≤2：

```text
retype	bucket=redo	before=gdong	after=gundong	of=128	keys=gundong	text=滚动	rank=2
retype	bucket=redo	before=henxiang	after=hengxiang	of=127	keys=hengxiang	text=横向	rank=1
retype	bucket=redo	before=lduang	after=liangduan	of=300	keys=liangduan	text=两段	rank=2
retype	bucket=redo	before=shanc	after=shangchuan	of=162	keys=shangchuan	text=上传	rank=2
retype	bucket=redo	before=xxibidui	after=xiangxi	of=802	keys=xiangxi	text=详细	rank=2
retype	bucket=redo	before=yixiea	after=yixia	of=102	keys=yixia	text=一下	rank=2
retype	bucket=redo	before=zhenyi	after=zhengyi	of=637	keys=zhengyi	text=争议	rank=1
```

  取法：同一条 audit 输出管道给 `grep -E 'before=(gdong|henxiang|lduang|shanc|xxibidui|yixiea|zhenyi)\b'`。
- `#647` 的「full 侧 `moved_out_of_top3=0`、`duoguimk`/`quge` 名次与 main 相同」是给改代码的单写的；
  本单不动实现，二进制与 main 同一 commit，属自证。
- 任务单模板要求：`docs/verification/` 缺本轮改动整轮判废；`src/` 本单不改。

## 要做

1. 在 detached worktree（`git worktree add -q --detach <目录> origin/main`）里 `./scripts/build.sh`，
   确认 `VERSION` 读出 0.3.28、构建退出码 0。**不要用主工作区的 `build/`**，那里可能残留别的分支产物。
2. 按上面两条命令跑 `--retype-audit`，把汇总两行与 7 条明细原样抄进文档 §3；明细取法用同一份输出
   `grep`，不许手抄或改写字段顺序。
3. 逐条对照 `#647` 原文写 `## 4. 结论`：`savable_top3` 门槛（38 → ≥40，实测 53）、
   `savable` 不减（61 → 65）、7 条至少 2 条进前 3（实测 7 条全 ≤2），每条后面贴对应原始行。
4. `## 5. 关闭结论` 明确写「可以关闭 #647」，并注明本单不改实现、未跑真机（真机按仓库约定由人做）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`VERSION`、`docs/verification/` 以外的任何文件；本单是纯证据单，动了代码即判废。
- 文档里不写 `/home/<用户>/` 形式的家目录绝对路径（CI `lint` 会红），用 `$HOME/...` 或 `~/.local/...`。
- 不跑 `fcitx5`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 不按串特判、不改审计口径（`audited`/`savable` 的算法）；数字不达标就照实写不达标，不许改口径凑。

## 交付物

- `docs/verification/b115.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `sha256sum $R/huixin/learning/weights.tsv` 的原文；
  - `./scripts/build.sh` 末尾 8 行；
  - `retype_audit` 汇总两行；
  - 7 条 `retype` 明细行（同一份输出的 `grep` 结果）；
  - `git log --oneline -1` 与 `cat VERSION` 各一行。
- `## 4. 结论` 逐条核对，`## 5. 关闭结论` 写清 `#647` 可关。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 30 轮，构建最多 2 次。第 10 分钟前先把 `docs/verification/b115.md` 的五节骨架与口径写满，
再跑命令填数字；收尾必须给真实输出，不许只写「自动项全过」。到预算没做完就照实写现状，不硬撑。
