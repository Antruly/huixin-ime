你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B10.md`。

# 任务：B10a 双拼解码器（只要表和探针，不接入）

上一轮把整个双拼塞进一单，45 分钟只写完了 `src/shuangpin.{h,cpp}`，没有探针和文档，
被打回（PR #132 已关，分支 `task/task-b10-1208222524` 里的表可以直接参考/复用）。

这一单只做**解码器 + 探针**，不碰 `pinyin_core`、不碰 `keyEvent`、不加配置项。

## 硬规则

- 不许碰用户桌面（`fcitx5`/`fcitx5 -rd`/`fcitx5-remote`/`dpkg -i`/`apt`/`systemctl`/`~/.config/fcitx5/`）。
- 不许 git commit / push / 开 PR / 合 PR。
- `VERSION` 第三位 +1。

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
