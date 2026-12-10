# 任务：解析类召回——容错切分（b42 第 4 轮，先编译后文档，Refs #183）

closes: no

## 背景

b42 前三轮都卡在构建：改 `src/pinyin_core.cpp` 时没把新状态挂进 `PinyinSession` 的成员，
`typoHit_` 反复报未声明，中间还有一轮把文件改到结构性损坏。需求全文在 `.cc/task-b42.md`
（已在 main 上），本单**不改需求**，只钉交付节奏与允许范围。开工第一步：

```bash
sed -n '1,120p' .cc/task-b42.md
```

## 已核实事实

- 第 1 轮：`src/pinyin_core.cpp:1360` 用了 `typoHit_`，类里没有这个成员 →
  `error: ‘typoHit_’ was not declared in this scope`。
- 第 2 轮：`shuangpin_` / `context_` / `keys_` 同样未声明，末尾还多一个 `}` →
  `expected declaration before '}' token`（第 1943 行），文件被改到结构性损坏。
- 第 3 轮：同一个 `typoHit_` 仍未声明，构建红色，`docs/verification/m9f.md` 没写。
- 三轮日志：`.cc/logs/build-task-b42.md-*.log`。
- 结论：不是算法难，是改文件不收敛。本轮把节奏钉死。

## 要做

1. 第 1–3 轮只做一件事：把新状态落到 `src/pinyin_core.h` 的类定义里，
   再在 `src/pinyin_core.cpp` 用上它，立刻跑 `./scripts/build.sh`。
   构建不绿之前，不许碰 `docs/`、不许写 PR 正文、不许扩功能。
2. 构建绿了再补用例与探针，再写 `docs/verification/m9f.md`。
3. 每次编辑后都跑一次 `./scripts/build.sh`；一次只改一处，改完就编。
4. 只剩 10 分钟还没绿就停手：把当前状态写进文档「未完成 + 下一步」，不要硬改。
5. 不许用 `/tmp` 下的脚本做分析；只认 `./build/*-probe|replay` 的原始输出。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 只许改：`src/pinyin_core.{h,cpp}`（成员声明 + 解码入口）、
  `src/correction.{h,cpp}`（只在复用 `variants()` 必需时）、
  `tests/correction/cases.tsv`（只追加，不改已有行）、`docs/verification/m9f.md`、
  `VERSION`（按开工 `origin/main` 实际值第三位 +1）。
- 不许改：`data/`、`CMakeLists.txt`、`src/huixin.cpp`、`tools/`、排序/权重/上下文/双拼/标点/UI。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `./scripts/build.sh` 通过。
- `./build/huixin-probe --cases tests/correction/cases.tsv` → `fail=0`，新增 `repair` 用例 ≥6 条。
- `./build/huixin-session-probe --cases tests/session/cases.tsv` → 35/35。
- full `miss_parse` ≤ 5，`miss` / `top1` / `top3` 不低于开工实测基线（老口径与新口径两套都列）。
- `docs/verification/m9f.md` 必须有 `## 3. 原始输出`（PR 正文自动摘这一节）与
  `## 4. 结论` 逐条核对验收点。
- 提交只加本单文件，不许 `git add -A`。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 200 轮（45 分钟窗口），构建最多 3 次。第 10 轮之前 `./scripts/build.sh` 必须绿；
绿不了就停下，把卡点写进验收文档，不硬改。
