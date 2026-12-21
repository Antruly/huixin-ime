你在仓库 ~/dev/huixin-ime 里工作。先读 `src/core/correction.{h,cpp}`（现有纠错档：libime Qwerty 敲错表 37 条、模糊音 fuzzy_*）、`src/core/fuzzy.*`、`src/fcitx5/huixin.cpp` 里纠错候选如何加进去（`correction=true` 候选），以及 `tools/fuzzy_probe.cpp`、`tools/probe.cpp --keys` 打印 `correction=`/`rule=` 的路径。

# 任务：B322 纠错补「相邻字母颠倒」（jaing → jiang）这一类模糊识别

## 用户原话

> 「jaing 老是打错 应该是 jiang，能不能模糊音识别」

## 要做的

1. 在纠错通道里加一类 **相邻换位（transposition）**：把输入串中任意相邻两字母对调后若能得到合法拼音切分/候选，则给出纠错候选，例如
   - `jaing` → `jiang`（ja↔ai? 实际是 `ai`→`ia` 换位：j-a-i-n-g → j-i-a-n-g）
   - `zhnogguo` → `zhongguo`
   - `nidao`?（不换也行）主要覆盖双字母韵母（ai/ia、ou/uo、en/ne、an/na、in/ni、ie/ei、ui/iu、ao/oa、eng/neg 等）与声母（zh/ch/sh）内的换位
2. 实现方式二选一（写清理由）：
   - 把常见换位规则加进现有敲错表（`qwerty` 敲错表数据），或
   - 在 `correction` 里对 keys 生成「相邻换位后的 keys」候选（每串最多试 N 次换位，只在原串无候选/候选少时启用，性能门限：不得让 keyEvent 里做大分配，≤ 8 次尝试）
3. **排序**：纠错候选标记 `correction=true`，排在正常候选之后（或按现有纠错规则），**不得抢掉原本正确的首条**——只有原串解不出/解得很差时才顶到前面
4. 不要误伤：`shi'jian`、`jian`、`xi'an` 这些正常输入不受影响；`jaing` 出候选「江/将/讲/奖…」首条合理（以「讲/将」为常见，不强行指定，要求可行且探针记录首条）
5. 简拼/全拼同路径：`jng`? 不处理（仅相邻换位）
6. 探针：`huixin-fuzzy-probe` 或 `huixin-probe --keys jaing` 断言
   - `jaing` → 候选含 `jiang` 对应词，且 `correction=true` 或 `rule=transpose`，首条合理
   - `zhnogguo`（若支持）→ `zhongguo`
   - `jian` 不受影响（原样）
   - 性能：112 条 keys 循环跑一遍记录 p95/p99 不劣化（贴数字）
7. 文档 `docs/verification/b322.md`

## 验收（硬指标，贴原始输出）

- 探针贴 total/pass 与 `huixin-probe --keys jaing` 的前几行原始输出
- 原 fuzzy/smartpunct/key/session 探针全不回归
- `./scripts/build.sh`、`check-deb`、`check-cli-selftest` 全过
- `VERSION` 第三位 +1

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR；提交只加本单文件
- 文档不出现工具名与家目录绝对路径
