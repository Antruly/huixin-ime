# 任务：libime 22.04 兼容门禁——`candidateFullPinyin` 调用收口到一个只收下标的重载（b135，Closes #764）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

上一轮 b134（PR #763）代码在本机编得过、在 CI `build (ubuntu-22.04)` 直接编译失败，45 分钟编码加一轮审查才暴露，交付整轮作废。原因只有一个：本机 libime 头文件有 `candidateFullPinyin(const SentenceResult &)` 重载，22.04 的 libime 没有。本单把这类调用收口到一个只接受 `std::size_t` 的包装，再加一条本地/CI 都能跑的守门脚本——以后写错在本机第一次 `./scripts/build.sh` 就红，不必等 CI。

**本单行为零变化**：不碰排序、不碰候选生成、不碰 `VERSION`（只动 `scripts/`、`.github/`、`src/core/pinyin_core.cpp` 的调用形式，`src/` 改动不涉及版本规则？见「要做」第 4 条）。

## 已核实事实

- 口径：`origin/main = db93b2a`，`VERSION = 0.3.36`。本机构建走本地前缀 `~/.local/opt/huixin-deps/usr`。
- 本机 libime 头文件 `~/.local/opt/huixin-deps/usr/include/LibIME/libime/pinyin/pinyincontext.h`：

  ```text
  119:    std::string candidateFullPinyin(size_t i) const;
  122:    std::string candidateFullPinyin(const SentenceResult &candidate) const;
  ```

  22.04 的 `/usr/include/LibIME/libime/pinyin/pinyincontext.h:77` **只有** `std::string candidateFullPinyin(size_t i) const;`（CI 报错原文里的 note 就指这一行）。
- CI 报错原文（run 49464857187 / job 152270683996，来自 PR #763）：

  ```text
  src/core/pinyin_core.cpp:2884:59: error: cannot convert 'const value_type' {aka 'const libime::SentenceResult'} to 'size_t' {aka 'long unsigned int'}
   2884 |                              context_->candidateFullPinyin(
   2885 |                                  results[wordOrigin[i]]))) {
  ```

- `candidateFullPinyin(` 在 `origin/main` 上共 8 处，全在 `src/core/pinyin_core.cpp`，都是下标形式：
  `2078 candidateFullPinyin(origin)`、`2149 (index)`、`2313 (r)`、`2352 (i)`、`2652 (0)`、`3482 (origin)`、`3513 (firstOrigin)`、`3822 (origin)`。
- 现成先例是 `scripts/check-core-purity.sh`：`grep -rn --include='*.h' --include='*.cpp' -E <模式> src/core | grep -vE ':[0-9]+:[[:space:]]*//'`，命中逐条打 `core-purity: <hit>` 到 stderr，最后 `exit 1`；干净时打 `core-purity: ok`、`exit 0`。CI 调用点：`.github/workflows/ci.yml:72`（`lint` job，`run: scripts/check-core-purity.sh`）。
- `scripts/build.sh` 现状：第 5 行 `cd "$(dirname "$0")/.."`，7–16 行选前缀，第 18 行 `cmake -S . -B build …`。守门脚本要插在第 18 行之前。
- `version-bump` 只对 `^(src/|data/|assets/icons/png/|CMakeLists.txt)` 的改动要求 `VERSION` 变更（`.github/workflows/ci.yml` 该 job：`changed=$(git diff --name-only "$base" HEAD)` 后 grep 这几个前缀）。本单会改 `src/core/pinyin_core.cpp`，**因此 `VERSION` 必须第三位 +1**（开工时 `cat VERSION` 现读，现读值 +1）。

## 要做

1. **收口调用**：在 `src/core/pinyin_core.cpp` 的匿名命名空间里加一个包装，签名只接受下标：

   ```cpp
   /// 22.04 的 libime 只有 candidateFullPinyin(size_t) 这一个重载，
   /// 传 SentenceResult 的版本在 CI 上编不过。调用一律走这里。
   std::string candidateFullPinyinAt(const libime::PinyinContext &context,
                                     std::size_t index) {
       return context.candidateFullPinyin(index);
   }
   ```

   把上面 8 处调用全部改走它（`context.candidateFullPinyin(origin)` → `candidateFullPinyinAt(context, origin)`，成员调用改 `candidateFullPinyinAt(*context_, …)` / `candidateFullPinyinAt(*scratch_, …)`）。参数类型保持原样，不做类型转换，不合并重复逻辑。
2. **守门脚本** `scripts/check-libime-compat.sh`（`chmod +x`，`set -euo pipefail`，`cd "$(dirname "$0")/.."`）：
   - 扫 `src/` 与 `tools/` 的 `*.h`、`*.cpp`，找 `candidateFullPinyin(`；
   - 唯一放行的是包装定义那一行（行内含 `return context.candidateFullPinyin(index);`）——用「命中行里出现 `return` 且出现 `candidateFullPinyin(index)`」判定，别按文件名整体放行；
   - 其余命中逐条打 `libime-compat: <文件>:<行>: <行内容>` 到 stderr，最后 `exit 1`；
   - 整行注释里的提到不算（沿用 `check-core-purity.sh` 的 `grep -vE ':[0-9]+:[[:space:]]*//'` 口径）；
   - 干净时打 `libime-compat: ok`、`exit 0`；
   - `--selftest`：造三份夹具（干净、注入 `x.candidateFullPinyin(results[i]);` 的坏夹具、注释里提到 `candidateFullPinyin(` 的夹具），逐条跑脚本核退出码与输出，最后打 `total=3 pass=N`；夹具落 `build/` 下，跑完删除，脚本自身不许改写仓库文件。
3. **接进两处**：`scripts/build.sh` 第 18 行 `cmake` 之前加一行 `./scripts/check-libime-compat.sh`；`.github/workflows/ci.yml` 的 `lint` job 里紧挨 `scripts/check-core-purity.sh` 加一步 `libime 22.04 兼容`，`run: scripts/check-libime-compat.sh`。
4. **VERSION**：开工时 `cat VERSION` 现读，第三位 +1（落单时是 `0.3.36`；main 被别的单抬过就按现读值 +1）。
5. 不改任何排序/打分/候选生成代码：8 处调用只是换成包装，语义逐字不变。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `data/`、`assets/`、`CMakeLists.txt`、`tests/`；不改任何 `ConfigValue` 默认值。
- 不许为了让守门通过而把 `candidateFullPinyin` 的调用挪到注释里、或用宏替换函数名。
- 不许放宽成「只在 `src/core` 里查」——`tools/` 也要查（探针同样会在 CI 22.04 上编）。
- 文档、注释、提交信息里不出现代理/IDE 工具名。

## 交付物

- `src/core/pinyin_core.cpp`：包装 + 8 处调用改走包装。
- `scripts/check-libime-compat.sh`（含 `--selftest`）、`scripts/build.sh` 一行、`.github/workflows/ci.yml` 一步。
- `VERSION` 第三位 +1。
- `docs/verification/b135.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节），至少含：
  - `git grep -n 'candidateFullPinyin(' -- src tools` 的原始输出（应只剩包装那一行）；
  - `./scripts/check-libime-compat.sh; echo exit=$?` 的原始输出（`libime-compat: ok` / `exit=0`）；
  - `./scripts/check-libime-compat.sh --selftest` 的原始输出（含 `total=` / `pass=`）与坏夹具那一条的完整报错行；
  - 24 键 `--keys | md5sum` 前后对照（每行 `键 md5前 md5后`，24 行全 `SAME`）；
  - `./build/huixin-session-probe --cases tests/session/cases.tsv` 的 `total=/pass=` 行（应 38/38）；
  - `./build/huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode full --report a.tsv`（改前）与 `b.tsv`（改后）的 `cmp` 结果（应逐字节相同）；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 逐条核对：8 处是否全走包装、守门是否两处都接上、四个行为面（24 键 / session / full 报表 / 构建）是否零变化、`VERSION` 是否只动第三位。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 40 轮，构建最多 3 次。第 10 分钟前先建 `docs/verification/b135.md` 骨架（节标题 + 口径写满），第 6 次 Bash 之前必须已经改过 `src/core/pinyin_core.cpp`（包装 + 8 处调用）。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出。
