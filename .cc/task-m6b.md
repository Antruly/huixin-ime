你在仓库 ~/dev/huixin-ime 里工作。先读：AGENTS.md、docs/PLAN.md §3.2、.github/issues/M6.md（本单做第 2–4 节：页大小、配置、清空）。对应 issue：https://github.com/Antruly/huixin-ime/issues/33

# 任务：M6-b 设置面板与学习数据清空

接上 M6-a 的双轨与标记，把开关交给 fcitx5 设置页：页大小 3–9、双轨、学习、日志、清空。默认值与现行为一致（单轨、学习关、日志关、每页 5）。改完立即生效。

## 允许改动的文件

- `src/config.{h,cpp}`（新增）
- `src/huixin.{h,cpp}`
- `src/global_learner.{h,cpp}`
- `src/log.{h,cpp}`
- `src/pinyin_core.{h,cpp}`
- `tools/config_probe.cpp`（新增可执行 `huixin-config-probe`）
- `tests/config/cases.tsv`（新增）
- `data/huixin-addon.conf.in`
- `.github/workflows/ci.yml`（只在 apt 安装行加 `libfcitx5config-dev`）
- `CMakeLists.txt`、`VERSION`（改成 `0.1.7`）

**不要**动 `src/session_rank.*`、`tools/session_probe.cpp`、`tests/session/`、`tests/global/`、`tests/replay/`、`docs/`、`assets/`、`scripts/`、`data/huixin.conf`、`data/typos.tsv`。

## 执行预算（硬性）

160 轮。顺序固定：

1. 只读这些头文件：`~/.local/opt/huixin-deps/usr/include/Fcitx5/Config/fcitx-config/{configuration.h,option.h,rawconfig.h}`、
   `Fcitx5/Core/fcitx/addoninstance.h`、`Fcitx5/Utils/fcitx-utils/standardpath.h`；
   再看 `src/huixin.h` 的 `Engine` 与 `src/log.h`、`src/global_learner.h` 的开关现状。
2. 先把 `src/config.{h,cpp}` 写出来、加进 `huixin-core`，构建绿；
3. 再接 `Engine::getConfig/setConfig`，构建绿；
4. 最后做运行中开关与清空，每步重新构建。

- 禁止在 `/tmp` 写原型；禁止通读 libime 头文件。
- 每 20 轮 `git status --porcelain` 自查，新 `.cpp` 没进 `CMakeLists.txt` 立刻补。
- 连续两轮无改动就停，写卡点。

## 已核实的事实（本机实测，直接用）

- `Engine` 继承 `fcitx::InputMethodEngineV2`，本身就是 `AddonInstance`，直接覆写 `const Configuration *getConfig() const` 与 `void setConfig(const RawConfig &)` 即可（`addoninstance.h:88-91`）。
- 配置宏在 `fcitx-config/configuration.h`：`FCITX_CONFIGURATION(NAME, ...)`；选项类型看同目录 `option.h`。范围限制优先用现成注解，找不到就在 `setConfig` 里 `std::clamp`，别自己发明接口。
- 配置库 CMake 目标叫 `Fcitx5::Config`，本机前缀与 Ubuntu 都提供（`find_package(Fcitx5Config REQUIRED)`）。
- 配置文件路径走 `fcitx::StandardPath::global().userDirectory(fcitx::StandardPath::Type::Config)` 下的 `fcitx5/conf/huixin.conf`，头文件是单数 `fcitx-utils/standardpath.h`。**不要**用 `StandardPaths` / `standardpaths.h`：Ubuntu 22.04 / 24.04 的 `libfcitx5utils-dev` 只有单数那份（24.04 包清单已核实），本机 deps 前缀 5.1.22 两份都有，按本机写会在 CI 挂。
- `data/huixin-addon.conf.in` 现在是 `Configurable=False`，要改成 `True`；`data/huixin.conf` 是输入法条目，不用动。
- CI 的 apt 行在 `.github/workflows/ci.yml:28-30`，现在装 `fcitx5 libfcitx5core-dev libimecore-dev libimepinyin-dev libboost-dev`，加 `libfcitx5config-dev` 一处即可（22.04 / 24.04 都有这个包）。
- `EventLog` 只有构造时 `enabled_`，没有运行时开关；`GlobalLearner` 用 `enabled_` + 后台线程，需要能开能关。
- M6-a 已给 `Candidate` 加了 `badge`、给 `PinyinSession` 加了 `setDualTrack(bool)`；页大小同理，加 `setPageSize(int)`，`updateUI()` 每次刷新都取当前值。
- `HUIXIN_LEARN` / `HUIXIN_LOG` 语义保持不变：值 `1` 强制打开；配置为关 + 环境为开 = 开；环境不能把配置打开的东西关掉。

## 审查打回（PR #38，第一轮）

- 上轮本机已过：`./scripts/build.sh` 绿、四组探针 13/13、13/13、7/7、10/10 全 `fail=0`、deb `0.1.7` 内容齐、`huixin-config-probe` 对用户配置路径退出码 3；CI `lint` 与 `version-bump` 绿。
- 唯一卡点：`src/config.cpp` 用了 `<fcitx-utils/standardpaths.h>` 与 `fcitx::StandardPaths`，Ubuntu 22.04 / 24.04 没有这个头，两个 build job 分别在 31s / 33s 编译失败。
- 上一轮的完整实现留在已关闭的 PR #38（分支 `task/task-m6b-120711`，已推到 origin）。本单从 `main` 起步要重做一遍，别从零设计：`git fetch origin` 后 `git show origin/task/task-m6b-120711:<路径>` 按文件取；`.cc/patches/m6b-round1.patch` 也有整份补丁，可 `git apply` 落到工作区（只读参考，不许 commit/push/建分支）。
- 改法：`defaultConfigPath()` 换成单数 `#include <fcitx-utils/standardpath.h>` 与 `fcitx::StandardPath::global().userDirectory(fcitx::StandardPath::Type::Config)`（5.1 里标 deprecated，只出警告）。
- 范围：除此之外的代码与上轮一致即可，别顺手改需求。
- 交付前必须 22.04 / 24.04 两个 build job 真绿；本机绿不算数，本机前缀比 Ubuntu 新。

## 规则

- 默认值：`PageSize=5`（3–9 夹取）、`DualTrack=false`、`Learning=false`、`EventLog=false`、`ClearLearning=false`。
- 运行中改配置立即生效：学习开 → 建目录起线程；学习关 → 先 `flush()` 再停写，不删已学数据；日志同理；页大小下一键生效；双轨下一键生效。
- `ClearLearning=true` 时：清空权重（停线程、删 `weights.tsv`、清内存）、把 `ClearLearning` 写回 `false` 并落盘；只删 `weights.tsv`，保留 `learning/` 目录。
- 密码框永不学习，任何开关下都成立。
- 配置读写失败要能降级：坏行、缺文件、未知键 → 用默认值，不崩、不覆盖用户文件。

## `huixin-config-probe`（新增）

```bash
huixin-config-probe --conf <path> [--set key=value] [--get key] [--cases <tsv>]
```

- `--conf` 必须给；路径落在用户配置目录（`$XDG_CONFIG_HOME/fcitx5` 或 `$HOME/.config/fcitx5`）时直接退出码 `3`，绝不写用户配置。
- 逐条 `PASS` / `FAIL`，末行 `total=N pass=N fail=N`；退出码 `0` 全过、`1` 有用例失败、`3` 配置路径不可用。
- 断言用例（`tests/config/cases.tsv`，`指令<TAB>参数`）：
  1. 默认值五项；
  2. `set page-size=2` → 读回 3；`set page-size=10` → 读回 9；
  3. `Learning=true` 时学习可写、`=false` 时不再新增条目（用 `--learn-dir` 指到 `build/` 下验）；
  4. `ClearLearning=true` 后 `weights.tsv` 不存在、条目 0、配置值回 false；
  5. 坏行 / 缺文件 / 未知键不崩，走默认值。

## 步骤

1. `./scripts/build.sh` 确认基线绿（M6-a 已合入 main）。
2. `src/config.h/cpp`：`HuixinConfig` 五项 + `load(path)` / `save(path)`；不依赖 fcitx 运行实例，probe 能直接调。
3. `CMakeLists.txt`：`huixin-core` 加 `src/config.cpp`；`huixin` 链 `Fcitx5::Config`；新增 `huixin-config-probe`（链 `huixin-core` 与 `Fcitx5::Config`，照 `huixin-learn-probe` 的写法随 deb 装 `/usr/bin`）。
4. `src/huixin.{h,cpp}`：构造时读配置（缺文件用默认值），`getConfig/setConfig` 接上；`setConfig` 里把变化应用到 `PinyinSession`、`GlobalLearner`、`EventLog`。
5. `src/global_learner.{h,cpp}`：加 `setEnabled(bool)` 与 `clear()`（返回删除条数）。
6. `src/log.{h,cpp}`：加 `setEnabled(bool)`，关闭时刷完队列再停。
7. `data/huixin-addon.conf.in`：`Configurable=True`。
8. `.github/workflows/ci.yml`：apt 行加 `libfcitx5config-dev`。
9. `VERSION` 改 `0.1.7`。

## 交付检查表（缺一条就算没做完）

```bash
./scripts/build.sh
cat VERSION                                   # 0.1.7
grep -n 'config.cpp\|config_probe\|Fcitx5::Config' CMakeLists.txt
grep -n 'libfcitx5config-dev' .github/workflows/ci.yml
grep -n 'Configurable' data/huixin-addon.conf.in
./build/huixin-config-probe --cases tests/config/cases.tsv; echo "exit=$?"
./build/huixin-session-probe --cases tests/session/cases.tsv; echo "exit=$?"
./build/huixin-learn-probe --cases tests/global/cases.tsv --dir build/learn-db; echo "exit=$?"
./scripts/build.sh --deb
dpkg-deb -c build/huixin-ime_0.1.7_*.deb | grep -E 'libhuixin\.so|huixin-addon\.conf|huixin\.conf|bin/huixin-(config|learn|session)-probe'
```

- 三组 `--cases` 全 `fail=0`、退出码 `0`，旧用例不回归。
- 默认配置下行为与 M6-a 一致（可拿 `git stash` 前后对比输出，贴进 PR）。
- 清空前后的 `weights.tsv` 存在性、条数、`ClearLearning` 复位值，贴原始输出。

## 明确禁止

- 不写 `~/.config/fcitx5/`、不写 `~/.local/share/huixin/`（probe 一律 `build/` 下）。
- 不执行 `fcitx5`、`fcitx5 -rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`、`fcitx5-configtool`。
- 不改候选打分公式、不把全局权重注入排序。
- 不 `git commit`、不 `git push`、不开 PR、不关 issue，也不建/切分支：改动只留在工作区交给 supervisor。上轮有人在 `main` 上直接 commit，PR 建不出来，返工一整轮。
- 代码、注释、提交信息里不出现任何 AI/工具的名字。

## 结束时输出

1. 改动文件清单（路径 + 一句作用）
2. `./scripts/build.sh` 最后 5 行
3. 上表每条命令的原始输出与 `echo $?`
4. `huixin-config-probe` 的 `tests/config/cases.tsv` 全部行
5. 取舍说明（15 行以内）：配置怎么落到 fcitx5 标准路径、运行时开关怎么保证不丢已学数据、清空为什么保留目录
