# 任务：皮肤切换即时生效：huixin-theme on/off 写完配置后热重载 classicui（b304，Closes #1297）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

## 背景

用户从悬浮条皮肤菜单或设置中心点皮肤后，`huixin-theme on <主题>` 只写 `classicui.conf`，候选窗仍是旧配色，必须手动 `fcitx5 -r -d` 才看到变化。fcitx5 有现成的 `org.fcitx.Fcitx.Controller1.ReloadConfig`，重载后 classicui 按新配置重画，不必重启进程。

## 已核实事实

- `tools/huixin-theme` 是纯 bash：`cmd_on()` 写 `Theme=`/`Font=` 后输出 `hint=运行 fcitx5 -rd 生效（本脚本不重启输入法）`；`cmd_off()` 同样；`--quiet` 只输出 `theme=` 一行；`--json` 输出单行 JSON，键序固定。
- `selftest()` 在 `tools/huixin-theme` 里，用临时 `XDG_CONFIG_HOME`/`XDG_DATA_HOME`/`HUIXIN_THEME_ROOT` 跑 `st_run`，断言 `on`/`off` 的整段输出（含 `hint=` 行），现有断言随新字段一起改。
- fcitx5 桌面会话的 D-Bus 名字是 `org.fcitx.Fcitx`，对象 `/controller`，接口 `org.fcitx.Fcitx.Controller1`，方法 `ReloadConfig`（`fcitx5-remote -r` 走的同一条）。本机有 `/usr/bin/busctl` 与 `/usr/bin/gdbus`。
- 用户会话里 fcitx5 通常已运行；无人值守/CI 环境总线不可用或方法调用失败都必须不改变退出码。
- `docs/THEME.md` 现有一句「候选窗本身仍要 `fcitx5 -r -d`（或点「重启输入法」）后才换色」，需按新行为改口径。

## 要做

1. 在 `tools/huixin-theme` 加 `reload_fcitx_config` helper：
   - 先试 `busctl --user call org.fcitx.Fcitx /controller org.fcitx.Fcitx.Controller1 ReloadConfig`（关掉 stderr 噪音，加 2 秒超时，例如 `timeout 2`）；
   - `busctl` 不存在或被跳过时回退 `gdbus call --session --dest org.fcitx.Fcitx --object-path /controller --method org.fcitx.Fcitx.Controller1.ReloadConfig`（同样 2 秒超时）；
   - 两条都不可用（命令缺失）→ `skip`；命令存在但调用返回非 0 → `fail`；返回 0 → `ok`。
   - 不得执行 `fcitx5`、`fcitx5-remote`，不重启/杀进程。
2. `cmd_on` 与 `cmd_off` 写完 `classicui.conf` 后调用该 helper：
   - 文本模式在原有行之后加一行 `reload=<status>`；`ok` 时把 `hint=` 改为 `hint=候选窗已热重载`；`skip`/`fail` 保留原 `hint=运行 fcitx5 -rd 生效（本脚本不重启输入法）`。
   - `--quiet` 模式保持单行 `theme=`，不打印 `reload=`。
   - `--json` 模式在对象末尾追加 `,"reload":"<status>"`，原有字段与顺序不动；`hint` 同现状不进 JSON。
   - 退出码不变（reload 失败不影响 0）。
3. 扩展 `selftest()` 三条路径（都用临时 PATH 与假脚本，不碰真实会话总线）：
   - 假 `busctl` 成功并记录参数 → `reload=ok`、日志里有 `ReloadConfig`、hint 为热重载；
   - 假 `busctl` 退出 1 → `reload=fail`、退出码 0、hint 仍是手动重启；
   - PATH 里只有临时目录（无 busctl/gdbus）→ `reload=skip`、退出码 0。
   已有 `on`/`off`/`--quiet`/`--json` 期望字符串同步更新。
4. `docs/THEME.md` 改掉「候选窗本身仍要 fcitx5 -r -d 后才换色」：写入后自动重载，总线不可用才提示手动重启；悬浮条菜单与设置中心提示口径保持一致。
5. 面板与设置中心只调用 `huixin-theme`，不改它们的代码；确认新输出行不会破坏现有解析（退出码与 `--quiet` 不变）。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不执行 `fcitx5`、`fcitx5-remote`、`systemctl`、`dpkg`、`apt`；不读写真机上 `~/.config/fcitx5/`。
- 只改 `tools/huixin-theme`、`docs/THEME.md`、`docs/verification/b304.md`、`VERSION`（开工时 `cat VERSION` 现读，第三位 +1），别的不动。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写家目录点目录的绝对路径（CI lint 会查）。

## 交付物

- `tools/huixin-theme` 的 reload helper、`cmd_on`/`cmd_off` 接入与 selftest 三路径断言。
- `docs/THEME.md` 口径更新。
- `docs/verification/b304.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - `./tools/huixin-theme --selftest | tail -5` 及含 reload 三路径的原始输出行；
  - 假 `busctl` 的调用记录与三种状态输出（`reload=ok` / `reload=fail` / `reload=skip`）；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb` 与 `check-deb` 汇总行；
  - `./scripts/check-cli-selftest.sh | tail -3`。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 2 次。第 3 次 Bash 之前先写 `docs/verification/b304.md` 骨架，第 8 次之前必须改过 `tools/huixin-theme`。

**第 10 分钟前先建 `docs/verification/b304.md` 骨架**（节标题 + 口径写满），
再改脚本。交付自检只认 `docs/verification/` 本轮有改动：文档缺失时整轮判废，代码连同分支
一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
