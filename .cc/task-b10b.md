你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B10.md`。

# 任务：B10b 双拼接入（在 B10a 的解码器之上）

前置：`src/shuangpin.{h,cpp}` 与 `huixin-shuangpin-probe` 已经在 `main` 上（B10a）。
这一单把双拼接进输入流程，**默认关闭**，全拼路径行为不变。

## 硬规则

- 不许碰用户桌面（`fcitx5`/`fcitx5 -rd`/`fcitx5-remote`/`dpkg -i`/`apt`/`systemctl`/`~/.config/fcitx5/`）。
- 不许 git commit / push / 开 PR / 合 PR。
- `keyEvent` 里不许文件 IO、网络。
- `VERSION` 第三位 +1。

## 交付

1. `src/config.cpp`：`Shuangpin`（枚举：none/flypy/ms/abc，默认 none）+ `ShowFullPinyin`（bool，默认 false）
2. `src/pinyin_core.cpp`：缓冲按键走双拼解码；解不出时回退全拼；preedit 显示原始键，
   `ShowFullPinyin` 打开时显示还原音节
3. 与简拼、纠错、模糊音、短语、`v` 前缀共存（每个至少一条断言）
4. `tools/shuangpin_probe.cpp` 追加四组「共存」用例（同一探针，不新建）
5. `docs/verification/b10b.md`：命令 + 原始输出；`docs/PLAN.md` 功能表加一行

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-shuangpin-probe` 全过（贴原始输出，含共存用例）
3. `huixin-replay` 在 `Shuangpin=none` 时与 `docs/verification/m9d.md` 逐项相同
4. `./scripts/check-deb.sh <deb>` 25/25
5. `VERSION` 第三位已 +1
6. PR 正文含原始输出与 `docs/verification/b10b.md`
