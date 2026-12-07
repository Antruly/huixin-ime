# 仓库约定（给在本仓库里工作的编码代理）

## 项目

会心输入法：Fcitx5 拼音输入法插件，会从用户的退格/重选/撤回里学习。
C++20 + CMake + fcitx5 + libime。目标平台 Ubuntu 22.04+。

## 构建

```bash
./scripts/build.sh          # 编译
./scripts/build.sh --deb    # 编译 + 打 deb
```

本机通常没装 fcitx5 开发包（无 sudo），`scripts/build.sh` 会退回
`~/.local/opt/huixin-deps/usr` 里的头文件与库；CI 上走系统包，不需要这个前缀。
**不要**尝试 `apt install`，会卡在密码上。

## 目录

```
src/         引擎（huixin.{h,cpp} 是入口）
data/        fcitx5 addon / inputmethod 配置
docs/        PLAN.md、DATA-ANALYSIS.md、BRAND.md、VERSIONING.md
scripts/     build.sh、supervisor.sh、review-gate.sh
tools/       日志分析、图标渲染
assets/      标志与 PNG
.cc/         调度器的任务文件与队列
```

## 硬规则

1. **不直接推 `main`**：所有改动走 `task/*` 或 `feat/*` 分支 + PR。`main` 受保护。
2. **版本号**：动 `src/`、`data/`、`assets/icons/png/`、`CMakeLists.txt` 必须同时改 `VERSION`
   （开发改动 +1 第三位）。细则见 `docs/VERSIONING.md`。
3. **署名**：`zhuweiye <61441059+Antruly@users.noreply.github.com>`。
4. **不出现工具名**：代码、注释、提交信息、文档里不写任何 AI/代理/IDE 助手的名字。
5. **不关 issue**：PR 里写 `Closes #N` 让合并时自动关；不要手动 `gh issue close`。
6. **keyEvent 里不做事**：不做文件 IO、不做网络、不做大分配。
7. **隐私默认关**：任何记录/联网行为默认关闭，且密码框永不记录。
8. **不猜 API**：libime / fcitx5 的接口先读头文件
   （`~/.local/opt/huixin-deps/usr/include/LibIME`、`.../Fcitx5/Core`），确认再写。

## 禁止：不要碰用户正在使用的桌面

这些命令会打断用户当下的输入，**任何情况下都不许执行**：

- `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`kill`/`pkill` 任何 fcitx5 进程
- `dpkg -i`、`apt install`、`systemctl --user restart fcitx5`
- 修改 `~/.config/fcitx5/` 下的任何文件

验收要跑的真实输入法行为，用仓库里的探针（`huixin-session-probe`、`huixin-replay`）在内存里验证，
或者写进 issue 交给人在自己的会话里做。装包、重启、切输入法都是人的动作。

## 代码风格

C++20，4 空格缩进，不用制表符，行尾不留空白（CI `lint` 会查）。
中文注释，句子短，不写「本函数用于」这类废话。

## 做完了的标准

不是「代码写了」，而是：

- `./scripts/build.sh` 通过；
- `./scripts/build.sh --deb` 能出包；
- 构建与探针输出齐全（真机打字验收由人做，见下面「禁止」）；
- PR 里贴了这些输出。

「应该可以」不算完成。
