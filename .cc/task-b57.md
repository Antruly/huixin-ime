# 任务：备用集开关与空闲触发时长（task-b57，Closes #417）

## 背景

备用集（组句时 `↑` 切到另一组候选）现在恒定开启，切进门槛 3 s、自动退回 10 s
都写死在 `src/smartset.h` 的常量里。设置页看不到，命令行也改不了。
这一单只把「开/关」和「空闲几秒才切」交给配置，其余行为一个字节不变。

## 已核实事实

- 开工时 `origin/main` = `bf89375`，`VERSION` = `0.2.37`。本单只动第三位。
- `src/config.h:45` 起是 `FCITX_CONFIGURATION(HuixinConfig, …)`，现有 15 个配置键；
  `PageSize` 用 `fcitx::IntConstrain(kPageSizeMin, kPageSizeMax)` 并配 `ToolTipAnnotation`。
- `src/config.cpp` 的 `sanitizeConfigRaw()` 按 `PageSize` 的写法夹取越界值（同一份表里加）。
- `src/smartset.h:86` `inline constexpr auto kSmartIdleTrigger = 3000ms;`，
  `handleUp()` 在 `src/smartset.cpp:310` 用它判「停手够久」。
- `src/huixin.cpp:1242` 是唯一的 `state->smart.handleUp(input, now);` 调用点，
  紧挨着的 `else` 调 `handleDown()`；两者都在 `!session->empty()` 且键为 `↑`/`↓` 的分支里。
- `src/huixin.cpp:1088` 附近的 `configureSmart(state, true)` 只在首次与密码框之间切换；
  关掉备用集要能立刻生效，不能只在「首次配置」那一刻生效。
- `tools/config_keys.cpp:44` `configKeys()` 是 `huixin-settings get/set` 认的键名单；
  `tests/config/cases.tsv` 的「默认值」「缺文件」两个 case 列出全部默认值。
- 探针命令：`./build/huixin-config-probe --cases tests/config/cases.tsv`、
  `./build/huixin-smartset-probe`（无参数，末行 `total= pass= fail=`）、
  `./build/huixin-settings --selftest`。

## 要做

1. `src/config.h`：在 `Assoc` 之后加两项，写法照 `PageSize` / `Punctuation`：

   ```cpp
   ToolTipBool SmartSet{
       this, "SmartSet", "智能备用集", true, {}, {},
       fcitx::ToolTipAnnotation("智能备用集，取值 true/false；打开后组句时按 "
                                "↑ 切到另一组候选，默认开。")};
   ToolTipInt SmartSetSeconds{
       this, "SmartSetSeconds", "备用集触发空闲", 3,
       fcitx::IntConstrain(kSmartSetSecondsMin, kSmartSetSecondsMax), {},
       fcitx::ToolTipAnnotation("备用集触发空闲（秒），取值 1–10，默认 3。")};
   ```

   常量放 `kPageSizeMin/Max` 旁边：`kSmartSetSecondsMin = 1`、`kSmartSetSecondsMax = 10`。
2. `src/config.cpp` 的 `sanitizeConfigRaw()`（158 行起）：照 `PageSize` 那行加
   `sanitizeInt(raw, "SmartSetSeconds", kSmartSetSecondsMin, kSmartSetSecondsMax);`，
   照 `Assoc` 那行加 `sanitizeBool(raw, "SmartSet");`。
3. `src/smartset.h`：给 `SmartController` 加

   ```cpp
   /// 空闲多久之后 ↑ 才切进备用集。默认取 kSmartIdleTrigger。
   void setIdleTrigger(std::chrono::milliseconds ms) { idleTrigger_ = ms; }
   ```

   私有成员 `std::chrono::milliseconds idleTrigger_{kSmartIdleTrigger};`；
   `handleUp()` 里把 `kSmartIdleTrigger` 换成 `idleTrigger_`，常量本身保留。
4. `src/huixin.cpp`：
   - `configureSmart()` 里按 `config_.SmartSet.value()` 决定装不装来源钩子；
     关掉时清空 `setSources({})` 并 `setLearningEnabled(false)`，
     且要能在每个输入框生效，不能只在 `smartConfigured` 首次为 false 时生效。
   - 开着的分支里调用 `state->smart.setIdleTrigger(std::chrono::milliseconds(
     config_.SmartSetSeconds.value() * 1000))`。
   - `↑`/`↓` 那段：`SmartSet` 关掉时不调 `handleUp`/`handleDown`、不吞键，
     让按键照常交给应用（沿用该分支里「非组句照常交给应用」的现有写法）。
5. `tools/config_keys.cpp`：`configKeys()` 加 `"SmartSet"`、`"SmartSetSeconds"`。
6. `tests/config/cases.tsv`：在「默认值」「缺文件」两个 case 里补
   `expect SmartSet=true`、`expect SmartSetSeconds=3`；新增一个 case「备用集触发时长夹取」：
   `set SmartSetSeconds=0` → `1`、`set SmartSetSeconds=99` → `10`、
   `set SmartSetSeconds=5` → `5`、`set SmartSet=false` → `false`。
7. `tools/smartset_probe.cpp`：新增两条断言（不动已有条目）——
   `setIdleTrigger(1000ms)` 后 `lastAction + 1200ms` 时 `handleUp` 切进备用集（`active()==true`）；
   `setIdleTrigger(3000ms)` 后同样 1200 ms 时不切（`active()==false`）。
8. `VERSION` 第三位 +1：`0.2.37` → `0.2.38`；开工时 main 若已更高，以当时实值 +1。

## 不许

- 不开放 10 s 自动退回时长、不改备用集打分与去重、不动主候选排序。
- 改 `src/huixin.cpp` 只许动第 4 条点名的那几处，不顺手重排 `keyEvent`。
- 不写 `/tmp` 或仓库外的一次性脚本；数字只来自 `./build/huixin-*`。
- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改 `src/config.{h,cpp}`、`src/smartset.{h,cpp}`、`src/huixin.cpp`、`tools/config_keys.cpp`、
  `tools/smartset_probe.cpp`、`tests/config/cases.tsv`、`VERSION`、`docs/verification/b57.md`。
- 不改 `data/`、`CMakeLists.txt`、`assets/`，不碰学习、标点、双拼、联想语义。
- 文字、注释、提交信息里不出现代理 / IDE 工具名。

## 交付物

- 上述配置键与三处接线。
- `docs/verification/b57.md`，`## 3. 原始输出` 齐全（PR 正文自动摘这一节）：
  - `./scripts/build.sh` 末尾 8 行；
  - `./build/huixin-config-probe --cases tests/config/cases.tsv` 末行 `total= pass= fail=`；
  - `./build/huixin-settings --selftest` 末行 `total=`；
  - `./build/huixin-smartset-probe` 末行 `total= pass= fail=`；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 末行 `total=`；
  - `./build/huixin-probe --cases tests/correction/cases.tsv` 末行 `total=`；
  - `./scripts/build.sh --deb` 的包名一行 + `./scripts/check-deb.sh` 末行。
- `## 4. 结论` 逐条对下表，实测列必须与 §3 数字一致。

  | 指标 | 要求 |
  |---|---|
  | config-probe | `fail=0`，含默认值与夹取用例 |
  | smartset-probe | `fail=0`，含 1000 ms 切进 / 3000 ms 不切两条 |
  | settings `--selftest` | `total=` ≥ 45 |
  | session-probe | 与 main 相同，`fail=0` |
  | correction probe | `fail=0` |
  | check-deb.sh | 全过 |

## 预算

最多 10 轮，构建最多 3 次。第 1–2 轮改配置与接线并构建；第 3 轮起每跑完一组探针
就把原始输出贴进文档。到预算没做到就交判死说明与本轮实测数字（文档必须完整），不硬撑。
