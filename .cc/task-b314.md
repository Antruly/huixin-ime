你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/huixin-theme`（`on`/`off`/`export`/`import`/`check`/`preview`，`reload_theme` 用 busctl 调 fcitx5 ReloadAddonConfig/SetConfig）、`tools/settings_ui/main.cpp` 的皮肤页（选卡片、自定义调色板保存、导出/导入）、`docs/THEME.md`、`~/.config/fcitx5/conf/classicui.conf`、`~/.local/share/huixin/theme.prev`。

# 任务：B314 皮肤切换不生效修复——在设置中心换皮肤/调自定义色后，候选窗要立刻变

## 用户原话

> 「我设置了皮肤好像不会生效」

## 要查的（先复现再改，别猜）

1. 在设置中心皮肤页点另一套皮肤（`huixin-fresh` / `huixin-neon`）后：
   - `classicui.conf` 的 `Theme=` 到底写没写成新值？
   - fcitx5 进程有没有收到重载？（`busctl --user call org.fcitx.Fcitx5 /controller org.fcitx.Fcitx.Controller1 ReloadAddonConfig s classicui` 或者 `SetConfig` 的返回）
   - 候选窗是否仍显示旧皮肤——是不是 classicui 只在「主题名变化 + reloadTheme」时才重读 theme.conf？还是 fcitx5 需要重读 config（`ReloadConfig`）？
2. **自定义调色板（b305）**：保存后是否写到 `~/.local/share/fcitx5/themes/<自定义名>/theme.conf`？fcitx5 能否在用户目录里找到（`StandardPathsMode::User` 路径 = `~/.local/share/fcitx5/themes`）？主题名是否包含非 ASCII / 空格导致 fcitx5 读不到？
3. **导入的主题包（b307）**：解到哪个目录，`huixin-theme list` 能看到吗？`huixin-theme check` 报什么？
4. 面板的换肤（b292/b304）生效但设置中心的没生效？两条路径写的键/触发重载是否一致？

## 要做的

- 修掉根因（很可能是：设置中心更新后没触发 fcitx5 重载，或写到了 fcitx5 不扫描的目录，或主题名没写回 classicui.conf）
- 设置中心「应用皮肤」后要：写 classicui.conf → 触发 fcitx5 重载（走 `huixin-theme on` 同一个函数/DBus 调用，不复制逻辑）→ 给界面一个成功/失败的提示（失败别静默）
- 探针：`huixin-settings-ui --selftest` 加断言「选不同皮肤 → classicui.conf Theme 变 → 重载调用被发出」；`huixin-theme --selftest` 补「用户目录主题（`~/.local/share/fcitx5/themes/x`）能被 list/check 识别」
- 文档 `docs/verification/b314.md`：写明根因、修复点、复现命令与修复后输出

## 验收（硬指标，贴原始输出）

- 复现（修复前）：贴出 `classicui.conf` 内容 / `Theme=` 值 / 重载调用返回
- 修复后：贴 selftest total/pass；贴一次真实调用后 `classicui.conf` 的 `Theme=` 行
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过；`VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
