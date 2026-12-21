你在仓库 ~/dev/huixin-ime 里工作。先读 `tools/panel/panel.cpp`（B299 图标化后的按钮：`huixin-fullwidth` 分支现在做什么——很可能还是 `showToast("全半：Shift+Space")` 占位）、`src/fcitx5/huixin.cpp` 的 socket 收消息处（B294 加的 `commit`/`key` 消息）、`src/core/` 或 `data/` 里 fullwidth 相关的现有实现（看 `src/fcitx5/` 有没有 `fullwidth` 处理、或 fcitx5 自带 fullwidth addon 的开关方式）。

# 任务：B318 全半按钮图标改「☀/☾」并真切换全角；打字能出全角

## 用户原话

> 「这个全角半角怎么是一个 A 这个不应该是切换大小写的吗，应该再加一个，一个圆和月亮切换的符号才是，而且目前打字也没看到全角啊」

## 问题（先核实）

1. `A` 图标语义错：全半不是大小写。要改成 **太阳 ☀ = 全角**、**月亮 ☾ = 半角** 两态图标（全角态显示 ☀ 并高亮，半角显示 ☾）
2. **点了全半之后打字没出全角**：说明按钮根本没把切换做下去（还是 toast 占位）。要真的切换 fullwidth 状态，让打 `123`/`abc` 出 `１２３`/`ａｂｃ`（或全角标点）

## 要做的

1. 面板 `huixin-fullwidth` 分支：不再 toast，改成发 socket 消息 `toggle_fullwidth`（插件侧收）
2. 插件侧实现切换：调用 fcitx5 的 Fullwidth 能力（可选路径：a) 直接调 fullwidth addon 的 `setEnabled`/配置切换；b) 用 `fcitx::Key` 模拟 `Shift+Space` 触发默认的 fullwidth 切换键；c) 自己维护一个 `fullwidthActive` 状态在 `keyEvent` 里把字母/数字映射到全角）。**选一条最稳的写清理由**，并保证：
   - 状态可查询（面板要显示当前是全角还是半角：新增 socket 消息 `fullwidth_state` 推送 / 或查询），面板两态图标随之切换
   - 重启输入法后状态与 fcitx5 自身 fullwidth addon 配置一致（不要出现两套状态打架）
3. 验证打字效果：全角开启时打 `abc` → `ａｂｃ`、`123` → `１２３`（若用 fullwidth addon 方式就由它做；若自实现就自己转）
4. 探针：`huixin-key-probe` 或新 case 断言 `toggle_fullwidth` 后 `abc` 上屏 `ａｂｃ`；`huixin-panel --selftest` 断言两态图标切换（`fullwidth_icon=ok`：半角 ☾、全角 ☀）
5. 文档 `docs/verification/b318.md`：切换机制 + 探针输出

## 验收（硬指标，贴原始输出）

- key-probe（含全角断言）贴 total/pass；面板 selftest 贴 total/pass
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
