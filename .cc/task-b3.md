你在仓库 ~/dev/huixin-ime 里工作。先读 `AGENTS.md`、`docs/PLAN.md`、`.github/issues/B3.md`。

# 任务：B3 用户短语（缩写 → 整段）

一单一件事：**输入缩写，直接把整段内容出成候选**。别顺手改别的模块。

## 硬规则（违反即打回）

- **不许碰用户桌面**：不要执行 `fcitx5` / `fcitx5 -rd` / `fcitx5-remote` / `dpkg -i` / `apt` / `systemctl`，
  不要改 `~/.config/fcitx5/`。真机验证由人做，你只用探针。
- **不许 git commit / push / 开 PR / 合 PR**，调度器来做。
- `keyEvent` 里**不许**文件 IO、网络、大块分配。读短语表只在按键外的路径发生。
- 密码框（`loggable()` 为假）不读取、不记录、不匹配短语。
- 动 `src/`、`data/`、`CMakeLists.txt` 必须同时把 `VERSION` 第三位 +1。

## 实现要点

### 1. 短语表

新增 `src/phrase_table.{h,cpp}`：

```cpp
class PhraseTable {
public:
    // path 为空或文件不存在 => 空表，enabled() 为 false
    explicit PhraseTable(std::string path);
    bool enabled() const;
    // 只在 mtime/size 变化时真正读盘；其余情况走内存
    void refreshIfChanged();
    // 与 keys 完全相等则返回该缩写下所有内容（按文件顺序）
    std::vector<std::string> match(std::string_view keys) const;
    std::size_t size() const;
};
```

- 解析规则：UTF-8；跳过空行与 `#` 开头的行；`缩写<TAB>内容`，也接受首个空白分隔；
  行内多余空白 trim；坏行跳过并计数（探针要能打出来）
- 存 `std::unordered_map<std::string, std::vector<std::string>>`，保持文件顺序
- `refreshIfChanged()` 用 `stat` 的 `st_mtime` + `st_size`，变化才重建

### 2. 接入

- 引擎构造时按 `~/.config/huixin/phrases.txt` 建表（路径可由配置覆盖也可不覆盖，先写死）
- `keyEvent` 开头（`session->setPageSize` 之后、处理按键之前）调一次 `refreshIfChanged()`：
  它只做一次 `stat`，不读盘
- 生成候选后：若 `phraseTable_.match(session->keys())` 非空，把这些文本按顺序**插到候选最前**，
  `badge` 设为 `"短语"`，`score` 用一个固定高值（要高于任何拼音候选，但不要改动排序器对其它候选的相对顺序）
- 短语候选不参与 `session_rank` 的会话/全局加权，也不写学习信号
- 上屏日志 `source="phrase"`；`index` 用真实下标

### 3. 探针

新增 `tools/phrase_probe.cpp`，产出可执行 `huixin-phrase-probe`：

```
huixin-phrase-probe --file <path>
```

输出必须包含（可 grep 的固定前缀）：
- `phrases: loaded=<N> bad=<M>`
- `match: keys=<k> count=<n> first=<text>`（无命中时 count=0）
- `reload: before=<a> after=<b> changed=<0|1>`（改写文件 mtime 后应 changed=1）
- `missing: enabled=0`（文件不存在时）

退出码：全部符合预期才 0。探针自己造临时文件，不要读用户真实配置。

### 4. 文档

- `docs/verification/b3.md`：命令、原始输出、`check-deb` 的 `total=` 行
- `docs/PLAN.md` 的功能表补一行「用户短语」

## 做完了的标准

1. `./scripts/build.sh` 通过
2. `huixin-phrase-probe --file <tmp>` 全过，贴原始输出
3. `huixin-replay` 全量 top1 不低于 0.96、留出段不低于 0.80（贴原始输出）
   ——留出段门槛与阶段 issue #53 一致；0.945 是上一版任务单写错的数，实测基线就是 0.881
4. `./scripts/check-deb.sh` 25/25
5. `VERSION` 第三位已 +1
6. PR 正文有上述四项的原始输出，`docs/verification/b3.md` 存在

## 审查记录（2026-12-08）

PR #105（`ce356bf`）功能与探针全过：短语探针 10/10、session 15/15、纠错 11/11、
learn 10/10、config 7/7、paging 8/8、p99 2.04ms、deb 25/25、回放 full
`top1=0.967 top3=0.995 avg_rank=0.053 miss=20`，与 `docs/verification/m9d.md` 逐项相同
（回放不挂短语表，可证无回退）。

按第 3 条判**未达标**：留出段 `top1=0.881` < 0.945，PR 已关。

口径冲突待人工定：issue #53 对同一留出集的门槛是 `top1 ≥ 0.80`（M9-d 按它通过），
0.945 在本仓库历史记录里从未出现。定下来之后不用重写代码——把 `ce356bf` 解掉
`VERSION` 冲突（主分支已 `0.1.25`，本单 `0.1.26` 正好第三位 +1）重开 PR 即可。
在此之前不入队。
