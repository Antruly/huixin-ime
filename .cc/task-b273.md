# 任务：b273——金额大写通道补验收：探针默认关闭/显式开启两段断言 + 配置键表（task-b273，Closes #1197）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

issue #1197 的默认关闭实现已进 main（PR #1203，`src/fcitx5/config.h` 的 `Money` 默认 `false`、`huixin.cpp` 两处按 `config_.Money.value()` 拦），但只改了 4 个文件：没有 `docs/verification/b269.md`，探针断言没补，`tools/config_keys.cpp` 与 `tests/config/cases.tsv` 也没登记 `Money`。结果 `huixin-money-key-probe`/`huixin-key-probe` 仍按「金额默认开」断言，`huixin-settings` 读不到 `Money`。本单只补验收与键表，不改引擎行为。

## 已核实事实

- 开工先 `cat VERSION` 现读，在其基础上第三位 +1；不要照抄任何示例号。
- 已进 main 的实现（`git show 03e950c:src/fcitx5/config.h`）：`ToolTipBool Money{this, "Money", "金额大写", false, ...}`（第 117 行起），默认 `false`；`src/fcitx5/config.cpp:178` 有 `sanitizeBool(raw, "Money");`；`src/fcitx5/huixin.cpp:978` 与 `:1410` 两处判 `config_.Money.value()`，候选标记 `kMoneyBadge = "金额："`（第 77 行）。`src/core/config.h` 的 `CoreConfig` 里没有金额项（金额通道只在 fcitx5 宿主层）。
- `tools/config_keys.cpp` 没有 `Money`：第 47 行 `configKeys()` 的布尔键清单、第 107 行 `isBoolKey()`、第 163 行起的 `readKeyValue()` 都只有 `Shuangpin`/`ShowFullPinyin`/`Traditional` 等，没有 `Money`。`huixin-settings get Money` 现状读不到。
- `tests/config/cases.tsv` 第 5–24 行「默认值」与 `missing` 两段逐项 `expect`，没有 `Money`。
- `tools/money_key_probe.cpp` 全文没有任何 `Money`/`setConfig` 调用：它按「空配置起 Engine 即有金额候选」断言，`Money` 默认 `false` 后这一支必红；`tools/key_probe.cpp` 同样没有 `Money`，它那条 `1234` 金额断言（约第 295–430 行）也按旧默认断言。
- `docs/verification/b269.md` 不在 main（`git ls-tree --name-only origin/main docs/verification/ | grep b269` 无输出）。

## 要做

1. **配置键表补 `Money`**：`tools/config_keys.cpp` 的 `configKeys()` 加 `"Money"`、`isBoolKey()` 认它、`readKeyValue()` 返回 `config.Money.value()`、写值分支能设 `Money=true/false`。改完 `./build/huixin-settings get Money` 在空配置下输出 `false`，`set Money true` 后读回 `true`。
2. **`huixin-money-key-probe` 拆两段**：在 `tools/money_key_probe.cpp` 加配置开关；**默认关闭段**（空 `XDG_CONFIG_HOME` 起 `Engine`，不设 `Money`）：用 `FakeInputContext` 的 `forwardKeyImpl` 记下透传键，打 `127.0` 后候选窗为空、透传键序列恰为 `127.0`、无 `金额：` 候选；接着打 `ip` 候选首条仍出 `IP`（贴实际首条）；打 `1234` 时数字 1–9 不做金额选择、无金额候选。**显式开启段**：对同一个 `Engine` 调 `setConfig` 把 `Money` 设为 `True`（保留原有 `PageSize` 等），原有 18 条断言全部照旧通过。末行 `total=<实际> pass=<实际> fail=0`。
3. **`huixin-key-probe` 适配**：原 `setConfig` 里补 `Money=True`，原有断言全过；另加一条默认关闭断言（空配置起 `Engine`，打 `3.` 透传字面 `3.`、无 `叁元整` 候选）。
4. **`tests/config/cases.tsv`**：「默认值」与 `missing` 两段补 `expect Money=false`；加 `set Money=true` → `expect Money=true`、`set Money=maybe` → 兜住 `false`。`./build/huixin-config-probe --cases tests/config/cases.tsv` 末行 `fail=0`。
5. **`huixin-money-probe` 保持 `total=21 pass=21 fail=0`**（大写文案一字不改）。
6. 构建与打包：`./scripts/build.sh` 通过；`./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`；`bash scripts/check-deb.sh <deb>` 末行 `fail=0`；`bash scripts/check-cli-selftest.sh` 末行 `fail=0`（总数按实测贴）。
7. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1，不要写死）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改金额大写文案、不改 `kMoneyBadge`、不改 `src/` 里的引擎行为（本单只补配置键表、探针与文档；若探针暴露 `Money` 开关本身有 bug，只允许改 `src/fcitx5/config.cpp`/`huixin.cpp` 的开关判定并在文档写明）。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖；文档、注释、提交信息、验证文档里不出现代理/IDE 工具名；验证文档里不写家目录点目录绝对路径，临时路径写成 `<tmp>`。

## 交付物

- `tools/config_keys.cpp`、`tools/money_key_probe.cpp`、`tools/key_probe.cpp`、`tests/config/cases.tsv`、`VERSION` 第三位 +1。
- `docs/verification/b269.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含上列文件、`docs/verification/b269.md`、`VERSION`）；
  - `cat VERSION` 与 `git grep -n "Money" -- tools/ tests/`；
  - `./build/huixin-money-probe` 末行 `total=21 pass=21 fail=0`；
  - `./build/huixin-money-key-probe` 末行与默认关闭段/显式开启段各自 PASS/FAIL 行（`total` 贴实际值）+ 空 `XDG_CONFIG_HOME=<tmp>/conf` 下的默认关闭段原始输出（`127.0` 透传键序列、无金额候选、`ip` 候选首条）；
  - `./build/huixin-key-probe` 末行与默认关闭 PASS 行；
  - `./build/huixin-config-probe --cases tests/config/cases.tsv` 末行 `fail=0`；
  - `./build/huixin-settings get Money` 空配置下输出 `false`、`set Money true` 后读回 `true`；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；`./scripts/build.sh --deb` 出包路径；`bash scripts/check-deb.sh <deb>` 末行；`bash scripts/check-cli-selftest.sh` 末行；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–7，并写一段「如何显式开启」：`huixin.conf` 写 `Money=True` 或 `huixin-settings set Money true`（按实际工具写）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 3 次。**第 10 分钟前先建 `docs/verification/b269.md` 骨架**（节标题 + 口径写满），再改探针。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
