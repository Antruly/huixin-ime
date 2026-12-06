你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/PLAN.md（§5 M3、§3.3 信号分级）、docs/DATA-ANALYSIS.md（敲错分类）、.github/issues/M3.md。对应 issue：https://github.com/Antruly/huixin-ime/issues/16

# 任务：纠错层（M3）

把换位、多打、漏打、邻键四类手滑在解码层修掉，再加一个能批量验收的 probe。

## 允许改动的文件

- `src/correction.{h,cpp}`（新增）
- `src/pinyin_core.{h,cpp}`
- `src/huixin.cpp`、`src/huixin.h`
- `tools/probe.cpp`（新增）
- `data/typos.tsv`（新增）
- `tests/correction/cases.tsv`（新增）
- `CMakeLists.txt`、`VERSION`（改成 `0.1.3`）

**不要**动 `docs/`、`assets/`、`.github/`、`scripts/`、`tests/replay/`。

## 步骤

1. 先跑 `./scripts/build.sh` 确认基线能编译。词库在 `/usr/share/libime/sc.dict`，模型在
   `/usr/lib/x86_64-linux-gnu/libime/zh_CN.lm`，`src/pinyin_core.cpp` 的路径表已覆盖，不要改路径表。
2. 接 libime 纠错档：`PinyinIME::setCorrectionProfile(...Qwerty)`，用 `__has_include` 保护。
3. 写 `src/correction.{h,cpp}`：
   - 读 `data/typos.tsv`（安装后在 `${CMAKE_INSTALL_DATADIR}/huixin/typos.tsv`，
     开发树里找不到就退到仓库相对路径），再叠加 `~/.local/share/huixin/learning/typos.tsv`；
   - 生成编辑距离 1 的变体：换位、删除、插入、邻键替换；
   - 每个变体用 `libime::PinyinEncoder::isValidUserPinyin` 过滤，最多留 3 个；
   - 合法短串（`de`、`shi`）且未命中敲错表时不修正。
4. `PinyinSession` 里合并候选：修正串候选在前，标 `correction=true` + `rule`，按文本去重，总量 ≤ 20。
5. `tools/probe.cpp` → `huixin-probe`，按 `.github/issues/M3.md` 第 5 条实现 `--keys` / `--cases`，
   退出码 0/1/3。写 `tests/correction/cases.tsv`：六条 `repair` 用例 + 五条 `baseline` 用例。
6. `VERSION` 改 `0.1.3`。

## 硬规则

- C++20，4 空格缩进，不用制表符，行尾不留空白；中文注释，句子短。
- libime 接口先读头文件（`~/.local/opt/huixin-deps/usr/include/LibIME/`），不凭记忆写。
- `keyEvent` 里不做文件 IO、不做网络、不做大分配；敲错表启动时读一次。
- 修正变体不许在每次按键时全量解码：先解析过滤，最终只解码选中的 1–2 个串。
- 不要 `git commit`、不要 `git push`、不要开 PR、不要关 issue —— 由调度器做。
- 代码、注释、提交信息里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. `./build/huixin-probe --keys dogn` 的原始输出
4. `./build/huixin-probe --cases tests/correction/cases.tsv` 的原始输出与 `echo $?`
5. `./scripts/build.sh --deb` 后 `dpkg-deb -c` 里与 libhuixin.so、两个 conf、typos.tsv 相关的行
6. 取舍说明（20 行以内）：为什么这么排优先级、哪些变体被砍掉了
