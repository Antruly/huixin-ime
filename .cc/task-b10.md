你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`.github/issues/B10.md`。

# 任务：B10 双拼（三套方案）

一单一件事：**加双拼**，默认关闭；全拼行为一个字都不能变。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`。
- **不许 git commit / push / 开 PR / 合 PR**。
- `keyEvent` 里不许文件 IO、网络；方案表编译进二进制。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须把 `VERSION` 第三位 +1。

## 实现要点

### 1. `src/shuangpin.{h,cpp}`

```cpp
enum class Scheme { None, Flypy, Ms, Abc };
// 两键 -> 音节；返回 false 表示不是合法组合
bool decode(Scheme s, char first, char second, std::string &syllable);
```

- 三张映射表用 `constexpr` 数组写在 `.cpp` 里，附注释出处
- 零声母规则、`;` 的特殊用法按 scheme 分别处理

### 2. 接入 `src/pinyin_core.cpp`

- 输入缓冲由「字母串」改成「双拼键串」时，每次按键尝试把最近两键解成一个音节；
  解不出就回退成原样（当全拼处理）
- 生成的音节串喂给现有 lattice，不新写语言模型
- `preedit` 显示原始按键；`ShowFullPinyin` 打开时显示还原音节

### 3. 配置

`src/config.cpp` 加 `Shuangpin`（枚举，`EnumOption`，带中文标签）与 `ShowFullPinyin`（bool，默认 false）。

### 4. 探针 `tools/shuangpin_probe.cpp` → `huixin-shuangpin-probe`

固定前缀：
- `scheme: name=<flypy|ms|abc> cases=20 pass=20`
- `decode: keys=<ab> syllable=<x> ok=<0|1>`
- `literal: keys=<a> syllable=<a> ok=1`（零声母单键）
- `total=<n> pass=<n> fail=<n>`

### 5. 文档

`docs/verification/b10.md`（命令 + 原始输出 + `check-deb` 的 `total=` 行）；`docs/PLAN.md` 加一行。

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-shuangpin-probe` 全过（贴原始输出）
3. `huixin-replay` 在默认方案下与 `docs/verification/m9d.md` 逐项相同
4. `./scripts/check-deb.sh <deb>` 25/25
5. `VERSION` 第三位已 +1
6. PR 正文含上述原始输出与 `docs/verification/b10.md`
