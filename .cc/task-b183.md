# 任务：用户态 CLI 统一冒烟脚本 + CI 接入（task-b183，Closes #921）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

八个用户态 CLI（`huixin-settings` / `huixin-theme` / `huixin-dict` / `huixin-import` /
`huixin-learn-report` / `huixin-doctor` / `huixin-replay` / `huixin-probe`）在 b173–b182 里都补齐了
`--version` 与 `--selftest`，但只能逐个手敲，CI 也没跑过任何一个自检。本单加一份冒烟脚本，
一条命令跑齐八个工具的 `--version` / `--selftest`，并接进 CI 的 `build` 任务。

## 已核实事实

以下均在 `origin/main 5d3eb51`（`VERSION=0.3.48`，本机 `./scripts/build.sh` 已通过）上实测：

- 八个工具 `--version` 的实际输出（rc=0，逐字）：
  - `huixin-settings 0.3.48`
  - `huixin-theme 0.3.48`
  - `huixin-dict 0.3.48`
  - `huixin-import 0.3.48`
  - `huixin-learn-report 0.3.48`
  - `huixin-doctor 0.3.48`
  - `huixin-replay 0.3.48`
  - `huixin-probe 0.3.48`
- 八个工具 `--selftest` 末行（rc=0，`XDG_DATA_HOME` / `XDG_CONFIG_HOME` 指向 `mktemp -d`
  空目录，跑完该目录无残留）：
  - `huixin-settings`：`total=57 pass=57 fail=0`
  - `huixin-theme`：`total=26 pass=26 fail=0`
  - `huixin-dict`：`total=8 pass=8 fail=0`
  - `huixin-import`：`total=7 pass=7 fail=0`
  - `huixin-learn-report`：`total=17 pass=17 fail=0`
  - `huixin-doctor`：`total=11 pass=11 fail=0`
  - `huixin-replay`：`total=20 pass=20 fail=0`
  - `huixin-probe`：`total=11 pass=11 fail=0`
- 逐项行格式是 `PASS\t<名字>`（制表符分隔），末行汇总 `total=<n> pass=<n> fail=<n>`；
  参考 `tools/doctor.cpp` 的 `Harness`（b180 定下的口径）。
- `scripts/` 现有脚本：`build.sh`、`check-core-purity.sh`、`check-deb.sh`、`check-delivery.sh`、
  `check-libime-compat.sh`、`driver*.sh`、`merge-pr.sh`、`review-gate.sh`、`supervisor.sh`、
  `watchdog.sh`、`worker.sh`、`perf-baseline.sh`、`measure.sh`、`pr-body.sh`，没有 CLI 冒烟脚本。
- `.github/workflows/ci.yml` 的 `build` 任务（`ubuntu-22.04` + `ubuntu-24.04` 矩阵）步骤顺序：
  checkout → 安装构建依赖 → 配置（`cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr`）
  → 编译（`cmake --build build --parallel "$(nproc)"`）→ 打包 deb → 校验 deb → upload-artifact。
- 版本门禁（`.github/workflows/ci.yml` 的 `version-bump`）：只有
  `src/`、`data/`、`assets/icons/png/`、`CMakeLists.txt` 改动才强制 `VERSION` 变更；本单仍按惯例
  把第三位 +1（`0.3.48 → 0.3.49`），不影响门禁。
- `docs/verification/` 已有 197 份；`docs` 路径脱敏检查会拦 `/home/<用户>/.xxx` 绝对路径。

## 要做

1. 新建 `scripts/check-cli-selftest.sh`（bash，`#!/usr/bin/env bash`，加可执行位 `100755`）：
   - 用法：`scripts/check-cli-selftest.sh [构建目录]`，默认构建目录 `build`（相对仓库根；
     先 `cd "$(dirname "$0")/.."`）；`--help` / `-h` 把用法打到 stdout 退 0；参数多于 1 个
     （除 `--help`/`-h` 外）把用法打到 stderr 退 2。
   - 工具列表写死这八个（顺序固定）：
     `huixin-settings huixin-theme huixin-dict huixin-import huixin-learn-report huixin-doctor huixin-replay huixin-probe`。
   - 从仓库根 `VERSION` 读版本号（去首尾空白），不硬编码 `0.3.49`。
   - 用 `tmp=$(mktemp -d)` 建临时目录，设 `XDG_DATA_HOME="$tmp/data"`、`XDG_CONFIG_HOME="$tmp/config"`，
     `trap` 退出时清掉；不读不写真实 `~/.local/share/huixin`、`~/.config/huixin`，也不碰 `~/.config/fcitx5`。
   - 对每个工具跑两项检查（共 16 项）：
     - `--version`：文件存在且可执行，运行后 rc=0、stdout 逐字等于 `<工具名> <VERSION>`（一行，允许末尾换行）；
       打印 `PASS <工具名> --version (<输出>)`，否则 `FAIL <工具名> --version (<原因>)`。
     - `--selftest`：运行后 rc=0，最后一个非空行匹配
       `^total=([0-9]+) pass=([0-9]+) fail=0$`，且三个数自洽（`total == pass`、`total >= 1`）；
       打印 `PASS <工具名> --selftest (<汇总行>)`，否则 `FAIL <工具名> --selftest (<原因>)`。
     - 缺二进制或不可执行时两项都记 `FAIL`（原因里写「缺少二进制」/「不可执行」），继续跑下一个工具，
       不中断、不 `set -e` 退出。
   - 末行固定 `total=16 pass=<n> fail=<m>`（`pass + fail == 16`），`fail == 0` 退 0，否则退 1；
     stdout 逐项行与末行，诊断（用法错误）走 stderr。
   - 不调用 `dpkg` / `apt` / `fcitx5` / `systemctl`，不改系统路径。
2. `.github/workflows/ci.yml` 的 `build` 任务：在「编译」步骤之后、「打包 deb」之前加一步：
   ```yaml
      - name: 用户态 CLI 冒烟
        run: scripts/check-cli-selftest.sh
   ```
   其它步骤、触发条件、矩阵不动。
3. `VERSION`：开工时 `cat VERSION` 现读，第三位 +1（当前 0.3.48 → 0.3.49）。
4. 不改 `src/`、`data/`、`assets/`、`tools/`、`CMakeLists.txt`、其它 `scripts/`、其它 `docs/`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改八个工具的 `--version` / `--selftest` 输出与行为，不新增/删除工具。
- 不执行 `fcitx5`、`fcitx5-remote`、`dpkg`、`apt`、`systemctl`；不碰 `~/.config/fcitx5/`。
- 文档、注释、提交信息里不出现代理/IDE 工具名。
- 文档里不写 `/home/<用户>/` 绝对路径：临时目录用 `$(mktemp -d)`，贴输出时把 `$HOME` 开头的路径
  改写成 `~` 或 `<临时目录>` 并注明已脱敏。

## 交付物

- `scripts/check-cli-selftest.sh`（可执行）、`.github/workflows/ci.yml` 的一步、`VERSION` 第三位 +1。
- `docs/verification/b183.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行与 `rc=`；
  - `./scripts/check-cli-selftest.sh` 完整 17 行输出与 `rc=`（应含八项 `PASS … --version`、
    八项 `PASS … --selftest`、末行 `total=16 pass=16 fail=0`）；
  - `./scripts/check-cli-selftest.sh build` 的输出与 `rc=`（显式目录参数同结果）；
  - 失败路径：`d=$(mktemp -d); ./scripts/check-cli-selftest.sh "$d" >/tmp/b183-fail.txt 2>&1; echo rc=$?; tail -1 /tmp/b183-fail.txt; grep -c '^FAIL' /tmp/b183-fail.txt`
    （期望 `rc=1`、末行 `total=16 pass=0 fail=16`、`FAIL` 16 行；跑完删掉 `$d`）；
  - 用法路径：`./scripts/check-cli-selftest.sh --help` rc 与首行；`./scripts/check-cli-selftest.sh a b` 的 rc 与 stderr 首行（期望 rc=2）；
  - 不碰真实数据：`tmp=$(mktemp -d); XDG_DATA_HOME=$tmp/d HOME=$tmp/h ./scripts/check-cli-selftest.sh >/dev/null; echo rc=$?; echo "residual=[$(ls -A "$tmp")]"`
    （期望 `rc=0`、`residual=[]`，且脚本自建的临时目录已被清理）；
  - `./scripts/build.sh --deb` 汇总行与 `./scripts/check-deb.sh build/huixin-ime_<VERSION>_amd64.deb`
    末尾汇总行（36/36）；
  - `.github/workflows/ci.yml` 的 `git diff origin/main -- .github/workflows/ci.yml`（只有新增一步）；
  - `git ls-files -s scripts/check-cli-selftest.sh`（模式 `100755`）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 3 次。第 3 次 Bash 之前写出 `docs/verification/b183.md` 骨架，
第 8 次之前改过 `scripts/check-cli-selftest.sh`、`.github/workflows/ci.yml` 与 `VERSION`。
禁止仓库外一次性脚本（夹具用 `mktemp -d` 与普通命令）。

**第 10 分钟前先建 `docs/verification/b183.md` 骨架**（节标题 + 口径写满），再动代码。交付自检只认
`docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，
不许只写「自动项全过」。
