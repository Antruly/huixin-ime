你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/PLAN.md（第 4 节「技术架构」）、.github/issues/M1.md。对应 issue：https://github.com/Antruly/huixin-ime/issues/4

# 任务：接入 libime，出真候选（M1）

当前状态：`src/huixin.cpp` 只把按键塞进 `std::string`，空格原样上屏。要换成 libime 的拼音解码与候选。

## 允许改动的文件

- `src/**`（可新增 `pinyin_core.h` / `pinyin_core.cpp`）
- `CMakeLists.txt`（链接 libime）
- `VERSION`（改成 `0.1.1`）

**不要**动 `docs/`、`assets/`、`.github/`、`scripts/`、`tools/`、`data/`。

## 步骤

1. 先跑 `./scripts/build.sh` 确认基线能编译（本机用 `~/.local/opt/huixin-deps` 里的头文件，不要试图 apt 安装）。
2. 新增 `src/pinyin_core.{h,cpp}`：
   - `libime::PinyinDictionary` 加载系统拼音词库，路径依次尝试
     `/usr/share/fcitx5/pinyin/dictionaries/pinyin.dict`、`/usr/share/libime/pinyin.dict`；
   - `libime::LanguageModel` 加载 `zh_CN.lm`（同名目录下）；
   - 持有 `libime::PinyinContext`，暴露 `type/backspace/clear/candidates/select/preedit`。
   - 找不到词库时打 `FCITX_WARN` 并降级为空候选，**不要崩溃**。
3. 改 `src/huixin.cpp`：
   - 字母键 → `type()`；`BackSpace` → `backspace()`；`Esc` → 清空；
   - `space` → 上屏当前高亮候选；数字 `1`–`5` → 选第 N 个；
   - 候选用 `fcitx::CommonCandidateList`，每页 5 个；preedit 用 `PinyinContext::preedit()`；
   - 没有候选时不要吞掉按键（该交给应用就交）。
4. `VERSION` 改为 `0.1.1`。
5. 验证：`./scripts/build.sh` 通过；再跑 `./scripts/build.sh --deb`，确认打出 deb。

## 硬规则

- C++20，4 空格缩进，不用制表符，行尾不留空白。
- libime 的接口先从头文件确认（`~/.local/opt/huixin-deps/usr/include/LibIME/`），**不要凭记忆写**。
- `keyEvent` 里不做文件 IO、不做网络。
- 不要 `git commit`、不要 `git push`、不要开 PR、不要关 issue —— 这些由调度器做。
- 注释与文案里不能出现任何 AI/工具的名字。

## 结束时输出

1. 改了哪些文件（路径 + 一句作用）
2. `./scripts/build.sh` 的最后 5 行
3. 实现的取舍（20 行以内）：候选为什么这么取、哪些 API 没敢用
