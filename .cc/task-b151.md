# 任务：huixin-dict 加 --data-dir（task-b151，Closes #824）

约定见 `docs/DEVELOPMENT-PROCESS.md` 第 8 节。本模板的 `##` 七节不要增减。

closes: yes

## 背景

`huixin-replay`（b147）、`huixin-probe`（b148）、`huixin-settings learn`（b149）都已支持 `--data-dir <目录>`，
冻结数据根不用再借 `XDG_DATA_HOME`。用户词库工具 `huixin-dict` 还只能靠 `--path <文件>` 或环境变量改根，
口径仍分叉。本单只动 `tools/dict.cpp`，加同名开关，不动引擎、不升 `VERSION`。

## 已核实事实

以下均在 `origin/main 6da4bdc`（`VERSION=0.3.39`）上复现。

- `tools/dict.cpp:392` `int main(int argc, char **argv)`：`argv[2..]` 循环里只摘 `--path` 与 `--path=`
  （`:407` / `:413`），其余进 `args`；`path.empty()` 时调 `huixin::defaultUserDictPath()`（`:420`），
  仍为空报 `找不到用户数据目录：给 --path` 退 `kExitFail`（1）。
- `src/core/user_dict.cpp:72-78` `defaultUserDictPath()`：`platform::dataDir() + "/userdict.txt"`，空根返回空串。
- 退出码常量 `tools/dict.cpp:22-25`：`kExitOk=0`、`kExitFail=1`、`kExitUsage=2`、`kExitNotFound=4`。
- `usage()` 在 `tools/dict.cpp:28`，`:35` 是 `--path <文件>` 那一行。
- `--path` 现在是路径覆盖；`--data-dir` 应给的是目录根，最终路径 `<目录>/userdict.txt`。`--path` 优先。
- 其它工具的错误口径：`tools/replay.cpp:3514-3517`、`tools/probe.cpp:434-443`：`std::filesystem::exists` +
  `is_directory`，不满足时报 `数据目录不存在: <dir>` 并退 1；缺值 / 空串退 2。
- 现状实测（会红）：`./build/huixin-dict list --data-dir build/b151-root` 不认该开关（被当成位置参数），
  `list` 报用法退 2。
- 无 `huixin-dict` 专用 probe；验收走真实 CLI 输出，`./scripts/build.sh` 末尾 8 行照贴。

## 要做

1. `tools/dict.cpp` 的 `main()` 参数解析循环里增加 `--data-dir` 与 `--data-dir=` 两种写法（任意位置可给），
   与 `--path` 一样摘掉它和它的值：
   - `--data-dir` 后没有值、或 `--data-dir=` 空串 → `usage(std::cerr)` + `return kExitUsage`（2）。
   - 用了 `--data-dir` 时校验目录：`std::filesystem::exists(dir, ec)` 且 `!ec && is_directory(dir, ec)`，
     不满足 → `std::cerr << "数据目录不存在: " << dir << '\n'` + `return kExitFail`（1）。
     目录存在即可，不要求 `userdict.txt` 已在。
2. 计算词库路径的优先级：`--path` > `--data-dir`（拼 `<目录>/userdict.txt`）> `defaultUserDictPath()`。
   不给两个开关时行为与现状一致；`--path` 与 `--data-dir` 同时给时以 `--path` 为准。
3. `usage()` 在 `--path` 行下面补一行 `--data-dir <目录>`（写明等价于 `--path <目录>/userdict.txt`，`--path` 优先）。
4. 只动 `tools/dict.cpp` 与 `docs/verification/b151.md`。

## 不许

- 不执行 `git commit`、`git push`、`gh pr create`、`gh pr merge`、`git switch main`。
- 不改 `src/`、`data/`、`CMakeLists.txt`、`VERSION`、其它 `tools/*`。
- 不改 `add / list / remove / export / import` 五个子命令的输出格式与退出码语义。
- 不为了测试写 `~/.local/share/huixin`、`~/.config/fcitx5/` 或真实配置；夹具只落 `build/` 下，收尾可保留；
  不跑 `fcitx5`、`dpkg`、`apt`、`systemctl`。
- 文档、注释、提交信息里不出现代理/IDE 工具名；文档里不写 `/home/<用户名>/…` 绝对路径
  （家目录前缀脱敏成 `~` 并注明「家目录已脱敏，其余原样」，或只用 `build/` 相对路径）。

## 交付物

- `tools/dict.cpp` 的改动。
- `docs/verification/b151.md`，必须有 `## 3. 原始输出`（PR 正文会自动摘这一节）：
  - 改前先把现二进制留一份（`cp build/huixin-dict build/huixin-dict-before`），贴一条改前会红的原始行
    （`list --data-dir build/b151-root` 打用法、`rc=2`）；
  - 夹具根 `build/b151-root/userdict.txt` 的构造（2 行 `词<TAB>拼音`）与 `--data-dir build/b151-root list`、
    `--data-dir=build/b151-root list` 的原始输出；
  - 拷贝一份夹具根，带 `--data-dir` 依次跑 `add 测试 ce'shi`、`list`、`remove 测试`、`export build/b151-out.txt`、
    `import build/b151-out.txt`（可先删掉拷贝里的条目再导入），贴命令 `rc=` 与关键输出；
  - 不给 `--data-dir` 时与改前二进制对比：同一 `XDG_DATA_HOME=build/b151-root` 下 `list` 输出一致
    （贴 `sha256sum` 或 `cmp` 结论）；
  - `--path` 与 `--data-dir` 同时给时以 `--path` 为准的原始行；`--data-dir=<根>` 写法；
  - 错误路径：`list --data-dir`（缺值）、`list --data-dir=`（空串）、`list --data-dir build/b151-不存在`、
    `--data-dir build/b151-file`（普通文件不是目录）各自的 `rc=` 与报错行；
  - `./build/huixin-dict --help` 里 `--data-dir` 那一行；
  - `./scripts/build.sh` 末尾 8 行、`./scripts/build.sh --deb | tail -1`、
    `./scripts/check-deb.sh build/huixin-ime_*.deb | tail -1`（注意 build/ 可能有多个旧 deb，直接指定本轮产出的 deb）。
- `## 4. 结论` 一节逐条核对验收点。

**不要提交、不要推送、不要开 PR；改完保持工作区有改动即可**，提交与 PR 由调度器做。

## 预算

最多 25 轮，构建最多 3 次。**第 3 次 Bash 之前先建 `docs/verification/b151.md` 骨架**（节标题 + 口径写满），
**第 8 轮之前必须改过 `tools/dict.cpp`**。交付自检只认 `docs/verification/` 本轮有改动：
文档缺失时整轮判废，代码连同分支一起丢。数字边跑边填，收尾必须给真实输出，不许只写「自动项全过」。
