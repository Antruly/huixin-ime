# 任务：CI 与 Release 增加 Ubuntu 26.04 第三轨（task-b191，Closes #947）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`docs/ROADMAP.md` M14 第三条是「b100 打包：PPA / 24.04 + 26.04 双轨」。CI 与 Release 现在只构建 22.04 与 24.04 两轨，26.04 从未在 CI 上验过。本单把 26.04 加进两个工作流的构建矩阵，文档同步成三轨。PPA 源包不在本单。

## 已核实事实

均在 `origin/main 38528ce`（`VERSION=0.3.56`）上确认：

- `.github/workflows/ci.yml:16-22`：`build` job `name: build (${{ matrix.os }})`，矩阵 `os: [ubuntu-22.04, ubuntu-24.04]`，`fail-fast: false`；steps 依次 checkout → 装依赖（`build-essential cmake fcitx5 libfcitx5core-dev libfcitx5config-dev libimecore-dev libimepinyin-dev libboost-dev qtbase5-dev`）→ cmake 配置/编译 → `scripts/check-cli-selftest.sh` → `cpack -G DEB` → `scripts/check-deb.sh` → 上传 artifact `huixin-deb-${{ matrix.os }}`。
- `.github/workflows/release.yml:31-32`：`build` job 同款矩阵 `os: [ubuntu-22.04, ubuntu-24.04]`；`:50` 产物改名 `dist/huixin-ime_$(cat VERSION)_$(dpkg --print-architecture)_${{ matrix.os }}.deb`；`publish` job 需要 `build`。
- `docs/VERSIONING.md:64-70` 发布产物命名块只列 22.04 / 24.04 两个 deb + SHA256SUMS；`:74-79` 表格写「仅 `.deb`（amd64）｜ Ubuntu 22.04+（22.04 / 24.04 双构建验证）」，`:79` 明写 0.x 不出源码 tarball（本单不碰 PPA）。
- `docs/RELEASE-CHECKLIST.md:70` 写「tag 触发 Release 工作流：22.04 / 24.04 各出一个 deb + SHA256SUMS，0.x 自动标 pre-release」；`:74` 写「Release 页面三个资产都在（两个 deb + 校验和）」。
- 上游 `actions/runner-images` 最新 release 已带 Ubuntu 26.04 镜像（tag `ubuntu26/20261214.36`，OS Version 26.04.1 LTS），GitHub 托管的 `ubuntu-26.04` 标签可用。
- `.github/workflows/ci.yml:77-84` 的 `lint` 作业扫 `docs` 里的家目录点目录绝对路径，只放行 `~/.local/opt/huixin-deps/`、`~/.local/share/qingjian/`；验收文档里的临时路径写 `/tmp/...` 或脱敏成 `~/...`。
- `scripts/check-deb.sh` 206 行，b190 验收时末行 `total=39 pass=39 fail=0`；它按 `dpkg --print-architecture` 比对 `Architecture` 字段，与构建机架构无关。
- 本机 26.10 上 `./scripts/build.sh` 会退回 `~/.local/opt/huixin-deps/usr` 本地前缀，能完成构建与 `--deb`；这是 26.10 的证据，不替代 26.04 轨。
- 本仓库惯例：进 `main` 的 PR 把 `VERSION` 第三位 +1（`0.3.56` → `0.3.57`）。

## 要做

1. `.github/workflows/ci.yml` 的 `build` 矩阵改成 `os: [ubuntu-22.04, ubuntu-24.04, ubuntu-26.04]`，其它步骤与依赖命令行**原样不动**。
2. `.github/workflows/release.yml` 的 `build` 矩阵同样加 `ubuntu-26.04`，`publish` 逻辑不动（三个 deb 自动进同一目录）。
   - 只有实测某包在 26.04 上装不上时才允许改：做法是在装依赖步骤里给 26.04 分支单独换包名（如 `if [ "${{ matrix.os }}" = "ubuntu-26.04" ]; then ...`），22.04 / 24.04 分支命令行一个字不改；验收文档必须贴出 CI 失败日志与更换理由。
3. `docs/VERSIONING.md`：
   - `§4` 产物命名块补一行 `huixin-ime_0.1.1_amd64_ubuntu-26.04.deb`（保持示例版本号的写法）；
   - `§5` 表格 `0.x` 行支持范围改成「Ubuntu 24.04+（22.04 / 24.04 / 26.04 三构建验证）」——22.04 仍在矩阵里，写成「Ubuntu 22.04+（22.04 / 24.04 / 26.04 三构建验证）」；
   - 其余不动，`§5:79` 禁止 0.x 出源码 tarball 那句保留。
4. `docs/RELEASE-CHECKLIST.md`：`:70` 附近改成「22.04 / 24.04 / 26.04 各出一个 deb + SHA256SUMS」；`:74` 资产清单改成「三个 deb + 校验和，共四个资产」。
5. `VERSION` 写 `0.3.57`。
6. 验收文档 `docs/verification/b191.md`，五节：`## 1. 改动范围`、`## 2. 检查项与口径`、`## 3. 原始输出`、`## 4. 结论`、`## 5. 未覆盖项`；
   `## 3. 原始输出` 贴真实命令与原始输出：
   - `git diff origin/main` 全文（只应含 `.github/workflows/ci.yml`、`.github/workflows/release.yml`、`docs/VERSIONING.md`、`docs/RELEASE-CHECKLIST.md`、`VERSION`、`docs/verification/b191.md`、`.cc/task-b191.md`）；
   - `./scripts/build.sh` 退出码 0；
   - `./scripts/build.sh --deb` 出 `build/huixin-ime_0.3.57_amd64.deb`；
   - `bash scripts/check-deb.sh build/huixin-ime_0.3.57_amd64.deb` 完整输出末行 `total=39 pass=39 fail=0`；
   - `git grep -n 'ubuntu-26.04' .github/workflows` 输出；
   - CI：本 PR 的 check 列表（每项名称与结论），必须有 `build (ubuntu-26.04)` 且 SUCCESS；用 `gh pr checks <PR号>` 或 CI 运行 URL 的原始输出，不许手写摘要；
   - `git diff --check` 输出。
7. 收尾：`bash scripts/check-cli-selftest.sh` 末行仍 `total=36 pass=36 fail=0`（证明本单没碰工具）。 

## 不许

- 不改 `src/`、`tools/`、`scripts/`、`CMakeLists.txt`、`data/`、`assets/`。
- 不碰 `.github/workflows/ci.yml` 的 `lint`、`version-bump` 作业与 `release.yml` 的 `verify`、`publish` 作业逻辑。
- 不改 `VERSION` 第二位、不打 tag、不发 release。
- 不写任何 AI / 代理 / IDE 工具名；不出现 `/home/<用户>/...` 绝对路径。
- 不跑 `fcitx5` / `dpkg -i` / `apt` / `systemctl`，不改 `~/.config/fcitx5/`。

## 交付物

- `.github/workflows/ci.yml`、`.github/workflows/release.yml` 的矩阵改动。
- `docs/VERSIONING.md`、`docs/RELEASE-CHECKLIST.md`、`VERSION`(`0.3.57`)、`docs/verification/b191.md`。
- 验收文档里 CI 每项结论为原始输出（含 `build (ubuntu-26.04)` SUCCESS），本地构建与 check-deb 原始输出齐全。

## 预算

最多 40 轮，构建最多 4 次。第 10 轮前矩阵与文档改完并推上去跑 CI；若 26.04 缺包，第 20 轮前给出替换方案并复跑 CI；第 30 轮前验收文档初稿落地。CI 若因外部 runner 故障红，不硬撑，把现状写进验收文档并写明哪一项红、原始日志链接。
