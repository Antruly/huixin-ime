你在仓库 ~/dev/huixin-ime 里工作。先读 `src/fcitx5/huixin.cpp` 里 B296 的 `v/` 快捷菜单实现（搜索 `vmenu` / `v/` / `VMenu` / 分类数组；含分类层 5 项与条目层；`updateUI` 里对应分支）以及 `src/core/phrase_table.*`、`src/core/emoji_table.*`、`tools/key_probe.cpp` 里的 `vmenu` 断言段。

# 任务：B315 修复 `v/` 快捷菜单选「短语」或「日期」时崩溃

## 用户原话

> 「还有按 /v 点短语和日期什么的，会崩溃」

## 复现（先做）

- 在探针里（`huixin-probe --keys` 或 `huixin-key-probe` 加 case）走：`keys=v/` → 选「4 短语」→ 取候选/翻页 → 再选一条；`keys=v/` → 选「5 常用日期」→ 取候选/选一条。**修复前先看到崩溃或 ASan/segv 的原始输出并贴在验证文档里**
- 用 ASan 构建（`-DCMAKE_CXX_FLAGS=-fsanitize=address -g` 单独 build 目录）跑一次，拿到 stack trace 定位到行

## 典型嫌疑（逐个查，别只修一个）

1. 短语分类：读 `phrases_.enabled()` 为 false 时访问了空表 / 表指针为空（对照其它地方 `phrases_.enabled()` 判空写法）
2. 日期分类：`std::chrono` 格式化（`std::put_time`/`localtime` 指针、`std::format` 未支持）返回空字符串或悬垂指针，随后 `fcitx::Text(空)` 或下标越界
3. 条目层条目数为 0 时仍设 `cursorIndex=0` / 访问 `candidates()[0]`
4. 翻页越界（`items.size() < pageStart`）或 `v/` 与普通候选列表共用 `selectionKeys()` 时索引超界
5. `commitCandidate` 里 `v/` 模式走后仍拿 `session->candidates()`（session 为空 → 未定义行为）

## 要做的

- 修根因（可以加空表/空串/0 项的边界保护，但更要修真正出错的那个访问）
- 补探针断言：`v/` → 短语（含 `phrases.txt` 为空时）与 `v/` → 日期 全路径不崩且能上屏；`phrases.txt` 不存在/空文件也走一遍
- `docs/verification/b315.md`：贴修复前崩溃（ASan 栈）与修复后断言输出

## 验收（硬指标，贴原始输出）

- 修复前：ASan 崩溃栈或 segv 原文
- 修复后：新 case 全过（贴 total/pass）；`huixin-key-probe`（含 vmenu 原断言）、`huixin-session-probe`、`huixin-smartpunct-probe` 不回归
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
