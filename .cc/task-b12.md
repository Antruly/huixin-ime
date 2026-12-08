# [B12] 设置入口：配置项说明补齐 + `huixin-settings` 命令行

## 已核实（别再重做，也别推翻）

- `src/config.h` 已有 12 个配置项且中文标签齐全：`PageSize`、`DualTrack`、`Learning`、`EventLog`、
  `ClearLearning`、`Shuangpin`、`ShowFullPinyin`、`Punctuation`、`Assoc`、`FuzzyZhiChiShi`、
  `FuzzyNL`、`FuzzyNasal`。
- 其中只有 6 项带 tooltip（`ShowFullPinyin`、`Punctuation`、`Assoc`、三个模糊音）。缺 tooltip 的正好是
  `PageSize`、`DualTrack`、`Learning`、`EventLog`、`ClearLearning`、`Shuangpin`——这一单只补这 6 条，
  已有的文案不要重写。
- `tools/config_probe.cpp` 已有键名归一（`PageSize` 与 `page-size` 都认）、取值校验、`loadConfig` /
  `saveConfig` 读写。命令行复用它的映射表，不许另写一套。
- 写盘只能走 `huixin::saveConfig`：它把整份配置序列化后 `safeSaveAsIni` 重写，**注释会丢**，与
  `fcitx5-configtool` 行为一致。需求里不许承诺「保留注释」。
- 本机与 CI 镜像都没有 `qtbase5-dev` / `qt6-base-dev`（`ls /usr/lib/*/cmake | grep -ci qt` 为 0），也没有
  `dbus-1` 开发头文件（`pkg-config dbus-1` 失败）。`reload` 不能链 libdbus，只能调外部命令。
- fcitx5 控制器接口是 `org.fcitx.Fcitx.Controller1`（不是 `org.fcitx.Fcitx5.Controller1`），方法
  `ReloadConfig`，对象路径 `/controller`，会话总线名 `org.fcitx.Fcitx5`——按 `fcitx5-remote` 里的字符串核实。
- 短语表以 `src/phrase_table.cpp` 为准：`$XDG_CONFIG_HOME/huixin/phrases.txt`（缺省
  `~/.config/huixin/phrases.txt`），每行 `缩写<TAB>整段`，`#` 开头是注释。

## 需求

1. `huixin-settings`（装到 `/usr/bin`），子命令：
   - `list`：12 项一行一项，列「名称 / 当前值 / 默认值 / 说明」，说明取 tooltip 文本。
   - `get <name>` / `set <name> <value>`：读写 `…/fcitx5/conf/huixin.conf`，走 `loadConfig` / `saveConfig`。
   - `set` 校验：`PageSize` 3–9；布尔只认 `true/false/1/0`（大小写不敏感）；`Shuangpin` 只认
     `none/flypy/ms/abc`。非法值打印原因加退出码 1，**不写盘**。
   - `set` **不自动 reload**：免得构建和自检里出现外部调用。要生效由用户跑 `reload`，或引擎下次启动读。
   - `reload`：先试 `fcitx5-remote -r`；没有该命令再试
     `dbus-send --session --type=method_call --dest=org.fcitx.Fcitx5 /controller org.fcitx.Fcitx.Controller1.ReloadConfig`；
     两者都不可用时提示「重启 fcitx5」并返回非零。**自检与探针一律不执行它**（禁止碰用户桌面），
     只校验命令拼装结果。
   - `phrase list | add <key> <text> | del <key> <text>`：短语表增删查，逐行改写，其余行与注释原样保留。
2. 给上面 6 个缺 tooltip 的配置项补 `ToolTipAnnotation`，一句中文，写清取值/默认值。
3. CMake 里 `install(TARGETS huixin-settings RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})`；
   `scripts/check-deb.sh` 增一行 `usr/bin/huixin-settings`（total 由 25 变 26，PR 正文按 26/26 报）。

## 验收

- `huixin-settings --selftest`：临时 `HOME` 下 12 例——读写回环、`PageSize` 越界不写盘、布尔坏值、
  `Shuangpin` 非法值、`list` 含 12 项、`get` 未知键报错、短语 add/list/del、短语文件注释保留、
  文件缺失时用默认值、`reload` 命令拼装 dry-run、写盘后 `loadConfig` 读回一致、写盘不动其它文件。
  末行 `total=12 pass=12 fail=0`，退出码非零即失败。
- `./scripts/build.sh` 通过；`./scripts/build.sh --deb` 出包；`scripts/check-deb.sh <deb>` **26/26**。
- `docs/verification/b12.md` 贴原始输出；PR 正文贴 build / selftest / check-deb 的原始行。

## 硬规则

- `VERSION` 第三位 +1。
- 自检只写临时 `HOME`，不碰 `~/.config/fcitx5`。
- 不做 Qt 设置窗（依赖缺失）。
