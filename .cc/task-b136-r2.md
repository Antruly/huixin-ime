# 任务：b136 第二轮——度量输出与验收文档不再写家目录绝对路径（Closes #767）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

第一轮 PR #770（`2ef1e6c`）功能面审查侧已复核通过：`./scripts/measure.sh --out …` 退出 0、
`MEASURE_DONE=1`、full `top1=0.978 top3=0.995 avg_rank=0.132 miss=2`、
24 键 `block_md5=a1bce8a8ad3f2b9777ed4c910983dbfb`、session 38/38、deb 0.3.37 出包、
`check-deb` 36/36、真实 `weights.tsv` 跑前跑后 `same=1`。判废只因为两处路径：

1. CI `lint` 的 docs 路径脱敏红（job 152297808721），`docs/verification/b136.md:101/106/111`
   三行写了 `/home/<user>/.local/share/huixin/learning/weights.tsv`；
2. `docs/verification/b136.md:251` 把本机 `TMPDIR` 的真名（会话缓存目录，带工具名）写进了文档，
   违反任务单「不许」与仓库硬规则。

根因不在抄写：`scripts/measure.sh` 把 `$log_path`、`$weights_file`、`$import_from` 与
`mktemp -d` 的临时目录原样写进 `--out`（审查侧实测同一份输出 21 处 `/home/`），
关键几行一贴进 docs 就踩门禁。本单只修这一条，不重做第一轮的脚本逻辑。

## 已核实事实

- lint 规则在 `.github/workflows/ci.yml:75-82`：

  ```text
  hits=$(git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs || true)
  bad=$(printf '%s\n' "$hits" | grep -vE '\.local/opt/huixin-deps/|\.local/share/qingjian/' || true)
  ```

  即只放行 `.local/opt/huixin-deps/` 与 `.local/share/qingjian/`；`/home/<user>/dev/...` 这类不是「点目录」不匹配。
- 审查侧在 `/tmp/hx-rev-1` @ `2ef1e6c` 跑 `./scripts/measure.sh --out /tmp/hx-measure.md`，
  退出 0，全文 571 行，`grep -c '/home/' ` 为 21：§3.1 的 `wc -c` / `wc -l` / `md5sum` 回显、
  `weights_root=` / `import_from=`、§3.2 build 的本地前缀、§3.3 起各步命令行里的 `--log` 与 `--weights-dir`。
- `mktemp -d "${TMPDIR:-/tmp}/measure.XXXXXX"`（`scripts/measure.sh:94`）在本机落在会话缓存目录下，
  命令行回显因此带该目录名，文档不能出现。
- `--deb` 出包行、`check-deb.sh` 汇总、probe 输出本身都不含 `/home/`；只有环境节与命令行回显带。
- 第一轮的分支 `2ef1e6c` 保留在 origin（PR #770 已关，分支未删）。

## 要做

接回 `2ef1e6c`（`git merge origin/task/task-b136-1215132507` 或 `git cherry-pick 2ef1e6c`，别重写），
在其上只改下面两处：

1. **`scripts/measure.sh`：写进 `--out` 的内容不出现家目录与临时目录真名。**
   - 收尾对 `--out` 做一次统一替换：`$HOME/` → `~/`（`sed -i`，只影响输出文件，不改原始 stdout）；
     `--out` 末尾追加一行 `paths_redacted=home->tilde` 声明做过替换。
   - `mktemp` 的临时目录改到工作区内（`build/measure-work.XXXXXX`），这样命令行回显是相对路径，
     避免把会话缓存目录带进输出；`trap cleanup EXIT` 照旧删净。
   - 替换后仍要保留 `md5` / 字节数 / 行数原值，不许因为替换改变数字。
2. **`docs/verification/b136.md`：按改后的脚本重跑到 `--out build/measure.md` 重贴受影响各节。**
   - §3.1 的 `wc -c` / `wc -l` / `md5sum`、`weights_root=` / `import_from=`、§3.2 的 build 前缀、
     §3.3–§3.8 的命令行一律改成 `~/…` 与 `build/measure-work.…`；
   - §3.10 那句「本机 `TMPDIR=…`（会话缓存目录）」改成 `$TMPDIR` 泛指，不写该目录真名；
   - 在本节开头写明「家目录路径按 CI 门禁要求以 `~` 呈现，其余逐字节原样；`build/measure.md` 里同形」。
     `docs/verification/b136.md` 全文 `git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs` 必须为空。

不动 `tests/smoke/keys.txt`、不动第一轮已复核的步骤顺序与判定（`perf` 仍是记录项）。

## 不许

- 不改 `src/`、`data/`、`CMakeLists.txt`、`assets/`、`VERSION`（本单只碰 `scripts/measure.sh` 与 `docs/verification/b136.md`）。
- 不重排、不删减第一轮的 12 节结构，不改 `run_step` 的判定逻辑，不把 `perf` 的 `gate=0` 写成通过。
- 不把会话缓存目录名（工具名）写进 `docs/`、`.cc/` 任务单、注释或提交信息；需要提及时写「会话缓存目录」或 `$TMPDIR`。
- 不写 `/home/<user>/` 形式绝对路径；`$HOME` 只出现在脚本命令里，不落到输出。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`；
  不跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`，不碰 `~/.config/fcitx5/`。
- 不自称真机验收；验收只用 `./build/*` 探针与 `./scripts/*.sh`。

## 交付物

- `scripts/measure.sh` 的路径替换与临时目录改动（保持 `set -uo pipefail`、可执行位）。
- `docs/verification/b136.md` 重贴后的 §3.1 / §3.2 / §3.3–§3.8 / §3.10，且 `## 3. 原始输出` 仍是可独立看懂的一节。
- §3 必须贴这些原始输出：`./scripts/measure.sh --out build/measure.md; echo exit=$?` 的逐行进度与退出码、
  `tail -3 build/measure.md`、`grep -cE '/home/[A-Za-z0-9._-]+/' build/measure.md`（必须 0，家目录一律 `~/`）、
  `grep -c 'measure-work' build/measure.md`（临时目录落在 `build/` 下，命令行回显是相对路径）、
  `git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs || echo none`（必须 `none`）、
  full / holdout 汇总行、`keys_total=… block_md5=…`、`same=1`、`check-deb` 的 `total/pass`、`./scripts/build.sh` 末尾 8 行。
- §4 逐条核对：① 输出与 docs 均无 `/home/<user>/`；② 无工具名/会话目录；③ full `top1=0.978 top3=0.995 miss=2`
  与 `keys_total=24 block_md5=a1bce8a8ad3f2b9777ed4c910983dbfb` 与第一轮一致；④ `same=1`；⑤ `build` exit=0、deb 出包、`check-deb` 36/36。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建最多 3 次。

- 第 1 次 Bash 之前：先 `git log --oneline -1` 确认工作区已接回 `2ef1e6c` 的内容。
- 第 3 次 Bash 之前：`scripts/measure.sh` 的两处改动已落地，`./scripts/measure.sh --out build/measure.md` 跑通且
  `grep -c '/home/' build/measure.md` 为 0。
- 第 6 次 Bash 之前：`docs/verification/b136.md` 重贴完成，`git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs` 为空。
- 到预算还没做完就停，把现状写进 `docs/verification/b136.md` §4，不硬撑。
