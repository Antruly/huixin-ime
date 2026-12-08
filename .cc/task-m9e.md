你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/M9.md`、`docs/PLAN.md` §3.6、
`src/config.h`、`tools/import.cpp`、`tools/settings.cpp`、`tools/config_keys.cpp`。

closes: no

# 任务：M9-e 迁移入口——设置面板开关 + 首启迁移引导

## 欠的是什么（issue #53 工作项 1 没交的部分）

issue #53 原文：`huixin-import` 之外，「首启向导里加一条『从现用输入法迁移』，M6 的设置面板加对应开关」。
main @ 0.1.39 现状（已核实，别重测）：

- `huixin-import --from <dir> [--to <root>] [--replace]` 已在（`tools/import.cpp`），只打印计数。
- `HuixinConfig` 共 12 个键（`tools/config_keys.cpp`），**没有**迁移开关。
- `huixin-settings` 子命令只有 `list` / `get` / `set` / `reload` / `phrase` / `--selftest`（自检 total=12 pass=12）。
- 全仓库**没有**首启提示，也没有 `migrate` 入口。

## 改什么

1. **设置面板开关**：`src/config.h` 的 `FCITX_CONFIGURATION(HuixinConfig, ...)` 里加
   `ToolTipBool Migration{this, "Migration", "从现用输入法迁移", false, {}, {}, ToolTipAnnotation(...)};`
   默认 `false`（隐私默认关）。`tools/config_keys.cpp` 的键表加 `"Migration"`，
   `list`/`get`/`set` 与 probe 都按同一份键表走。
2. **`huixin-settings migrate`**（`tools/settings.cpp`）：
   - 无参数（或 `--help`）：打印引导文本 + 用法，说明来源目录只读、默认干跑、只打印计数不打印内容，`exit 2`
   - `--from <dir>`（不带 `--apply`）：干跑，打印 `choices=… ngram=… words=…` 计数，**不写任何文件**，`exit 0`
   - `--apply`：`Migration` 未开时 `exit 1`，提示 `huixin-settings set Migration true`；
     开了才写 `<root>/learning/`（`<root>` 缺省 `~/.local/share/huixin`，可 `--to` 覆盖），只打印计数
   - 来源目录缺文件、数字非法的处理跟 `huixin-import` 一致
3. **共用导入逻辑**：把 `tools/import.cpp` 的解析/写入抽到 `tools/import_core.{h,cpp}`，
   `huixin-import` 与 `huixin-settings` 都链它。不许两份实现。新 `.cpp` 必须注册进 `CMakeLists.txt`。
4. **首启提示**：addon `activate()` 里做一次（**不在** `keyEvent` 里），当 `Migration` 为 false
   且 `<数据根>/learning/weights.tsv` 不存在时，写一行 fcitx5 日志：
   `可从现用输入法迁移学习数据：huixin-settings migrate --from <目录>`。文案中性，不点名现用输入法。
5. **夹具**：`tests/import/tiny/` 放自造的小文件（`user-choices.tsv` 3 行、`user-ngram.tsv` 2 行），
   不要用真实数据。

## 验收（原始输出进 `docs/verification/m9e.md` 与 PR 正文，缺一条打回）

```bash
./scripts/build.sh
./build/huixin-settings --selftest                     # total >= 16，fail=0
./build/huixin-settings list                           # 13 项，含 Migration
./build/huixin-config-probe                            # total/pass 与新增用例一致

tmp=$(mktemp -d)
HOME=$tmp ./build/huixin-settings migrate --from tests/import/tiny
                                                                  # 干跑：打印计数，$tmp 下无 weights.tsv
HOME=$tmp ./build/huixin-settings migrate --from tests/import/tiny --apply; echo exit=$?
                                                                  # 未开开关：exit=1
HOME=$tmp ./build/huixin-settings set Migration true
HOME=$tmp ./build/huixin-settings migrate --from tests/import/tiny --apply; echo exit=$?
                                                                  # 开开关：exit=0
sha256sum $tmp/.local/share/huixin/learning/weights.tsv

./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl \
    --mode full --weights-dir build/m9-weights                    # top1/top3/avg_rank/miss 与 m9d 一致或更好
./build/huixin-session-probe --cases tests/session/cases.tsv
./scripts/build.sh --deb && ./scripts/check-deb.sh build/huixin-ime_*.deb
```

注意：`migrate` 默认数据根是 `~/.local/share/huixin`，夹具一律用 `HOME=` 指到临时目录，
别把测试数据写进真实数据目录。

## 硬规则

- 不许执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不许改 `~/.config/fcitx5/`
- 不许 `git commit` / `push` / 开 PR / 关 issue
- `keyEvent` 里不做文件 IO、不做大分配；提示只在 `activate` 里做一次
- `VERSION` 第三位 +1（main 现为 0.1.39 → 0.1.40；若 main 已更高则取 main+1）
- C++20，4 空格，无制表符，无行尾空白；代码、注释、文档里不写任何工具名
- 文案不点名现用输入法，一律「现用输入法」「参考实现」

## 结束时输出

1. 改动文件清单
2. 上面全部命令的原始输出
3. `tests/import/tiny/` 的夹具内容（几行即可）
