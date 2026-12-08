你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B7.md`。

# 任务：B7 状态栏动作与快捷键

一单一件事：**把已有能力做成可点的动作**，不造窗口、不改排序。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。
- **不许 git commit / push / 开 PR / 合 PR**。
- 动作回调里不许阻塞：`xdg-open` 之类用 `fork` + `exec`，不 `system()`，不等待子进程。
- `keyEvent` 里不做文件 IO、不做大分配。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须把 `VERSION` 第三位 +1。
- 只用两个 CI 发行版都有的接口：22.04 是 fcitx5 **5.0.14**，24.04 是 **5.1.7**，本机头文件是 5.1.22。
  头文件里带 `@since 5.1.x` 的接口一律不许用（`grep -rn "@since 5.1" 头文件目录` 自查）。

## 已核实的接口（本机 5.1.22 头文件，已用 `g++ -fsyntax-only` 编过）

```cpp
#include <fcitx/action.h>
#include <fcitx/instance.h>
#include <fcitx/inputcontext.h>
#include <fcitx/userinterfacemanager.h>

auto action = std::make_unique<fcitx::SimpleAction>();
action->setShortText("符号");
action->setLongText("插入常用符号");
action->connect<fcitx::SimpleAction::Activated>(
    [](fcitx::InputContext *ic) {
        if (!ic) return;
        ic->commitString("，。？！");
    });
instance->userInterfaceManager().registerAction("huixin-symbols", action.get());
```

- **没有** `AddonInstance::actions()`；**没有** `fcitx::Action{名字, 标签, 回调}` 这种构造
  （`Action` 只有默认构造，`setName` 是私有）。注册只有一条路：`SimpleAction` + `registerAction(name, ptr)`。
- 析构前 `instance->userInterfaceManager().unregisterAction(action)`。
- 取上下文：`instance->mostRecentInputContext()`（可能为空）；上屏：`ic->commitString(text)`。
- 判键：`key.check(FcitxKey_semicolon, fcitx::KeyStates(fcitx::KeyState::Ctrl))`，
  `Ctrl+.` 用 `FcitxKey_period`；写在 `keyEvent` 里，只在缓冲为空时判，别抢正常输入。
- **不许用** `fcitx::Action::setHotkey`：头文件写的是 `@since 5.1.11`，22.04 / 24.04 都没有。
- `data/huixin.conf` 是输入法条目（Name/Icon/Label/LangCode/Addon/Configurable），不是插件配置，
  快捷键不写在这里。
- 模糊音开关用现成的 `HuixinConfig`：`FuzzyZhiChiShi` / `FuzzyNL` / `FuzzyNasal` 三项一起翻，
  改完调引擎的 `applyConfig()`，再 `save()`。

## 要注册的 8 个动作（名字固定，不许改）

| 名字 | 行为 |
|---|---|
| `huixin-settings` | `fork` + `exec` `fcitx5-configtool` |
| `huixin-phrases` | `fork` + `exec` `xdg-open ~/.config/huixin/phrases.txt`；文件不存在先建空文件 |
| `huixin-symbols` | `commitString` 常用符号 `，。？！：；（）【】「」…—`；`Ctrl+;` |
| `huixin-emoji` | 复用 B6 已合入的 `src/emoji_table.h` 与 `data/emoji.tsv`，取常用表情上屏；表缺失时静默不动；`Ctrl+.` |
| `huixin-fullwidth` | 全角/半角沿用系统 `Shift+Space`：动作只做提示，**不改任何配置** |
| `huixin-vkeyboard` | 软键盘同理：只登记动作，切换交给 `virtualkeyboard` 自己的快捷键，不改配置 |
| `huixin-fuzzy` | 三组模糊音一起开关（见上） |
| `huixin-logdir` | `fork` + `exec` `xdg-open ~/.local/share/huixin/` |

- 动作对象由引擎持有（`std::vector<std::unique_ptr<fcitx::SimpleAction>>`）。
- 每个回调先判空、先判密码框；任何失败静默返回，不许让异常跑到 fcitx 主循环。
- 全角/软键盘两条若最终只能做提示，在 `docs/verification/b7.md` 里写明“未找到公开接口，只登记提示”，
  不许改用户配置去硬凑。

## 探针 `tools/actions_probe.cpp` → `huixin-actions-probe`

- 逐行 `action: name=<n> label=<l> key=<k|->`
- 校验：8 个名字齐全、无重复、都以 `huixin-` 开头
- 回调在无 GUI 下直接调用不崩
- `total=<n> pass=<n> fail=<n>`，不通过即退出码非零
- CMake 照 `huixin-punct-probe` / `huixin-config-probe` 的写法加 target 与 install

## 文档

`docs/verification/b7.md`：上面每条命令 + 原始输出 + `check-deb` 的 `total=` 行；
`docs/PLAN.md` 功能表加一行。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-actions-probe` 全过（贴原始输出）
3. `huixin-replay` 与 `docs/verification/m9d.md` 逐项相同
4. `./scripts/check-deb.sh <deb>` 25/25
5. `VERSION` 第三位已 +1
6. PR 正文含上述原始输出与 `docs/verification/b7.md`

## 本轮补充（审查打回 PR #130）

上一轮（分支 `task/task-b7-1208190916`，commit `c650e44`）代码与探针是过的：
`huixin-actions-probe` 28/28，`huixin-replay --mode base` 与 `docs/verification/m9d.md`
逐项相同（`commits=2727 top1=0.772 top3=0.948 mrr=0.861 avg_rank=0.530 miss=104`），
但交付不齐被关。重跑照原任务单，另补四条：

1. **基于 origin/main 重做**。`c650e44` 的基线是 b6（#127），之后 b9（#126）在
   `src/huixin.h` 同一处加了联想成员与 `commitAssoc()`。把 `actions()`、`toggleFuzzy()`
   接在 b9 那些成员之后，别删别人的实现；不要让 PR 出现冲突。
2. **`VERSION` 写 0.1.32**。main 已经是 0.1.31（b9 提的），第三位要相对 main +1，
   写 0.1.31 等于没动。
3. **必须写 `docs/verification/b7.md`**，贴 `./scripts/build.sh`、`huixin-actions-probe`
   的 `total=` 行、`huixin-replay --mode base` 的 `commits=` 行、`check-deb` 的 `total=` 行。
   上一轮这份文件完全没写。
4. **PR 正文贴原始输出**，不能只贴 `Built target` 行。

可复用 `c650e44` 的 `src/actions.h`、`src/actions.cpp`、`tools/actions_probe.cpp`，以及
`src/huixin.{h,cpp}` 里 b7 那部分改动。该分支已关闭，只搬代码，不要往那个分支 push。

## 本轮补充二（审查打回 PR #138）

代码与指标审查已全过（审查侧复跑：`./scripts/build.sh` 通过、`huixin-actions-probe` 28/28、
`huixin-replay --mode base` 与 `docs/verification/m9d.md` 逐行相同、deb 0.1.33、
`check-deb` 25/25、CI 四项绿）。只差交付记录，按下面两条补；代码整份复用
commit `4381174`，不要重新设计、不要换实现。

1. **PR 正文必须贴原始输出**。只贴 `Built target` 行等于没贴（PR #138 正是因此被打回）。
   至少贴这些：
   - `huixin-actions-probe` 逐行 `PASS` / `action:` 与末行 `total=28 pass=28 fail=0`；
   - `huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base` 的 6 行；
   - `check-deb.sh` 末段 `PASS` 与 `total=25 pass=25 fail=0`；
   - `./scripts/build.sh` 的最后一行 `[100%] Built target huixin-replay`。
2. **`docs/verification/b7.md` 第 192–194 行的临时路径不合格**：那三行落在当前会话的
   一次性缓存目录里，路径带代理工具名（违反 AGENTS 硬规则 4），而且该目录会被清理，
   证据无法复核。重跑探针时把临时目录固定到别处，例如
   `TMPDIR=/tmp/huixin-actions-probe ./build/huixin-actions-probe`，再把 `/tmp/...` 的真实路径贴进去。

其余不变；`VERSION` 已是 0.1.33，不用再动。

## 本轮补充三（审查打回 PR #140）

代码与指标审查全过（审查侧复跑：`./scripts/build.sh` 通过、`huixin-actions-probe` 28/28、
`huixin-replay --mode base` 与 `docs/verification/m9d.md` 逐行相同、deb 0.1.33 共 2646886 字节、
`check-deb` 25/25、`docs/verification/b7.md` 里的 `/tmp` 路径已合格）。只差一条：

1. **不许改 `scripts/` 下的任何文件**，包括 `scripts/supervisor.sh`。本单可以动的只有
   `src/`、`tools/`、`CMakeLists.txt`、`data/`、`docs/`、`VERSION`。调度器要改就写进交付说明，
   由人另开 `chore(cc)` 单，不要顺手提交——那个改动本身也没生效（路径拼成
   `docs/verification/task-b7.md`，真实文件是 `docs/verification/b7.md`）。
2. 代码整份复用 commit `5c183ad`，只把 `scripts/supervisor.sh` 的改动去掉，其余文件逐字相同；
   不要重新设计、不要换实现。
3. PR 正文仍按「本轮补充二」第 1 条贴原始输出；正文自己写，不要去改生成正文的脚本。

其余不变。
