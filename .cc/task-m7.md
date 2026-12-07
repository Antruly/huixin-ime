你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/VERSIONING.md、.github/issues/M7.md（本单做全部小节）。对应 issue：https://github.com/Antruly/huixin-ime/issues/42

# 任务：M7 打包与图标

把 deb 补齐：六档图标、显式依赖、许可证、统一包校验脚本；同时修好 tag 构建缺开发包的回归。不改输入法行为。

## 允许改动的文件

- `CMakeLists.txt`
- `scripts/check-deb.sh`（新增）
- `.github/workflows/ci.yml`（只改「校验 deb 内容与版本」这一步）
- `.github/workflows/release.yml`（apt 行 + 新增一步校验）
- `VERSION`（改成 `0.1.8`）

**不要**动 `src/`、`data/`、`assets/`、`tests/`、`docs/`、`tools/`、`AGENTS.md`、`.cc/`。

## 执行预算（硬性）

80 轮。顺序固定：

1. 先写 `scripts/check-deb.sh`，拿现有 `build/huixin-ime_0.1.7_amd64.deb` 跑通（版本断言会 FAIL，这是预期；除版本外其余必须 PASS）。
2. 再改 `CMakeLists.txt`：图标 foreach、Depends/Recommends、许可证、Homepage。
3. 重新 `./scripts/build.sh --deb`，本机 deb 版本变 `0.1.8`，脚本全 PASS。
4. 最后改两个 workflow，用 `bash -n` 之外不要尝试本地跑 workflow。

- 禁止在 `/tmp` 写原型；临时文件一律 `build/` 下。
- 每 20 轮 `git status --porcelain` 自查。
- 连续两轮无改动就停，写卡点。

## 已核实的事实（本机实测，直接用）

- `assets/icons/png/huixin-{16,22,24,48,128,256}.png` 都在，`file` 报的尺寸依次是 16/22/24/48/128/256，RGBA PNG。**不需要重新渲染图标**。
- `CMakeLists.txt:122-126` 现在是 `foreach(size 48 128 256)`，装到 `${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps`，`RENAME huixin.png`。
- `CMakeLists.txt:145-146` 的 Depends 现在是 `fcitx5 (>= 5.0.0), libimepinyin0, libime-data, libime-data-language-model`；`CMakeLists.txt:147` 是 `CPACK_DEBIAN_FILE_NAME DEB-DEFAULT`，产物名 `huixin-ime_<VERSION>_<arch>.deb`（本机 0.1.7 产物就是 `huixin-ime_0.1.7_amd64.deb`）。
- `libhuixin.so` 的 `readelf -d` NEEDED 含 `libFcitx5Config.so.6`、`libFcitx5Core.so.7`、`libIMECore.so.0`、`libIMEPinyin.so.0`，对应 Ubuntu 包名 `libfcitx5config6`、`libfcitx5core7`、`libimecore0`、`libimepinyin0`；这四个在 22.04 / 24.04 都存在（`apt-cache depends fcitx5` 已确认 fcitx5 传递拉入 config6）。
- `.github/workflows/release.yml:38-39` 的 apt 行只有 `build-essential cmake fcitx5 libfcitx5core-dev`，**缺 `libfcitx5config-dev`**；M6 起 `find_package(Fcitx5Config REQUIRED)`，tag 构建会在这里失败。
- `.github/workflows/ci.yml:38` 起是「校验 deb 内容与版本」，现有断言用 `dpkg-deb -c "$deb" > /tmp/deb-list.txt` 再 grep；注释写明直接 `| grep -q` 会因 SIGPIPE + `pipefail` 误判，脚本里照这个写法。
- `dpkg-deb -c` 清单里的路径带 `./` 前缀；`dpkg-deb -x <deb> build/pkg-root` 可解包，不碰系统路径。
- 本机 `build/` 下已有 0.1.7 的 deb 可当脚本的「版本不符」反例。
- CI 的 build 矩阵是 `ubuntu-22.04` / `ubuntu-24.04`，两边都跑 cpack 与校验；workflow 改动必须两版都能过。
- `scripts/build.sh --deb` 走 `cmake --build build && (cd build && cpack -G DEB)`，产物在 `build/`。

## `scripts/check-deb.sh` 规格

```bash
scripts/check-deb.sh <deb 路径>
```

- `set -euo pipefail`；参数缺失或文件不可读 → 退出码 `2`；有 FAIL → `1`；全过 → `0`。
- 逐条输出 `PASS <项>` / `FAIL <项>: <原因>`，末行 `total=N pass=N fail=N`；FAIL 不 early-exit，一次跑完所有项。
- 解包目录 `build/pkg-root`，开始前 `rm -rf` 该目录（脚本内只删这一个固定路径），结束后保留还是清理由你定，但不能再留别的临时文件。
- 断言（对应 issue §3 的七条）：
  1. `Package=huixin-ime`、`Version=$(cat VERSION)`、`Architecture=$(dpkg --print-architecture)`；
  2. 清单含 `./usr/lib/<multiarch>/fcitx5/libhuixin.so`（用 `dpkg-deb -f Architecture` 拼路径或直接 grep `fcitx5/libhuixin.so`）、`fcitx5/addon/huixin-addon.conf`、`fcitx5/inputmethod/huixin.conf`、`huixin/typos.tsv`；
  3. `usr/bin/` 下五个：`huixin-replay`、`huixin-probe`、`huixin-session-probe`、`huixin-learn-probe`、`huixin-config-probe`；
  4. 六档 `hicolor/<N>x<N>/apps/huixin.png` 全在，且解包后的文件 `file` 输出含 `<N> x <N>`；
  5. addon conf 里 `Configurable=True`，inputmethod conf 里 `Icon=huixin`；
  6. `Depends` 含 `fcitx5` 与 `libfcitx5config6`，`Recommends` 含 `fcitx5-config-qt`；
  7. `usr/share/doc/huixin-ime/copyright` 存在且非空。
- 涉及路径的断言全部基于 `dpkg-deb -c` 落盘的清单文件与解包目录，不读系统 `/usr`。

## 步骤

1. `./scripts/build.sh` 确认基线绿。
2. 写 `scripts/check-deb.sh`（`chmod +x`），对 `build/huixin-ime_0.1.7_amd64.deb` 跑一次，确认只有版本/依赖类断言 FAIL。
3. `CMakeLists.txt`：
   - `foreach(size 16 22 24 48 128 256)`；
   - Depends 改成 `fcitx5 (>= 5.0.0), libfcitx5config6, libfcitx5core7, libimepinyin0, libimecore0, libime-data, libime-data-language-model`；
   - `CPACK_DEBIAN_PACKAGE_RECOMMENDS "fcitx5-config-qt"`；
   - `CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"`；
   - `CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/Antruly/huixin-ime"`。
4. `VERSION` 改 `0.1.8`（必须在改 `CMakeLists.txt` 的同一提交里，`version-bump` 门禁会查）。
5. `./scripts/build.sh --deb`，确认产物 `build/huixin-ime_0.1.8_amd64.deb`，脚本全 PASS。
6. `ci.yml`：把「校验 deb 内容与版本」的 `run:` 改成调 `scripts/check-deb.sh build/*.deb`（保留 `echo "产物: $deb"` 之类打印可以，但不要再重复手写断言）。
7. `release.yml`：apt 行加 `libfcitx5config-dev`；`for f in build/*.deb; do cp ...; done` 之后加一步，对 `dist/*.deb` 逐个跑 `scripts/check-deb.sh`。
8. 两个 workflow 改完 `git diff` 自查：除上述位置外不应有其它改动。

## 交付检查表（缺一条就算没做完）

```bash
./scripts/build.sh
cat VERSION                                   # 0.1.8
./scripts/build.sh --deb
scripts/check-deb.sh build/huixin-ime_0.1.8_amd64.deb; echo "exit=$?"
dpkg-deb -c build/huixin-ime_0.1.8_amd64.deb | grep -E 'hicolor/(16x16|22x22|24x24|48x48|128x128|256x256)/apps/huixin.png'
dpkg-deb -f build/huixin-ime_0.1.8_amd64.deb Depends Recommends
scripts/check-deb.sh build/不存在的.deb; echo "exit=$?"      # 期望 2
sha256sum build/huixin-ime_0.1.8_amd64.deb
```

- 正例 `fail=0`、退出码 `0`；反例退出码 `2`；
- 六档图标全部在清单里；
- `Depends` 含 `libfcitx5config6`，`Recommends` 含 `fcitx5-config-qt`；
- `dpkg-deb -c` 里能看到 `/usr/share/doc/huixin-ime/copyright`。

## 明确禁止

- 不执行 `dpkg -i`、`apt`、`sudo`、`fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`systemctl`、`fcitx5-configtool`。
- 不写 `/usr`、不写 `~/.config/fcitx5/`、不写 `~/.local/share/huixin/`；解包只到 `build/pkg-root`。
- 不改图标 PNG、不改 `data/`、不改 `src/`、不改探针输出格式。
- 不 `git commit`、不 `git push`、不开 PR、不关 issue、不建/切分支：改动只留在工作区交给 supervisor。
- 代码、注释、提交信息、脚本输出里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. 交付检查表每条命令的原始输出与 `echo $?`（含反例）
4. `scripts/check-deb.sh` 对 0.1.8 deb 的完整输出
5. 取舍说明（10 行以内）：为什么依赖写成固定包名、为什么用 shell 而不是新增 C++ probe、为什么 copyright 走 `CPACK_RESOURCE_FILE_LICENSE`
