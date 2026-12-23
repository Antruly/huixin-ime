你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/settings_ui/main.cpp` 的「自定义」页（b332/b333：表情/符号/颜文字三张用户表，写入位置见 `~/.local/share/huixin/` 或代码里 user-*.tsv 路径）、`tools/huixin-sync`（bundle/pack/export/import/verify 的实现与 `--json` 约定）、`tools/huixin-theme export/import`（可参照的打包/解包写法）。

# 任务：B336 自定义表情/符号/颜文字三张表的导出导入 + 纳入 huixin-sync

## 目标

b332/b333 加的三张用户表（自定义表情、符号、颜文字）现在只能在本机手工改。要求：

1. **导出**：`huixin-custom export [--out <dir>]`（或并入 `huixin-sync pack` 的 payload，二选一，写清）把三张表打成一份可拷贝的包（目录或 tar.gz），带版本号与 manifest（行数、sha256）
2. **导入**：`huixin-custom import <包>`：校验 manifest/sha256；冲突策略「同键以新文件为准 / 保留本地」（给 `--prefer local|new`，默认 new），导入后即时生效（走现有重载路径）
3. **同步**：把三张表纳入 `huixin-sync` 的 bundle/pull（在现有同步清单里加这三个文件，保持 `--json`/`--quiet` 输出约定不变；`huixin-sync --selftest` 增断言）
4. **设置中心**：「自定义」页加「导出…」「导入…」两个按钮，调同一套命令；失败给出明确 toast
5. **探针/自检**：`huixin-custom --selftest`（若新增 CLI）与 `huixin-sync --selftest`、`huixin-settings-ui --selftest` 各加断言：导出→清空→导入后行数与内容一致；sha256 不匹配时拒绝
6. 文档 `docs/verification/b336.md`

## 验收（硬指标，贴原始输出）

- 三处 selftest 贴 total/pass；导出→导入往返一致性断言贴出来
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
