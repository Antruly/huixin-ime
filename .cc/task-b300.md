你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/global_learner.{h,cpp}`（三层权重：context / app / global 的存储与接口、Delete 降权、边际递减参数）、`src/core/session_rank.*`、`src/core/pinyin_core.{h,cpp}`（简拼学习表：`loadLearnedAbbrev()` 从 `learning/weights.tsv` 派生，无独立文件）、`~/.local/share/huixin/learning/` 目录下的数据文件（weights.tsv / app-weights.tsv / undo.tsv，先列清单看格式）、`tools/learn_report.cpp`、`tools/settings.cpp`（`huixin-settings`）、以及 B299 新增的 `tools/settings_ui/`（设置中心窗口）。

# 任务：B300 设置中心「学习可视化」页——权重/应用/贪心强度/退格频次/简拼管理，全部可调可初始化

## 用户原话

> 「然后再加一个数据可视化查看，目前学习的权重情况等，还有各个应用的情况，还有贪心算法强度等，都可以微调这些，然后再加，退格频次高的统计，支持手动调整权重等，各个应用的权重也可以调整，或是初始化，删除等，全局的也支持初始化删除等，把这些后台参数都可以做进去可视化，然后这个 ui 样式还有做好看一些，对了还有简拼管理，因为又简拼学习的权重，支持管理，手动添加等」

## 要做的（在 `huixin-settings-ui` 里新增一页「学习」）

1. **总览**：卡片显示 —— 学习总条数、上下文/应用/全局三层各自条数、总退格次数、常用应用 Top5；数据从 `~/.local/share/huixin/learning/` 现有文件解析（不要新造存储，先读后写同一格式）
2. **权重表**：可搜索/排序的表格列 `词 | 拼音/简拼 | context 权重 | app 权重 | global 权重 | 次数 n | 最近时间`；支持：
   - **手动调整**（点某格改权重，写回）
   - **删除单条**（三层的都删）
   - **按应用筛选**（下拉选 app，只显示该 app 的 app 权重）
3. **应用维度**：按 app 分组的卡片/列表（终端、浏览器、编辑器…），显示该 app 的词条数与累计退格；支持 **调整该 app 的整体权重系数**（乘数，写入配置或学习文件，慎改需确认框）、**初始化该 app**（清空）、**删除该 app 桶**
4. **全局**：**初始化全局学习**（二次确认，清空 global 层与上下文层；保留 app 层？写清口径）、**删除指定词条的全局权重**
5. **贪心强度**：滑条/数字框调 `SessionRanker::kContextWeight`（`src/core/session_rank.h` 现值 1.70，改成可配；落到 `~/.config/fcitx5/conf/huixin.conf` 新键 `ContextWeight=N`，插件读它；默认值 = 现值），旁边显示当前值；「恢复默认」按钮
6. **退格频次统计**：按词的「退格/纠正次数 Top 20」柱状或条形图（纯 QWidget 自绘或 QPainter，别引新依赖），点一行可对该词权重 `Delete` 一次或 **置零**
7. **简拼管理**：列出简拼学习表（键 → 词形 → 权重，来源是 `learning/weights.tsv` 按 `loadLearnedAbbrev()` 的派生规则）；支持 **手动添加**（键/词/权重 三栏表单）、**删除单条**、**清空整表**；写回 `weights.tsv` 原格式（保留文件头与其它行），写盘后调 `huixin-settings reload`（自检里不执行，真机生效待人工）
8. UI 风格：与纸墨主题一致（底 `#F4EEE2`、字 `#1C2430`、强调 `#C9492F`、卡片白 `#FFFDF8` 圆角 8px），表格斑马纹淡色，按钮圆角；窗口 900×640 可缩放
9. 探针：`huixin-settings-ui --selftest` 覆盖「学习页构造 + 读权重表行数 > 0 + 改一条权重落盘读回一致 + 删除一条后行数 -1 + 贪心系数写配置读回」。

## 验收（硬指标，贴原始输出）

- `huixin-settings-ui --selftest`（headless `QT_QPA_PLATFORM=offscreen` 也过）贴 `total=… pass=…`
- 落盘证据：贴改权重前后各一行文件内容；删除后行数对比
- 贪心系数：贴 `config` 里 `ContextWeight=` 两行（改前/改后），并有一条探针断言该常量被配置覆盖（读 `session_rank` 输出或探针打印 `context_weight=…`）
- 简拼表：贴手动添加后新行 + 删除后 `grep -c` 为 0
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `docs/verification/b300.md` 各页说明 + 真机确认项留给人工

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
- 涉及清零/删除的按钮一律有确认框（探针里模拟确认即可）
