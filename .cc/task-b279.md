你在仓库 ~/dev/huixin-ime 里工作。先读 `docs/ROADMAP.md` 的「M12 · 0.4.x 语言能力」一节（五项：b89 中英混输、b101 用户词库 txt 导入 + huixin-dict、b91 简繁全局切换、b92 数字金额大写、b93 专业词库包），以及 `docs/RELEASE-CHECKLIST.md`、`docs/verification/v0.3.117.md`。

# 任务：B279 0.4.x 阶段收口验收——M12 五项逐项取证 + 落 `docs/verification/v0.4.x.md`

## 背景

`origin/main` 已是 0.4.6（0.4.0 已发版，后续 b273–b277 已合入）。ROADMAP 里 M12 五项在 0.3.x 期间已陆续实现（b91 混输、b120 用户词库 + huixin-dict、t2s 简繁、b92 金额通道、b122/b179 专业词库三包各 2100 条），但**没有一份 0.4.x 阶段验收文档**把五项逐条对上证据。

## 要做的

1. **逐项取证**（每项都跑探针并贴原始输出，不许写「应该可以」）：
   - 中英混输：`huixin-mixed-probe`（或对应探针）全过，贴 `total=… pass=…` 行；补一条 `hello中国` 不分段的输出
   - 用户词库：`huixin-dict` 有 `--selftest` / `--version`，贴 selftest 行；贴一条 `userdict.txt` 导入后被候选命中的证据
   - 简繁：`huixin-t2s-probe` 全过，贴 total/pass
   - 金额大写：`huixin-money-probe` + `huixin-money-key-probe` 全过；确认默认关（`Money` 默认 false，打 `1234` 字面直出），开启后标记为 `金额：`
   - 专业词库：三包各 2100 条的探针输出（`huixin-profdict-probe`）
2. **写 `docs/verification/v0.4.x.md`**：五节 + 一个总表（项 / 探针命令 / 原始输出摘录 / 结论），再写一节「0.4.x 已发版内容」（0.4.0 Release 资产名与大小：22.04 14,277,692 B / 24.04 15,003,478 B / 26.04 16,806,806 B… 以实际 `gh release view v0.4.0` 为准）和「未达成/遗留」（`#759` p99 判定线、`#788` 长句解码、`#721` 简拼排序，逐条写明状态）
3. **更新 `docs/ROADMAP.md`** 的 M12 表格，把五项标成已完成（加一列状态或勾选，保持表格可读，别破坏原有编号列）
4. 若某项探针实际不存在或失败，**不要造假**：如实写「缺探针 / 失败原文」，并在 `docs/verification/v0.4.x.md` 里列为未通过项（这一项由后续单补）

## 验收（硬指标）

- `docs/verification/v0.4.x.md` 含五项各自的探针原始输出（每项至少一行 `total=… pass=…` 或等价断言行），无「应该」「大概」
- 所有跑过的探针退出码 0；任何失败项如实列出
- `./scripts/build.sh` 通过、`check-deb` 全过、`check-cli-selftest` 全过
- `docs/ROADMAP.md` M12 表格更新后可读（贴 diff 行）
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- 提交只加本单文件（不许 `git add -A`）
- 文档里不许出现任何工具/助手名称与家目录绝对路径
