## 背景

`huixin-settings phrase add/del` 只能一条条改，换机器、备份、把同事的短语表拷过来都得手抄。
`learn` 那套 export/import/reset 已经跑通了（b45），短语是同一类「用户数据」，缺的是同样的出口。

短语文件是 `$XDG_CONFIG_HOME/huixin/phrases.txt`（没设就是 `~/.config/huixin/phrases.txt`），
每行 `缩写<TAB>整段内容`，同一缩写可多行，`#` 开头的注释行和空行是允许的
（`src/phrase_table.h`、`tools/settings.cpp:readPhraseDocument()`）。

## 要做的

1. `huixin-settings phrase export <文件>`
   - 头行 `# huixin-phrases v1`，其后逐行 `缩写<TAB>内容`，按现有文件顺序；不导出注释行与空行。
   - 允许覆盖；先写 `<文件>.tmp` 再 rename，不留半截文件。
   - stdout `entries=<n> file=<绝对路径>`；父目录不存在/无权限 → 退出码 1，stderr 说明原因。
   - 短语表不存在 → 退出码 0，只写头行，`entries=0`（空表也是合法状态）。
2. `huixin-settings phrase import <文件>`
   - 缺头行 → 退出码 2，盘上一个字节都不改（sha256 前后一致）。
   - 按 `(缩写, 内容)` 去重合并：已存在的跳过计入 `skipped`，新键追加到表尾，保留原文件注释与空行。
   - 落盘走现有 `writePhraseDocument()` 的原子写，不绕过。
   - stdout `added=<n> skipped=<n> bad=<n>`；列数不对、缩写非法、内容为空的行计入 `bad` 并跳过。
   - 文件不存在 → 退出码 1；只有头行的空文件 → `added=0 skipped=0 bad=0`，退出码 0。
3. `--selftest` 新增 **≥8 条**，全部在 `mkdtemp` 目录里跑，不读写用户真实的 `~/.config/huixin`。至少覆盖：
   - 导出头行是 `# huixin-phrases v1`；
   - export → 清空短语文件（保留注释行）→ import → 再 export，两份字节相同；
   - import 缺头行 → 退出码 2 且短语文件 sha256 前后一致；
   - import 含 1 行坏数据 → `bad=1`，其余行仍进表；
   - import 重复行 → `skipped` 计数正确、表里不出现重复；
   - 导入保留原文件的注释行与空行；
   - 父目录不存在导出 → 退出码 1；
   - 短语表不存在时导出 → `entries=0`、退出码 0。

## 验收（硬指标）

1. `./scripts/build.sh` 通过，零新增警告。
2. `./build/huixin-settings --selftest` → `fail=0`，`total` 比开工前至少多 8（开工先跑一遍记数字）。
3. roundtrip 字节一致：`export /tmp/a.txt` → 备份并清空短语表数据行 → `import /tmp/a.txt` → `export /tmp/b.txt` → `diff` 无差异。
4. 缺头行 → 退出码 2，`sha256sum` 前后一致。
5. `VERSION` 按开工时 `origin/main` 实际值 +1（第三位），不要照抄文档里的数字。
6. 只改 `tools/settings.cpp`、`src/phrase_table.*`（仅在必须暴露读/写文档接口时）、
   `docs/verification/b46.md`、`docs/` 里列了 `phrase add` 的用户文档、`VERSION`。

## 文档

`docs/verification/b46.md`：每条断言的原始输出（命令 + stdout/stderr 原样），加 `--selftest` 的 `total=` 行、
`VERSION` 前后两行。PR 正文同样贴。

## 禁止

- 不许跑 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`。
- 不许 `git push -f`、不许动 `main`、不许改 `~/.config/fcitx5/`、不许碰 `.cc/queue.txt`。
- 不许仓库外一次性脚本当验收；不许在代码/注释/提交信息/文档里出现任何 AI 或 IDE 助手名字。
