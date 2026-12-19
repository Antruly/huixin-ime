你在仓库 ~/dev/huixin-ime 里工作。先读 `docs/ROADMAP.md`（M13）、`src/fcitx5/huixin.cpp` 候选窗相关（`updatePanel` 附近）、`tools/panel/`（现有 Qt5 X11 浮条用法）。

# 任务：B266 自绘候选窗评估（M13 收尾，路线 A：只出报告 + 原型，不替换主线）

## 目标

评估「自绘候选窗」是否值得做：皮肤、多行、图标、动效都能自由做，但 Wayland 焦点/多屏/输入框跟随要自己扛。**只交评估文档与可跑原型，不许改动主线候选窗。**

## 要做的

1. 读现有 `huixin` 插件如何把候选交给 fcitx5 的 InputPanel，列出「自绘」需要接管的东西（显示、翻页、选词、focus、输入框矩形跟踪）
2. 写一个**最小原型** `tools/candwin-proto/`：Qt5 无边框窗口，用假数据画 3 条候选（序号 + 文字 + 标记），支持 `↑↓` 与数字键选择（只打日志），**不接 fcitx5**，不安装为系统命令，不进 deb
3. 实测并记录：X11 下能否置顶、能否跟随输入框（fcitx5 的 `Rect` 怎么拿）、多屏坐标、Wayland 下已知失效点（用 `fcitx5-diagnose` 的 session 类型说明）
4. 给结论：**go / no-go**，至少列 5 条评估项（工作量、Wayland 兼容、维护成本、与主题方案对比、故障面）

## 验收（硬指标）

- `docs/verification/b266.md` 五节齐全，含：原型可运行命令、`qmake/cmake` 构建输出末几行、5 条评估结论、go/no-go 明确判断
- `./scripts/build.sh` 仍通过，且**主线二进制与探针行为零变化**（replay 一行不差）
- 原型不进 deb、不进 `data/`、不进 `CMakeLists.txt` 的主 target（可用独立 `tools/candwin-proto/CMakeLists.txt` 但不 add_subdirectory）
- `check-deb` 全过

## 硬规则

- 不许碰用户桌面（真机窗口由人做）；不许 git commit / push / 开 PR / 合 PR
- 不改 `src/` 主路径
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
