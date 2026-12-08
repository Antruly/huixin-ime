你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B7.md`。

# 任务：B7 状态栏动作与快捷键

一单一件事：**把已有能力做成可点的动作**，不造窗口、不改排序。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。
- **不许 git commit / push / 开 PR / 合 PR**。
- 动作回调里不许阻塞：`xdg-open` 之类用 `fork` + `exec`，不 `system()`，不等待。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须把 `VERSION` 第三位 +1。

## 实现要点

### 1. 动作注册

`Engine` 继承 `fcitx::AddonInstance` 的部分已存在；在 `actions()` 里返回 `std::vector<fcitx::Action>`：

```cpp
fcitx::Action{ "huixin-settings", "会心：设置", [this]{ openConfigTool(); } }
```

- 名字统一 `huixin-` 前缀
- 表情/符号动作要在当前输入上下文里**直接上屏**（不弹新窗口）：取 `instance_->mostRecentInputContext()`，为空则忽略

### 2. 快捷键

用 `fcitx::Key("Control+semicolon")` 形式在 `data/huixin.conf` 里声明，或代码里注册；
默认只在有输入上下文时生效。Shift+Space 交给 `fullwidth` 附加组件，不重复抢。

### 3. 全角/半角

不要自己实现：调用 `instance_->addonManager().addon("fullwidth")` 的 toggle API（没有公开 API 时，
用 `instance_->setCurrentInputMethod` 之外的方式：读 `fullwidth` 配置并翻转，再 `save()`）。

### 4. 探针 `tools/actions_probe.cpp` → `huixin-actions-probe`

- `action: name=<n> label=<l> key=<k|->`
- 校验：8 个动作齐全、名字无重复、名字都以 `huixin-` 开头
- `total=<n> pass=<n> fail=<n>`，不通过即退出码非零

### 5. 文档

`docs/verification/b7.md`：命令 + 原始输出 + `check-deb` 的 `total=` 行；`docs/PLAN.md` 功能表加一行。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-actions-probe` 全过（贴原始输出）
3. `huixin-replay` 与 `docs/verification/m9d.md` 逐项相同
4. `./scripts/check-deb.sh <deb>` 25/25
5. `VERSION` 第三位已 +1
6. PR 正文含上述原始输出与 `docs/verification/b7.md`
