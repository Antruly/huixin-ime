# 任务：解析类召回——容错切分（b42 第 4 轮，先编译后文档）`Closes #183`

## 先读需求

需求全文在 `.cc/task-b42.md`（已在 main 上），本单**不改需求**，只换交付顺序。
开工第一步：

```bash
sed -n '1,120p' .cc/task-b42.md
```

## 前三轮为什么没过（别再踩）

- 第 1 轮：改了 `src/pinyin_core.cpp` 但没把新状态挂到 `PinyinSession` 的成员里，
  构建报 `‘typoHit_’ was not declared in this scope`。
- 第 2 轮：又出现 `shuangpin_` / `context_` / `keys_` 未声明，末尾还多一个 `}`，
  文件被改到结构性损坏（第 1943 行 `expected declaration before '}' token`）。
- 第 3 轮：同一个错，`typoHit_` 仍未声明，构建红色，连文档都没写。

结论：**不是算法难，是改文件不收敛**。本轮把节奏钉死。

## 硬节奏（不遵守就算未交付）

1. **第 1–3 轮只做一件事：把新状态落到 `src/pinyin_core.h` 的类定义里**，
   然后在 `src/pinyin_core.cpp` 里用上它，立刻跑 `./scripts/build.sh`。
   构建不绿之前，不许碰 `docs/`、不许写 PR 正文、不许扩功能。
2. 构建绿了再补用例与探针，再写 `docs/verification/m9f.md`。
3. 每次编辑后都跑一次 `./scripts/build.sh`；一次只改一处，改完就编。
4. 只剩 10 分钟还没绿就停手：把当前状态写进文档「未完成 + 下一步」，不要硬改。
5. 不许用 `/tmp` 下的脚本做分析；只认 `./build/*-probe|replay` 的原始输出。

## 允许改的文件（超范围即打回）

- `src/pinyin_core.{h,cpp}`（成员声明 + 解码入口）
- `src/correction.{h,cpp}`（只在复用 `variants()` 必需时）
- `tests/correction/cases.tsv`（只追加，不改已有行）
- `docs/verification/m9f.md`
- `VERSION`（按开工 `origin/main` 实际值第三位 +1）

不许改：`data/`、`CMakeLists.txt`、`src/huixin.cpp`、`tools/`、排序/权重/上下文/双拼/标点/UI。

## 验收（数字与命令同 `.cc/task-b42.md`）

- `./scripts/build.sh` 通过
- `./build/huixin-probe --cases tests/correction/cases.tsv` → `fail=0`，新增 `repair` 用例 ≥6 条
- `./build/huixin-session-probe --cases tests/session/cases.tsv` → 35/35
- full `miss_parse` ≤ 5，`miss` / `top1` / `top3` 不低于开工实测基线（以开工实测为准，两套都列）
- `docs/verification/m9f.md` 必须含 `## 3. 原始输出`，贴每条命令的原始行

## 交付

- 分支 `task/task-b42-r4-<时间戳>`，PR 正文 `Closes #183`，写「改了什么 / 验证 / 未做的部分」
- 提交只加本单文件，不许 `git add -A`
