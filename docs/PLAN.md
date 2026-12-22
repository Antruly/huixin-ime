# 会心输入法 · 开发计划 v0.1

> **一句话**：候选顺序跟着「你这一刻想说的话」走，而不是跟着词库走。
> **中文名**：会心　**代号**：`huixin`　**仓库**：`huixin-ime`
> **Slogan**：把删掉的字，捡回来。

| 项 | 内容 |
|---|---|
| 目标平台 | Linux / Fcitx5（先本机 Ubuntu 26.10，再 Mint 22.3） |
| 语言 | C++20（fcitx5 5.1 的日志宏依赖 `std::source_location`） |
| 底座 | Fcitx5 `InputMethodEngineV2` + libime（拼音解码 / 语言模型） |
| 自研 | 会话状态、纠错信号挖掘、双轨排序、全局学习器、可回放事件日志 |
| 进度 | v0.1.0：M0 骨架完成（可编译、可打包、按键链路通） |
| 不在本期 | 云联想、大模型造句、皮肤商店、移动端 |

---

## 0. 结论先行

用本机 4 天、2652 次真实上屏的数据（详见 `DATA-ANALYSIS.md`）量出来，现用输入法（下称 **Q**）的问题不在「词库小」，也不在「功能少」，而在三件很具体的事：

1. **89.8% 首选，6.1% 二选** —— 提升空间只有 10 个点，且几乎全在「差一位」。
2. **6.5% 退格 + 0.6% 撤回** —— 每 14 次上屏就有一次要返工；其中 24% 是「打多了」、23% 是「改主意」。
3. **9 格候选里第 4 格以后 4 天只用过 8 次** —— 界面在给不存在的人设计。

所以会心只做三件事，把力气全压在这三件事上：

- **纠错前置化**：换位、多打、漏打、邻键，在解码层用确定性规则解决（占实测敲错的 58%），不占学习预算。
- **会话内即时重排**：把「刚删掉 / 刚改选」变成当前会话的排序证据，秒级生效、会话结束即散。
- **全局慢学习**：只吸收强信号，按会话去重、按熵门控、半衰期衰减、可逐条撤销。

**明确不做**：一开始就上大模型、云候选、皮肤、多端同步。这些 Q 已经有了，且不是痛點。

---

## 1. 现状诊断

### 1.1 Q 的长处（要借的）

| 能力 | 评价 | 会心怎么处理 |
|---|---|---|
| `hold_selections`：分次选词、整段上屏、退格撤回最后一次选择 | 方向正确，是「拆字拼装」的天然载体 | 直接作为会话模型的基础交互 |
| `input-log.jsonl`：记录敲的键、看到的 9 个候选、选了什么 | 极少见的产品自觉，本项目的数据基础 | 沿用字段设计并补 `ts_key[]` / `preedit` |
| 个人敲错表 `user-typos.tsv` | 真实错误语料 | 冷启动直接导入 |
| 辅码（`aux_code`）、拼音方案切换 | 面向进阶用户 | 二期再做，不阻塞主线 |
| 学习数据全本地、可删 | 隐私正确 | 沿用，并加「逐条撤销」 |

### 1.2 结构性缺口（从数据文件结构能看出来的）

| 缺口 | 证据 | 后果 |
|---|---|---|
| 学习是**全局计数**，没有时间与会话维度 | `learning/user.tsv` 只有「词 + 次数」，`user-typos.tsv` 只有「敲的 + 要的 + 次数」 | 昨天的一次误选会永久影响排序 |
| 纠错信号只用于**拼写纠正**，没有回流到排序 | 有 `retype` / `retract` 事件，但学习表里找不到对应字段 | 用户改选了一次，下次还是错 |
| 候选展示是**单轨** | 候选列表只有一种顺序 | 用户无法判断「这条是本会话学的还是词库的」 |
| 无「为什么排在这」的解释与撤销 | 无相关 UI | 学错了只能删整个学习文件 |
| 默认 9 格 | 实测第 4 格以后 0.3% | 视觉噪声 |
| 上下文只用于近邻文本 | 配置里 `context_memory_seconds` | 拆字拼装这类跨多次上屏的意图识别不了 |

### 1.3 原始设计稿里要改掉的两处

你给的初稿（`GreedyIME`）方向对，但有两处会在真机上翻车，本计划已修正：

1. **乘法打分**：`sessionScore = staticScore × (1+α…) × (1+β…)`。libime 的候选分是 log10 概率，量级 −20 到 0；`staticScore` 接近 0 时乘法会把所有加成抹平，且不同模型的分不可比。
   → 改成**对数域加法**：`S = s_base + w·B`，每一项归一化到 `[0,1]`，权重可直接解释。
2. **硬插第 2 位**：把「全局最优」固定放候选 1，会让候选列表每次跳动，且用户按 2 时选到的是「另一个人」。
   → 改成**置信度触发**：只有当会话最优与全局最优不同、且会话置信度超过阈值时，才在候选 1 显示「通用」项并打标记；否则单轨。

---

## 2. 名字：会心

### 2.1 为什么是它

- **典故**：「会心」出自《世说新语》「会心处不必在远」，以及人人都懂的「会心一笑」—— 不用解释，彼此就懂了。这正是输入法该有的关系：它不必问你，它自己明白。
- **拆字**：「会」= 汇聚，把退格、重选、撤回、拆字这些零散信号汇到一处；「心」= 意图。名字本身就是算法：**汇聚碎片，读出意图**。
- **言为心声**：名字取「心」，图标取「言」（《法言》「言，心声也」）。字是心的回声，输入法只是把回声接住。
- **好念好打**：两字四字母 `huixin`，中文语境下不会被误听成别的产品。
- 已做初步检索，未见同名输入法产品（正式公开发布前仍需做一次商标检索）。

### 2.2 备选与取舍

| 名字 | 含义 | 取舍 |
|---|---|---|
| **会心** | 心领神会 / 会心一笑 | ✅ 采用（用户定名） |
| 会意 | 六书之一，合义成字 | 字形语义都贴，但偏「造字法」，少一点人情 |
| 知言 | 《孟子》「我知言」 | 意境好，但「知言」在 AI 产品里已被用滥 |
| 拾言 | 把丢掉的字捡回来 | 意象极贴切，但谐音「失言」 |

### 2.3 品牌三句话

1. **它记得你改过什么。**（会话学习）
2. **它只学你有把握的改法。**（信号分级 + 熵门控）
3. **它随时能忘。**（单条撤销、一键清空、默认不出本机）

---

## 3. 产品设计

### 3.1 五条第一原则

1. **零打扰**：不弹窗、不提示「已学习」、不改你正在打的字。学习只影响下一次。
2. **可解释**：候选 0 若来自本会话，右侧一个 3px 的小圆点；悬停/长按可看「为什么」。
3. **可撤销**：`Ctrl+Shift+Z` 撤销最近一条学习；设置页可逐条删。
4. **本地闭环**：默认零网络。日志可选、可清、密码框永不记录。
5. **优雅降级**：拿不到 app_id / surroundingText 时功能照常，只是少了按应用记忆。

### 3.2 候选窗口

| 项 | 规格 | 依据 |
|---|---|---|
| 每页 | **5**（可配 3–9） | 第 4 位以后 0.3% |
| 布局 | 竖排 5 行；拼音行在顶部，按音节分隔 | 与 Q 一致，降低迁移成本 |
| 候选 0 标记 | 若来自会话学习：左侧 3px 竖条（仅 200ms 淡出） | 可解释但不吵 |
| 双轨 | 默认开（`DualTrack=True`）；开启后候选 0 = 本会话最优（●），候选 1 = 通用最优（○），仅当二者不同且 `conf_session > 0.25` | 避免硬插导致的跳动 |
| 长候选 | 4 字以上，与首选不同的字用次级色 | 快速校验 |
| 数字键 | 1–5 选词；6–9 保留给标点/符号候选 | |
| 翻页 | `[` `]`，第 2 页起候选数降到 5；开着中文标点时 `[` `]` 改出 `【` `】`，翻页用 `-` `=` 或 PageUp / PageDown | 长尾不该占主视野 |
| 用户短语 | 输入串与 `~/.config/huixin/phrases.txt` 的缩写完全相等时，命中内容置顶并标「短语」；不参与拼音打分与学习 | 邮箱、地址、工号不必逐字选 |
| 联想（可开关） | 默认关；一次上屏后按上文最后 1–2 个字查词对，最多 3 条下一词，标记 `↳` 拼在序号后（`1↳`），不加 preedit；刚上屏、上一次上屏与上下文本身的词不再推；数字键/点击接着上屏并最多链式两跳；字母、退格、Esc、空格、回车或失焦收起；只记日志不学习。词对来自 `learning/ngram.tsv` 与会话内上屏历史 | 一半的词能顺着上文猜 |
| 表情与符号 | 输入串以 `v` 开头且等于别名时出候选（`vweixiao` → 😊、`vsx` → ＋×÷），标「表情」或「符号」并置顶；`v` 单字母不触发；不参与拼音打分与学习；文件缺失时静默关闭 | 表情与特殊符号不离手 |
| 模糊音（可开关） | 三个开关默认全关：zh/ch/sh 与 z/c/s、n 与 l、en/eng in/ing an/ang；展开的写法合并候选，精确候选在前，模糊候选追加在后并标「模糊」，总量上限 ×1.5 | 南方口音少一次打错 |
| 双拼（可开关） | 默认关（`Shuangpin=none`）；可选小鹤、微软、智能 ABC。每个音节两键，还原后交给 libime 解码；解不出双拼的串整串回退全拼。preedit 默认显示原始键，`ShowFullPinyin` 打开后显示还原音节（`vsgo` → `zhongguo`）。简拼、纠错、模糊音、短语、`v` 前缀照常可用 | 重度用户打字量减半 |
| 中文标点（可开关） | 开关默认开：中文激活时 `,` `.` `?` `!` `;` `:` `(` `)` `[` `]` 输出全角 `，` `。` `？` `！` `；` `：` `（` `）` `【` `】`；Shift + 同键仍输出半角；缓冲非空时先上屏首选再出标点。开着标点时 `[` `]` 不再兼作翻页，改用 `-` `=` 与 PageUp / PageDown | 中文写作每天都在用 |
| 状态栏动作 | 9 个可点入口：设置、编辑短语、符号、表情、全角提示、软键盘提示、模糊音开关、打开数据目录、切换工具条。符号 `Ctrl+;`、表情 `Ctrl+.`，只在拼音缓冲为空时生效；切换工具条 `Ctrl+Alt+H`，缓冲非空也生效；全角/软键盘无公开切换接口，只登记提示，不改用户配置 | 能力要有入口，不必翻配置文件 |
| 悬浮工具条 | 独立进程 `huixin-panel`：无边框小条，设置/符号/表情/全半/键盘/短语/隐藏七个按钮；`Ctrl+Alt+H` 或重复启动呼出；引擎在 activate/deactivate 里经本地 socket 通知面板显隐（5.1.22 没有输入法变更信号）；位置与显隐记在 `~/.config/huixin/panel.conf` | 合成器客户端不能任意定位窗口，工具条必须独立进程 |

### 3.3 学习信号分级

| 信号 | 采集点 | 判定规则 | 强度 | 作用域 |
|---|---|---|---|---|
| 前缀截断 | Backspace 后 `keys` 为旧串前缀 | 打多了 | **噪声**（不学，改交互） | — |
| 退格重打 | `retype`：删除后 3s 内打出相似前缀并上屏 | 打错字 | 中 | 会话 |
| 换位/漏字 | 编辑距离 1 且 `sorted()` 相同或差 1 | 手滑 | 中 | 会话（并进全局敲错表） |
| 撤回重选 | 上屏后 ≤5s 删除该词并改选 | 选错词 | **强** | 会话 → 全局 |
| 拆字拼装 | 放弃的输入串的拼音 ≈ 随后连续上屏文本的拼音 | 词库缺词 | **强** | 会话 → 全局 |
| 整句删除 | 删除长度 > 8 字 | 改主意 | **丢弃** | — |
| 翻页未选 | 翻页 ≥2 次后 Esc/清空 | 匹配差 | 弱观察 | 会话（只调低，不学词） |
| 单键简拼重码后改选 | `keys` 长度 1–2 且撤回 | 歧义 | 强（带上下文） | 会话 |

> 设计要点：**「删」本身不是信号，「删完重打」才是**。实测 24% 的退格只是打多了，把它们当纠错会直接污染模型。

### 3.4 会话的定义

```
session := (app_id, InputContext*, 空闲 < 5min)
```

依据：实测相邻上屏间隔中位 2s、p90 10s，按 30s 切会得到 159 段（每段 16.7 次），太碎；5 分钟能覆盖「想一句话、查一下、回来接着打」。

会话结束（超时 / 失焦 / 切应用 / 进程退出）时：
- 会话权重整体丢弃；
- 只把**通过门控**的强信号写入全局缓冲区（异步、批量）。

### 3.5 拆字拼装识别（`waijian → 外检`）

```
维护 run = 当前"连续上屏段"（相邻 commit 间隔 < 3s，且中间无 Esc/换行）
维护 abandoned = 最近一次"退格到空且未上屏"的输入 {keys, pinyin, ts, run_id}

on commit(text):
    run.append(text)
    for a in abandoned where now - a.ts < 20s and a.run_id == run.id:
        if sim(pinyin(run.text), a.pinyin) >= 0.85:
            emit SPLIT_ASSEMBLY(pattern=a.keys, target=run.text, conf=sim)
            # 例：waijian ≈ wai'jian(外检) → 记 waijian → 外检
on buffer_cleared_without_commit():
    abandoned.push({keys, pinyin, ts, run_id})
```

- `sim` 用「音节序列的最长公共子序列 / 较长者长度」；简拼再算一次首字母匹配（`wj` → 外检）。
- 置信度：全拼完全相等 0.95；只首字母相等 0.6；介于之间线性。
- 安全阀：一次 `run` 最多产出一条拼装事件，且目标长度 ≥ 2。

### 3.6 冷启动

首次启动向导提供「从现用输入法迁移」：

| 数据 | 用途 | 规模（实测） |
|---|---|---|
| `user.tsv` | 个人词频 | 907 词 |
| `user-typos.tsv` | 敲错表（直接进解码层） | 36 对 |
| `user-ngram.tsv` | 二元上下文 | 3881 条 |
| `user-words.tsv` | 自造词 | 21 条 |

导入后进入 **30 分钟观察期**：只记录不学习，避免把 Q 的偏差原样继承。

---

## 4. 技术架构

### 4.1 选型

| 方案 | 优点 | 缺点 | 结论 |
|---|---|---|---|
| libpinyin（初稿方案） | 成熟、词库大 | API 偏 GObject、与 Fcitx5 集成要自己写一层、维护低频 | ❌ |
| **libime**（Fcitx5 自带） | 与 Fcitx5 同源；`PinyinContext` 直接给候选；`LanguageModelBase` 可注入；自带 Qwerty 纠错档 | 文档少，得读头文件 | ✅ |
| Rime + Lua | 生态强、可热改 | 引擎重、Lua 层做排序性能不够、与 C++ 后端风格不符 | ❌（只借鉴分层思想） |
| 全自研解码 | 完全可控 | 词库/语言模型是十年工程量 | ❌ |

**结论**：Fcitx5 插件 + libime 解码，项目自己只做「状态、信号、排序、学习」。

已核对本机可用的真实接口（`libfcitx5core-dev` 5.1.22、`libimecore-dev` / `libimepinyin-dev` 1.1.15）：

- `fcitx::InputMethodEngineV2::keyEvent(const InputMethodEntry&, KeyEvent&)`
- `fcitx::FactoryFor<T>` + `InputContextManager::registerProperty()` + `InputContext::propertyFor()`
- `libime::PinyinContext : InputBuffer`，`candidates()` 返回 `std::vector<SentenceResult>`，`select()` / `selected()` / `preedit()`
- `libime::PinyinDecoder : Decoder`，`decode(Lattice&, SegmentGraph&, nbest, beam, maxDistance, model)`
- `libime::PinyinLatticeNode::isCorrection()` / `anyCorrectionOnPath()` ← **候选来源标签的现成来源**
- `libime::PinyinCorrectionProfile(BuiltinPinyinCorrectionProfile::Qwerty)`
- `libime::LanguageModelBase`（纯虚 `score(state, word, out)`）← **注入会话/全局权重的唯一正确位置**
- `libime::UserLanguageModel` + `libime::HistoryBigram`（`addWithCode` / `scoreWithCode`）
- `fcitx::CapabilityFlag::Password`（密码框跳过记录）

### 4.2 模块

```
fcitx5 addon: huixin.so
├── HuixinEngine            // InputMethodEngineV2：按键分发、候选上屏、UI
├── HuixinState             // InputContextProperty：会话状态（按键、退格、上屏段、证据）
├── PinyinCore             // 包 libime：PinyinContext + PinyinDecoder + CorrectionProfile
├── HuixinLanguageModel     // LanguageModelBase 包装：base LM + 全局权重（影响解码，不只是重排）
├── SessionRanker          // 候选级重排：来源 / 会话 / 上下文
├── CorrectionMiner        // 原始事件 → CorrectionEvent（分级、去噪）
├── GlobalLearner          // 缓冲、跨会话计数、熵门控、衰减、持久化
├── EventLog               // 异步写 JSONL（可关、可轮转、密码框跳过）
└── Replay                 // 独立可执行：huixin-replay（离线评测，不依赖 GUI）
```

### 4.3 打分

**基础分**来自 libime 解码（log10 概率）。分两级作用：

```
第一级（解码内，影响能否进入候选）：
    score_path = Σ LM(word_i | state) + Σ learned_bonus(pattern_i → word_i)
                 ↑ HuixinLanguageModel 在 score() 里加，单位与 LM 相同（log10）

第二级（候选列表重排，影响顺序）：
    S(c) = s_norm(c) + w_src·B_src(c) + w_sess·B_sess(c) + w_ctx·B_ctx(c) + w_pen·B_pen(c)
```

| 项 | 定义 | 默认权重 |
|---|---|---|
| `s_norm` | 候选在基础列表中的名次归一化 `(N-1-i)/(N-1)`，稳妥且与量纲无关 | 1.00 |
| `B_src` | 本会话该类来源（全拼/简拼/纠错/整句）被选中的占比 | 0.20 |
| `B_sess` | 会话证据饱和值 `1 - exp(-λ·w_ev)`，`w_ev` 见下 | 0.60 |
| `B_ctx` | 与已上屏文本的二元匹配（`BigramModel::score` 归一化到 [0,1]；表里没有搭配取 0，不加不减） | 1.70（b17 按算例推导，见 `docs/verification/b17.md` §1.1） |
| `B_pen` | 本会话内被撤回/否定的候选，取负 | −0.50 |

**会话证据衰减**

```
w_ev(c, t) = Σ_i exp(-(t - t_i)/τ),   τ = 180s
```

同一次误选在 3 分钟后只剩 37% 的权重 —— 用户改主意了，模型不会记仇。

**全局学习**

```
n_eff(pattern, target) = Σ_sessions min(1, count_in_session)     # 每会话最多计 1，防刷
conf(pattern)          = 1 / (1 + H(targets | pattern))          # 熵门控：歧义大的串不学
Δ(pattern, target)     = η · conf · (1 - w/w_max)                # 饱和，永不越界
w(pattern, target)    *= 0.5 ^ (Δdays / 30)                      # 半衰期 30 天
```

| 参数 | 值 | 理由 |
|---|---|---|
| 强信号阈值 | `n_eff ≥ 3` 且跨 ≥ 2 会话 | 一次改选是偶然，三次是习惯 |
| 弱信号阈值 | `n_eff ≥ 8` 且跨 ≥ 3 会话 | 更保守 |
| `η_strong` | +0.30 log10 | ≈ 概率 ×2 |
| `η_weak` | +0.08 log10 | 只做微调 |
| `w_max` | 1.0 log10 | 再确定的习惯也不能压过语言模型 |
| 条目上限 | 2000 | 超出按 `last_seen` LRU 淘汰 |
| 单条撤销 | 直接删条目 | |

**为什么要有熵门控**：实测 `de` 被上屏 124 次、`shi` 32 次 —— 这类超高频、超歧义的串，「学过」等于噪声。只有 `waijian → 外检` 这种低熵映射才值得写进全局。

### 4.4 存储

```
~/.local/share/huixin/
├── learning/
│   ├── weights.tsv        # pattern \t target \t w \t n_eff \t sessions \t first \t last \t source
│   ├── typos.tsv          # 个人敲错表（导入 + 自动积累）
│   └── words.tsv          # 自造词
├── logs/
│   └── events-20261207.jsonl
└── state/
    └── stats.tsv          # 与 Q 的 usage-hourly 对齐，便于横向比较
```

用户短语另放配置目录，与学习数据分开：

```
~/.config/huixin/phrases.txt   # 缩写<TAB>内容，一行一条
```

`weights.tsv` 一行示例：

```
waijian	外检	0.31	3	2	2026-12-07T01:12:03	2026-12-07T02:20:11	split
```

### 4.5 事件日志（对齐 Q，便于回放）

```json
{"t":"2026-12-07T02:22:21+08:00","event":"commit","id":830,"app":"editor.desktop",
 "keys":"tubiao","pinyin":"tu'biao","ts_key":[120,231,318,402,455,510],
 "preedit":"tu'biao","text":"图标","index":0,
 "top":["图标","图表","📈","📉","土表","图表显示","图标设计","秃笔","图"],
 "source":"word","corrected":false,"ms":1314,"cap":"surrounding"}
```

新增字段：`ts_key[]`（逐键毫秒）、`preedit`、`cap`（客户端能力位）。这三项填掉数据分析里「回答不了的问题」。

---

## 5. 工程计划

> 每个里程碑都必须有**可执行验收**，不接受「应该可以」。

### M0 骨架（0.5 天）

- CMake + fcitx5 addon 注册（`huixin.conf` / `huixin-addon.conf.in`）
- `keyEvent` 打印按键、`activate/deactivate/reset`

**验收**：`fcitx5 -rd` 后输入法列表出现「会心」；`fcitx5-diagnose` 无 error；`journalctl --user -u fcitx5 | grep huixin` 有按键行。

### M1 引擎接线（1 天）

- 接 libime：`PinyinDictionary` + `LanguageModel` + `PinyinContext`
- 候选渲染（`CommonCandidateList`）、数字键/空格上屏、退格、拼音行

**验收**：`nihao` → 「你好」上屏；`zhongguo` → 「中国」；连续输入 20 个词无崩溃。

### M2 事件采集 + 回放器（1.5 天）

- `EventLog` 异步写盘（后台线程 + 环形缓冲，keyEvent 内零阻塞）
- `huixin-replay`：读 JSONL，重放 `keys`，输出 `top1 / top3 / MRR / 平均名次`

**验收**：对本机 3302 条日志重放，得到基线（Q 的 89.8%）与自己的数值；耗时 < 60s。

### M3 纠错层（2 天）

- `PinyinCorrectionProfile(Qwerty)` + 自加「相邻字母换位」变体
- 导入 `user-typos.tsv`
- 来源标签：`PinyinLatticeNode::isCorrection()` / `anyCorrectionOnPath()`

**验收**：`dogn→dong`、`hau→hua`、`tjai→tai`、`qun→quan`、`zhen→zheng`、`zjei→zhei` 六例全部首选命中；`de`/`shi` 等两键简拼的候选集合与基线一致（不回归）。

### M4 会话学习（2 天）

- `HuixinState` + `SessionRanker`（`B_src` / `B_sess` / `B_pen`）
- 拆字拼装识别
- 会话超时（5 min）与清理

**验收**：
- 用例 1：`shijie` 退格 → 重打选「时节」→ 再打 `shijie`，「时节」在候选 0；
- 用例 2：`waijian` 放弃 → `wai` 选「外」→ `jian` 选「检」→ 再打 `waijian`/`wj`，「外检」在候选 0；
- 用例 3：整句删除 12 字后，学习表零新增。

### M5 全局学习（2 天）

- 缓冲、跨会话去重、熵门控、半衰期、上限、单条撤销 API
- 写盘时机：会话结束 / 每 50 次上屏 / 退出

**验收**：单测覆盖阈值与衰减；构造 3 会话 × 每次 1 条强信号后权重生效；重启 fcitx5 仍在；`weights.tsv` 不超过上限。

### M6 双轨展示 + 设置（1.5 天）

- 候选 0 徽标 / 双轨模式 / 学习面板（fcitx5 config gui）
- 配置项：页大小、双轨开关、学习开关、日志开关、清空

**验收**：设置项即时生效；清空后 `weights.tsv` 为空；双轨开关切换无候选闪烁。

### M7 打包与图标（1 天）

- deb 包（`checkinstall` / `cpack`），图标 16/22/24/48/128/256
- 输入法图标名 `huixin`，安装到 `hicolor`

**验收**：干净环境 `dpkg -i` 后可选用；`fcitx5-configtool` 显示图标不空白。

### M8 达标（1 天）

- 回放对比基线；真机试用 3 天；修回归

**验收目标**：

| 指标 | 基线（Q） | 目标 |
|---|---|---|
| top1 | 89.8% | **≥ 92%** |
| top3 | 98.2% | ≥ 99% |
| 退格率 | 6.5% | **≤ 5%** |
| 撤回率 | 0.6% | ≤ 0.3% |
| 重排 p99 | — | ≤ 8 ms |
| 首次出候选 | — | ≤ 25 ms |

---

## 6. 评测

### 6.1 离线回放（本项目的硬指标）

`huixin-replay` 的三条命令：

```bash
# 1) 复现基线：只用词库，不加任何学习
huixin-replay --log ~/.local/share/qingjian/records/input-log.jsonl --mode base

# 2) 打开会话学习（按原日志时间戳推进，模拟真实会话边界）
huixin-replay --log ... --mode session --tau 180

# 3) 打开全局学习（跨"虚拟天"累积，报告学习曲线）
huixin-replay --log ... --mode full --report learning-curve.tsv
```

输出（样例行，数字随日志增长）：

```
commits=2727  top1=0.799  top3=0.950  mrr=0.876  avg_rank=0.496  miss=104
events=2831  top1_all=0.769  top3_all=0.916  mrr_all=0.843
avg_rank_located=0.496
retype=189    retract=17
```

> 注意：这是**离线重排**评测，只能说明「同样的候选集，排序对不对」，不能替代真机延迟与体感。真机指标见 6.3。

口径有两套，分母不同：

- **老口径**（`commits=` 行）：分母只含「目标候选定位得到」的事件，miss 不进分母。
  `top1`、`top3`、`mrr`、`avg_rank` 都按 `commits` 求。拿它和候选表外仍打得出的
  历史数字对账时用它。
- **新口径**（`events=` 行）：分母是候选通道的全部事件，`events = commits + miss`，
  miss 在 `mrr_all` 里记 0。`top1_all`、`top3_all`、`mrr_all` 按 `events` 求；
  `avg_rank_located` 仍只对定位到的条数求，与老口径的 `avg_rank` 同值。
  救回一条原本打不出的事件时，分子不变、分母本来就含它，新口径不会因此掉点。

两套都报，是因为它们回答两个问题：老口径看「给得出来的候选排得对不对」，
新口径看「全部输入里有多少能一次落到前 1 / 前 3」。新口径的达标线见
`.github/issues/M9.md` 与 issue #53；`--by-keys` 的每个桶同样同时给两套
（`commits= top1=` 与 `events= top1_all=`），三个桶的 `events` 之和等于总数。
`--report` 的 TSV 末尾四列 `events / top1_all / top3_all / mrr_all` 是逐行贡献，
列求和等于统计行里的总数。

### 6.2 回归集

从 3302 条里抽 300 条做固定回归集（覆盖：单字/二字/三字、简拼、纠错、拆字、理由撤回），提交到 `tests/replay/cases.tsv`，CI 里跑。

### 6.3 真机验收（3 天试用）

每天收工导出 `stats.tsv`，对比 Q 同期：

| 指标 | 采集方式 |
|---|---|
| 首选率 | commit 事件 index==0 占比 |
| 退格率 | retype 事件 / commit |
| 撤回率 | retract / commit |
| 键数/百字 | 总 keys / 汉字数 × 100 |
| p99 延迟 | keyEvent 内计时打点（debug 模式） |

---

## 7. 风险

| 风险 | 影响 | 对策 |
|---|---|---|
| libime 给的是「整句候选」，不是传统词候选 | 重排粒度与 Q 不同，体感差异 | M1 先验证；必要时用 `PinyinDecoder::decode` 自己取 lattice 的 n-best |
| `UserLanguageModel` 存盘格式私有 | 不能直接塞我们的权重 | 自有权重独立 TSV，只通过 `LanguageModelBase` 注入 |
| Wayland 下 `surroundingText` 不稳 | 撤回检测失效 | 三级降级：surrounding diff → 上屏后 5s 内 delete 事件 → 放弃该信号（只做会话内统计） |
| 学习污染 | 越用越差 | 熵门控 + 每会话计 1 次 + 上限 + 单条撤销 + 30 天半衰期 |
| 性能 | 卡键 | 候选重排同步（预算 8ms），日志异步；`-DHUIXIN_PROFILE` 打点 |
| 与 Q 共存 | 用户切错输入法 | 独立 addon 名 `huixin`，互不影响；提供迁移向导 |

---

## 8. 附录

### A. 配置草案（`huixin.conf`）

```ini
[Behavior]
PageSize=5
DualTrack=True
ShowSessionBadge=True
CommitKey=space
Shuangpin=none
ShowFullPinyin=False

[Session]
IdleMinutes=5
TauSeconds=180
SessionBoost=0.60
ContextWeight=0.35
RetractPenalty=-0.50

[Learning]
SessionLearning=True
GlobalLearning=True
StrongThreshold=3
WeakThreshold=8
EtaStrong=0.30
EtaWeak=0.08
HalfLifeDays=30
MaxEntries=2000
GreedyDecayMode=chars
GreedyDecayTime=3600
GreedyDecayChars=1000

[Privacy]
InputLog=False
LogDir=~/.local/share/huixin/logs
SkipPasswordFields=True
```

### B. 目录结构

```
huixin-ime/
├── CMakeLists.txt
├── src/
│   ├── huixin.cpp/.h            # Addon 注册、Engine
│   ├── state.{h,cpp}           # InputContextProperty
│   ├── pinyin_core.{h,cpp}     # libime 桥
│   ├── lm.{h,cpp}              # HuixinLanguageModel
│   ├── ranker.{h,cpp}
│   ├── miner.{h,cpp}           # 信号挖掘
│   ├── learner.{h,cpp}
│   ├── log.{h,cpp}
│   └── config.{h,cpp}
├── tools/
│   ├── analyze_input_log.py
│   └── replay.cpp
├── data/huixin.conf.in, huixin-addon.conf.in
├── assets/icons/
├── tests/
└── docs/
```

### C. 编码任务提示词（M0–M2）

> 按项目约定：代码由编码代理执行，审查任务只做验收。

```
仓库：~/dev/huixin-ime（C++17 / CMake / fcitx5 5.1.22 / libime 1.1.15）

任务：完成 M0–M2，即"能打字、能记录、能回放"。
1. 搭 fcitx5 addon 骨架：addon 名 huixin，InputMethodEntry 图标 huixin，Label「心」，
   引擎继承 fcitx::InputMethodEngineV2，实现 keyEvent/activate/deactivate/reset。
2. 接 libime：PinyinDictionary + LanguageModel + PinyinContext，
   候选用 fcitx::CommonCandidateList 渲染，空格/数字上屏，退格回退，Esc 清空。
3. 事件日志：commit / retype / retract / passthrough 四类，字段见 docs/PLAN.md §4.5，
   异步写 ~/.local/share/huixin/logs/events-YYYYMMDD.jsonl；
   fcitx::CapabilityFlag::Password 时完全不记录。
4. tools/replay.cpp 编译成 huixin-replay，能读 docs 里给的 JSONL 样例，
   按 keys 重放并输出 top1/top3/MRR/平均名次。

约束：
- 不改 libime 源码；所有权重/状态都在本项目内。
- keyEvent 内不做文件 IO，不做动态内存大分配。
- 所有新增行为都要有一条对应的单元测试或回放用例。
- 提交信息用中文，署名 zhuweiye <61441059+Antruly@users.noreply.github.com>，
  不要出现任何工具名。

验收命令：
  cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j
  ./build/huixin-replay --log tests/replay/sample.jsonl
  fcitx5 -rd && fcitx5-diagnose | grep -i huixin
```

### D. 术语

| 术语 | 含义 |
|---|---|
| 会话（session） | 同一 app + InputContext + 5 分钟空闲内的输入段 |
| 强信号 | 撤回重选、拆字拼装 —— 有明确"错→对"配对的证据 |
| 弱信号 | 短词删除、首候选英文被删 —— 只能统计，不能立刻改权重 |
| 熵门控 | 按「该输入串的目标分布有多散」决定学不学 |
| 双轨 | 候选 0 会话最优 / 候选 1 通用最优并排显示 |
