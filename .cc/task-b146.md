# 任务：复核 #779 `huixin-theme` 多主题切换并关闭（b146，Closes #779）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`#779`（B139）要求 `huixin-theme` 支持 `list` / `on <名字>` / `install [名字]` 与四套主题别名。
b139 已随 PR #781 进 `main`（`b454896`），`docs/verification/b139.md` 也在库里，但 `#779` 状态仍是
`OPEN`、没有任何关闭评论。本单不改实现，只在当前 `main` 上逐条复测并把原始输出写进关闭证据。

## 已核实事实

- `origin/main = b3dfbc8`（`VERSION=0.3.39`）。`tools/huixin-theme` 已认 `list` / `on [名字]` /
  `off` / `install [名字]`，支持 `HUIXIN_THEME_ROOT` 与 `HUIXIN_THEME_DIR`，别名
  `ink`→`huixin-ink`、`ivory`→`huixin-ivory`、`contrast`→`huixin-contrast`。
- 审查侧 2026-12-16 在 `b3dfbc8` 上用临时根实测（`XDG_CONFIG_HOME=$S/cfg`、
  `HUIXIN_THEME_ROOT=$R`、`$R` 是 `cp -r data/themes/huixin* $R/`）：

```text
$ huixin-theme list
theme=huixin name=Huixin path=/tmp/b146-s-AXgB/root/huixin/theme.conf current=0
theme=huixin-contrast name=Huixin Contrast path=/tmp/b146-s-AXgB/root/huixin-contrast/theme.conf current=0
theme=huixin-ink name=Huixin Ink path=/tmp/b146-s-AXgB/root/huixin-ink/theme.conf current=0
theme=huixin-ivory name=Huixin Ivory path=/tmp/b146-s-AXgB/root/huixin-ivory/theme.conf current=0
count=4

$ huixin-theme on ink
theme=huixin-ink
config=/tmp/b146-s-AXgB/cfg/fcitx5/conf/classicui.conf
theme-file=/tmp/b146-s-AXgB/root/huixin-ink/theme.conf
prev=default
hint=运行 fcitx5 -rd 生效（本脚本不重启输入法）
$ cat $S/cfg/fcitx5/conf/classicui.conf
Theme=huixin-ink

$ huixin-theme on nope
error=未知主题 nope
hint=可选：list
rc=2

$ huixin-theme install ivory
theme-dir=/tmp/b146-s-AXgB/root/huixin-ivory
theme.conf=/tmp/b146-s-AXgB/root/huixin-ivory/theme.conf ok=1
file=arrow.svg ok=1
file=highlight.png ok=1
file=next.svg ok=1
file=panel.png ok=1
file=prev.svg ok=1
file=radio.svg ok=1
rc=0
```

- `off` 在 `on` 之后恢复上一个主题（实测 `theme=huixin-ink ... restored=huixin-ink`），
  前提是 `${XDG_CONFIG_HOME}/huixin/theme.prev` 存在；无备份时退 4。
- `list` 用 `Theme=` 当前值标 `current=1`（`on ink` 后 `huixin-ink` 行变 `current=1`）。
- 本单只补证据，不改 `tools/`、`src/`、`data/`、`VERSION`。

## 要做

1. **第 10 分钟前**建 `docs/verification/b146.md` 骨架（各节标题与口径写满），再跑命令。
2. `git worktree add -q --detach $W origin/main`，在 `$W` 里跑 `./tools/huixin-theme`（记录 `git rev-parse --short HEAD`）；
   临时根建在 `$W` 下或 `/tmp`，**不要**碰 `~/.config/fcitx5/`、`~/.config/huixin/` 与系统主题目录。
3. 逐条跑并贴原始输出（命令与输出都要，退出码 `rc=` 要有）：
   - `list`（四套齐全、`count=4`）；
   - `on ink` 后 `cat` 临时 `classicui.conf` 得 `Theme=huixin-ink`、`prev=` 行；
   - `on`（无参数）回 `huixin`，再 `off` 恢复 `huixin-ink`；
   - `on nope` 退 2、`on huixin` 正常；
   - `install`（无参数查四套）与 `install ivory`（只查一套），贴每段 `ok=1` 与 `rc=`；
   - `HUIXIN_THEME_DIR=$R/huixin-ivory` 兼容形态：`list` 仍列出四套、`count=4`、`rc=0`
     （目录名取 `dirname`）；
   - `HUIXIN_THEME_ROOT` 指向空目录时 `list` 输出 `error=没有找到任何会心主题` 与 `hint=看过的目录：…`，`rc=3`；
   - 每条命令都用 `env -u` 清掉另一个变量与 `XDG_DATA_HOME` 等残留，避免上一轮 shell 里的导出串进来。
4. `## 4. 结论` 对照 `#779` 第 1–5 条逐条写「通过/不通过」，并写明 `#779` 可关闭；
   任一条与任务单期望不符，原样贴实测行并说明差在哪（不许改代码掩盖）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `tools/huixin-theme`、`src/`、`data/`、`CMakeLists.txt`、`VERSION`。
- 不碰用户真实 `~/.config/fcitx5/`、`~/.config/huixin/`、`/usr/share/fcitx5/themes`；不运行 `fcitx5`。
- 文档里不写家目录点目录绝对路径（`/home/<user>/.xxx`），临时路径用 `$S` 或 `/tmp/...` 并注明是临时夹具；
  不出现代理/IDE 工具名。
- 不用仓库外一次性脚本，只用 `bash`、`cat`、`grep`、`mktemp`、`cp`、`sha256sum`。

## 交付物

- `docs/verification/b146.md`：
  - `## 1. 口径`：`HEAD`、临时根构造命令、两套根（`HUIXIN_THEME_ROOT` / `HUIXIN_THEME_DIR`）；
  - `## 3. 原始输出`：上面每条命令的原始输出（含 `rc=`）；
  - `## 4. 结论`：`#779` 第 1–5 条逐条判定 + 关闭结论；
  - `## 5.` 若有不通过项，写明差在哪、交回哪张单。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 8 轮，构建 0–1 次（纯脚本验证，不必为跑脚本编译；调度器自会跑构建门禁）。
**第 3 次 Bash 之前必须写出 `docs/verification/b146.md` 骨架**，第 8 次之前把命令跑完并把原始行填进文档。
命令跑完即收尾，不许在仓库里翻实现。
