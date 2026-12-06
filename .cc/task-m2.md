你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/PLAN.md（§4.5 事件日志）、.github/issues/M2.md。对应 issue：https://github.com/Antruly/huixin-ime/issues/5

# 任务：事件日志 + 回放器（M2）

## 允许改动的文件

- `src/**`（可新增 `log.h` / `log.cpp`）
- `tools/replay.cpp`（新增）
- `tests/replay/sample.jsonl`（新增，≥50 行，脱敏）
- `CMakeLists.txt`、`VERSION`（改成 `0.1.2`）

不要动 `docs/`、`assets/`、`.github/`、`scripts/`。

## 要求

1. `src/log.{h,cpp}`：异步写 `~/.local/share/huixin/logs/events-YYYYMMDD.jsonl`，后台线程 + 队列，`keyEvent` 内零文件 IO。
   - 事件：`commit` / `retype` / `retract` / `passthrough`
   - `commit` 字段见 issue 里的 JSON 示例（t/id/app/keys/pinyin/text/index/top/source/corrected/ms/cap）
   - `retype`：`{before, after, of}`
   - `retract`：只在客户端支持 surroundingText 时记录
   - `CapabilityFlag::Password` 时**完全跳过**（连 session 行都不写）
   - 只有环境变量 `HUIXIN_LOG=1` 时才创建目录、写文件；默认不写
2. `tools/replay.cpp` → 可执行 `huixin-replay --log <path>`，输出：
   `commits=/top1=/top3=/mrr=/avg_rank=/retype=/retract=`，解析失败的行跳过并计数。
   退出码 0 正常，2 文件不存在/全部解析失败。
3. `tests/replay/sample.jsonl`：自造 50+ 行样本，中文内容，不要包含任何真实用户数据或路径。

## 硬规则

同 M1：C++20、4 空格、无制表符、无行尾空白；不要 commit / push / 开 PR / 关 issue；不要出现工具名。

## 结束时输出

1. 改动文件清单
2. `./scripts/build.sh` 最后 5 行
3. `./build/huixin-replay --log tests/replay/sample.jsonl` 的原始输出
