# 任务：b269——金额大写通道默认关闭（task-b269，Closes #1197）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

用户实测：打 `127.0` 时候选窗冒出「壹佰贰拾柒元」把首条抢走，接着打 `ip` 出不来 `IP`。issue #1197 口径：**金额大写通道默认关闭**；关闭时数字与 `.` 按字面直出、不进任何金额候选；保留显式开启路径；探针加默认关闭断言。本单只做开关与默认关闭，**不改开启后的金额交互与金额大写文案**。

## 已核实事实

- 开工先 `cat VERSION` 现读，在其基础上第三位 +1；**不要照抄任何示例号**。
- 金额通道现在**没有开关**：`src/fcitx5/huixin.cpp` 第 1398–1468 行 `keyEvent` 里直接按 `moneyPlain && session->empty() && !state->assocActive && (state->moneyActive || !state->moneyKeys.empty() || moneyDigit)` 收数字与 `.`，与配置无关；`updateUI` 第 976–996 行在 `!state->moneyKeys.empty() && session->empty()` 时挂一条候选，标记 `kMoneyBadge`（第 77 行为 `"额"`）；`commitMoney` 在第 608 行、`flushMoneyRaw` 在第 625 行。
- 关闭时数字本来的路径已经在：`selectionIndex`（第 165 行）在无候选可选时第 1693–1705 行不吞数字键，数字落到底部第 1822 行记尾巴后交回应用；`Punctuation`/`SmartPunctuation` 打开时数字后的 `.` 走半角，所以关闭金额后 `127.0` 逐键原样交给应用、`ip` 照常进拼音缓冲。
- 配置链路：`src/core/config.h` 的 `CoreConfig`（第 36–58 行）没有金额项；宿主 `src/fcitx5/config.h` 的 `FCITX_CONFIGURATION(HuixinConfig, ...)`（第 45 行起）没有金额项；`src/fcitx5/config.cpp` 的 `sanitizeConfigRaw()`（第 161–182 行）末尾点 `sanitizeBool(raw, "ShowFullPinyin")`；CLI 键表在 `tools/config_keys.cpp`：`configKeys()`（第 48 行起）、`isBoolKey()`（第 98 行起）、`readKeyValue()`（第 115 行起）、`setValue` 同文件。
- 探针现状（开工实测为准）：`./build/huixin-money-probe` 末行 `total=21 pass=21 fail=0`（纯函数，旧口径 8 条正常用例，含 `1234 → 壹仟贰佰叁拾肆元整`、`1234.56 → 壹仟贰佰叁拾肆元伍角陆分`；**这些大写文案本单不动**）；`./build/huixin-money-key-probe` 末行 `total=18 pass=18 fail=0`，在空 `XDG_CONFIG_HOME` 下起 `Engine` 直接断言金额通道开启行为；`./build/huixin-key-probe` 也有一条串金额断言（`tools/key_probe.cpp` 第 295–430 行），它用 `engine.setConfig(raw)` 显式设了 `PageSize`/`Punctuation`/`SmartPunctuation`；`./build/huixin-config-probe --cases tests/config/cases.tsv` 的默认值断言在 `tests/config/cases.tsv` 第 5–24 行。
- `huixin-settings` 的配置键清单走同一份 `tools/config_keys.cpp`，默认值来自 `CoreConfig`；加配置项后 `--selftest` 的用例总数以实测为准，别写死旧数字。

## 要做

1. **加配置项 `MoneyUpper`，默认 `false`**：`CoreConfig` 加 `ConfigValue<bool> MoneyUpper{false};`；宿主 `HuixinConfig` 加 `ToolTipBool MoneyUpper`（键名 `MoneyUpper`，标题「金额大写」，默认取 `kCoreDefaults.MoneyUpper.value()`，说明写「打开后空缓冲打数字/小数点转为大写金额候选；默认 false，数字按字面直出」）；`sanitizeConfigRaw()` 加 `sanitizeBool(raw, "MoneyUpper")`；`tools/config_keys.cpp` 的 `configKeys()`、`isBoolKey()`、`readKeyValue()`、写值分支都补上 `MoneyUpper`。
2. **keyEvent 与 updateUI 按开关分流**：`config_.MoneyUpper.value()` 为 `false` 时整块金额通道跳过（不碰 `moneyKeys`/`moneyText`/`moneyActive`，不吞数字键、不吞 `.`、不改 `kMoneyBadge`、候选窗不出现金额条）；为 `true` 时行为与现状一字不变（含 `1` 选金额、Backspace、Esc、字母 flush、`.5` 前导点归标点、第二个点吞掉、`1234` 后 `ip` 仍能出 `IP`）。
3. **老配置兼容**：`huixin.conf` 里没有 `MoneyUpper` 时按 `false`；显式写 `MoneyUpper=true` 的用户沿用旧行为；坏值（`maybe`）按默认 `false` 兜底，走现有 `sanitizeBool`。
4. **探针断言**（全部按默认关闭口径，贴原始输出）：
   - `huixin-money-probe` 保持 `total=21 pass=21 fail=0`（不改大写文案）。
   - `huixin-money-key-probe`：给 `FakeInputContext` 的 `forwardKeyImpl` 记下透传给应用的数字/`.` 键，拆成两段——**默认关闭段**（空 `XDG_CONFIG_HOME` 起 `Engine`，不调 `setConfig` 开金额）：打 `127.0` 后候选窗为空、透传键序列恰为 `127.0`、上屏文本里没有「金额」「额」标记；接着打 `ip` 候选首条仍能出 `IP`（或含 `IP` 的拼音候选，贴实际首条）；打 `1234` 后数字 1–9 不做金额选择、无金额候选；**显式开启段**：对同一个 `Engine` 调 `setConfig` 把 `MoneyUpper` 设为 `True`（保留 `PageSize=5` 等原值），现有 18 条金额断言全部照旧通过。
   - `huixin-key-probe`：原有 `setConfig` 里补 `MoneyUpper=True`，原有断言全过；另加一条默认关闭断言（空配置起的 `Engine`，打 `3.` 透传字面、无 `叁元整` 候选）。
   - `huixin-config-probe --cases tests/config/cases.tsv`：`tests/config/cases.tsv` 的「默认值」与 `missing` 两段补 `expect MoneyUpper=false`，另加 `set MoneyUpper=true` → `expect MoneyUpper=true`、`set MoneyUpper=maybe` → 兜住 `false`；末行 `fail=0`。
5. `./scripts/build.sh` 通过；`./scripts/build.sh --deb` 出 `build/huixin-ime_<新版本>_amd64.deb`；`bash scripts/check-deb.sh build/huixin-ime_<新版本>_amd64.deb` 末行 `fail=0`；`bash scripts/check-cli-selftest.sh` 末行 `fail=0`（若总数因配置键变化，贴实际数）。
6. `VERSION` 第三位 +1（开工 `cat VERSION` 现读后 +1，不要写死）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改金额大写文案（`moneyUpper()` 输出一字不动）；**不要**把「默认关闭断言」作废，也不要改成「金额默认开启」。
- 不改 `kMoneyBadge` 文案、不改开启后的数字选词/空格/回车/小数点交互；不改 `docs/verification/` 以外与金额无关的模块。
- 不启动真窗口、不改 `~/.config/fcitx5/`，不碰 `fcitx5`、`dpkg`、`apt`、`systemctl`，不碰用户桌面。
- 不新增外部依赖；文档、注释、提交信息、验证文档里不出现代理/IDE 工具名；验证文档里不写家目录点目录绝对路径，临时路径写成 `<tmp>`。

## 交付物

- `src/core/config.h`、`src/fcitx5/config.h`、`src/fcitx5/config.cpp`、`src/fcitx5/huixin.cpp`、`tools/config_keys.cpp` 的 `MoneyUpper` 配置与默认关闭分流；`tools/money_key_probe.cpp`、`tools/key_probe.cpp`、`tests/config/cases.tsv` 的断言；`VERSION` 第三位 +1。
- `docs/verification/b269.md`，必须有 `## 3. 原始输出`（PR 正文自动摘这一节）：
  - `git diff origin/main --stat`（只应含上列文件、`docs/verification/b269.md`、`VERSION`）；
  - `cat VERSION` 与 `git grep -n "MoneyUpper" -- src/ tools/ tests/`；
  - `./build/huixin-money-probe` 末行 `total=21 pass=21 fail=0`；
  - `./build/huixin-money-key-probe` 末行与默认关闭段/显式开启段各自的 PASS 行（`total` 贴实际值）；
  - `./build/huixin-key-probe` 末行与默认关闭 PASS 行；
  - `./build/huixin-config-probe --cases tests/config/cases.tsv` 末行 `fail=0`，另贴 `./build/huixin-settings list`（或 `get MoneyUpper`）在空配置下输出 `MoneyUpper=false`、写 `MoneyUpper=true` 后读回 `true`；
  - 空 `XDG_CONFIG_HOME=<tmp>/conf` 下 `./build/huixin-money-key-probe` 默认关闭段原始输出（`127.0` 透传键序列、无金额候选、`ip` 候选）；
  - `./scripts/build.sh` 末尾 8 行（退出码 0）；`./scripts/build.sh --deb` 出包路径；`bash scripts/check-deb.sh <deb>` 末行 `fail=0`；`bash scripts/check-cli-selftest.sh` 末行 `fail=0`；`git diff --check` 无输出。
- `## 4. 结论` 一节逐条核对上面 1–6，并写一段「如何显式开启」：`huixin.conf` 写 `MoneyUpper=True` 或 `huixin-settings set MoneyUpper true`（二选一按实际工具实现写）。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 14 轮，构建最多 3 次。**第 10 分钟前先建 `docs/verification/b269.md` 骨架**（节标题 + 口径写满），再改代码。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
