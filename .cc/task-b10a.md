你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B10.md`。

# 任务：B10a 双拼解码器（只要表和探针，不接入）

上一轮把整个双拼塞进一单，45 分钟只写完了 `src/shuangpin.{h,cpp}`，没有探针和文档，
被打回（PR #132 已关，分支 `task/task-b10-1208222524` 里的表可以直接参考/复用）。

这一单只做**解码器 + 探针**，不碰 `pinyin_core`、不碰 `keyEvent`、不加配置项。

## 硬规则

closes: no

- 不许碰用户桌面（`fcitx5`/`fcitx5 -rd`/`fcitx5-remote`/`dpkg -i`/`apt`/`systemctl`/`~/.config/fcitx5/`）。
- 不许 git commit / push / 开 PR / 合 PR。
- `VERSION` 第三位 +1。

## 风险：`Closes #128` 会提前关总 issue

`#128` 是 B10 的总 issue，B10b（接入、配置项、`ShowFullPinyin`、共存）还没做。
本单的 PR 正文和提交信息里都**只能写 `Refs #128`**，不许出现 `Closes #128`——
合进来就把 B10 提前关掉，B10b 的 PR 再 `Closes` 就没有意义了。

## 交付

1. `src/shuangpin.{h,cpp}`：`enum class Scheme { None, Flypy, Ms, Abc }`，
   `bool decode(Scheme, char, char, std::string&)`；三张 `constexpr` 表，注明出处
2. `tools/shuangpin_probe.cpp` → `huixin-shuangpin-probe`，输出固定前缀：
   - `scheme: name=<flypy|ms|abc> cases=20 pass=20`
   - `decode: keys=<ab> syllable=<x> ok=<0|1>`
   - `literal: keys=<a> syllable=<a> ok=1`
   - `total=<n> pass=<n> fail=<n>`
   - 每方案至少 20 个音节，覆盖零声母、zh/ch/sh、`er`
3. `docs/verification/b10a.md`：命令 + 原始输出

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-shuangpin-probe` 全过，贴原始输出
3. `./scripts/check-deb.sh <deb>` 25/25
4. `VERSION` 第三位已 +1
5. PR 正文含原始输出与 `docs/verification/b10a.md`

## PR 正文硬要求（上一轮就是这里被打回）

正文要能独立看懂，不能只有构建的 `Built target` 行：

1. `Refs #128`（不许 `Closes`），提交信息同理
2. `./build/huixin-shuangpin-probe` 的原始输出：三条 `scheme:` 行 + `total=` 行
   必须原样贴出，不许只写「探针全过」
3. `./scripts/check-deb.sh` 的最后一行 `total=25 pass=25 fail=0`
4. 指向 `docs/verification/b10a.md`（那里放完整命令与逐条 `decode:` 明细）

## 上轮已核过的事实（PR #134，2026-12-08）

- 三张表与 libime 1.1.15 的 `ShuangpinProfile` 非模糊项逐键一致（全部两键输入，diffs=0）
- `huixin-shuangpin-probe`：flypy / ms / abc 各 `cases=25 pass=25`，`total=82 pass=82 fail=0`
- `./scripts/build.sh --deb` 出 0.1.32 包；`check-deb.sh`：`total=25 pass=25 fail=0`
- 分支 `99e2f5b`（PR #134）的代码可直接取用，不必重写表，重点是把 PR 正文补齐
