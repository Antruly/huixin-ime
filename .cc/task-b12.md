# [B12] 设置入口：配置项打磨 + `huixin-settings` 命令行

## 背景

现在改设置得开 `fcitx5-configtool` 翻三层，短语表要另开文本编辑器。原计划做 Qt 设置窗，
但本机与 CI 镜像都**没有 qtbase5-dev / qt6-base-dev**（`ls /usr/lib/*/cmake | grep Qt` 为空），
装它需要 sudo 且会把 deb 的依赖链拉长。所以先做不依赖 GUI 框架的那一半。

## 需求

1. `huixin-settings` 命令行（随 deb 安装），子命令：
   - `list`：打印所有可配置项、当前值、默认值、说明
   - `get <name>` / `set <name> <value>`：读写 `~/.config/fcitx5/conf/huixin.conf`
   - `reload`：让 fcitx5 重新加载配置（D-Bus `org.fcitx.Fcitx5.Controller1` 的 reload，失败则提示重启）
   - `phrase list|add|del`：短语表增删查（`~/.config/huixin/phrases.txt`），保留注释行顺序
2. 配置项补齐中文标签与 tooltip：`PageSize`、`DualTrack`、`Learning`、`EventLog`、`ClearLearning`、
   `FuzzyZhiChiShi`、`FuzzyNL`、`FuzzyNasal`、`Punctuation`、`Assoc`、`Shuangpin`、`ShowFullPinyin`
3. `set` 写盘后必须 `reload`，并且落盘格式与 fcitx5 一致（`Name=Value`，节前后不破坏注释）
4. 所有取值做校验，非法值报错退出非零，不写盘

## 验收

- `huixin-settings --selftest`：临时 HOME 下跑 12 个用例（读写、坏值、短语增删、注释保留），退出码非零即失败
- `check-deb` 25/25，且 deb 内含 `/usr/bin/huixin-settings`
- `docs/verification/b12.md` 贴原始输出

## 不做

- 不做 Qt 窗口（依赖缺失，另开一单评估）
- 不做皮肤
