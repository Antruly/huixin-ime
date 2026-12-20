你在仓库 ~/dev/huixin-ime 里工作。先读 `src/fcitx5/huixin.cpp` 的 `keyEvent`（在候选生成前如何拦截特殊串——参考金额通道 `moneyKeys` 与「整串组装」的拦截写法，约 1400 行前后）、`src/core/emoji_table.*`（表情/符号表加载与查询）、`src/core/phrase_table.*`（短语表）。数据文件：`data/emoji.tsv`、`data/symbols.tsv`、`~/.config/huixin/phrases.txt`、以及 b294 新增的 `data/kaomoji.tsv`（若该单未合，本单自己按 `分类<TAB>文本` 建一份 ≥80 条的 `data/kaomoji.tsv` 并进包）。

# 任务：B296 `v/` 快捷菜单——输入框里打 `v/` 列出 颜文字 / 表情 / 特殊符号 / 短语，选一类再选词上屏

## 用户原话

> 「按 v/ 之后在输入框显示要选择的功能，比如出现颜文字，表情，特殊符号，短语等」

## 目标

在**任何未组句状态下**打 `v` 再打 `/`（即 preedit 显示 `v/`，两键）时，不按拼音解码，改弹出一组「功能分类候选」：

```
1 颜文字   2 表情   3 特殊符号   4 短语   5 常用日期
```

按数字选中某一类 → 候选换成该类的条目（分页，每页按现有 `PageSize`；`-`/`=` 翻页；`⌥`备用集不参与），再按数字选中具体条目 → `commitString` 上屏（颜文字/表情/符号/短语文本），然后回到普通输入。按 `Esc` 或退格把 `v/` 删空即退出。

## 要做的

1. 在 `keyEvent` 里识别：preedit 恰好等于 `"v/"`（`session->keys()=="v/"`）且无组句时进入「快捷菜单模式」状态机（独立状态，不要混进 pinyin 候选；用 `State` 新字段，记住当前是哪一层：分类层 / 条目层 + 当前分类）
2. **分类层**：候选用现有候选组件呈现（序号 1–5 可见、能数字选、能点击；带主题标记不需要新标记），文本分别为「颜文字 / 表情 / 特殊符号 / 短语 / 常用日期」；`updateUI` 的 preedit 显示 `v/`
3. **条目层**：数据来源——颜文字 `kaomoji.tsv`、表情 `emoji.tsv`、符号 `symbols.tsv`、短语 `phrases.txt`（短语只列词条文本），日期用 `std::chrono` 取今天 +1/+2 天生成 `YYYY-MM-DD`/`M月D日` 各一条即可；每页与现有 `PageSize` 一致，`-`/`=` 翻页；`Esc` 退一层（条目→分类→退出），`⌫` 逐步删 `v/` 退出
4. **选词上屏**：直接 `commitString(text)`，记进 `appendContextTail`，并**不写学习权重**（不是选词学习信号）；上屏后清状态、`updateUI`
5. **不干扰正常输入**：`v` 单独打（还没打 `/`）仍按拼音出「v」/普通候选；`v/` 只在两键都在时成立；密码框内（`!loggable`）不影响（本功能不写日志，但密码框里也别提交到错误上下文——用现有 `loggable` 语义，若现有语义是「不记日志」则此模式照常可用即可，写清楚）
6. 探针：新增 `huixin-probe --vmenu`（或扩展现有 key_probe）断言：
   - `keys=v/` → 候选数 5，文本依次为上面五类
   - 再按 `1` → 候选为颜文字条目，且第 1 条等于 `kaomoji.tsv` 第一行文本
   - 再按 `1` → `commitString` 等于该文本
   - `keys=v` 单键 → 不进该模式（仍是拼音候选）
   - `Esc` 退出、`⌫` 删空退出
7. 文档 `docs/verification/b296.md` 写清状态机与数据来源、探针原始输出；真机确认项留给人

## 验收（硬指标，贴原始输出）

- 探针全过（贴 `total=… pass=… fail=0`）
- 原有探针不回归：`huixin-key-probe`、`huixin-session-probe`、`huixin-smartpunct-probe`、`huixin-money-probe` 贴 total/pass
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
