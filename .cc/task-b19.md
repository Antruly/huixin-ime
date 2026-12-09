你在仓库 ~/dev/huixin-ime 里工作。先读 `src/session_rank.cpp`、`src/global_learner.cpp`、`src/pinyin_core.cpp`。

# 任务：B19 整串组装学习 + 多词上下文（长者优先）

## 用户实测

1. 打 `wzdl`，先出「我找到了」；他不选，继续打，最后**按 3 再按 1 分两次**选出「我知道了」。下次再打 `wzdl`，第一条应该直接是「我知道了」。
2. `一次吧`：打完「一次」再打 `ba`，应该先给「吧」不给「把」；`再来一次吧` 这种更长的上文要压过只靠「一次」的匹配。

## A. 整串组装进权重

- 同一次输入（同一 keys，未重新起串）分多次选词、拼出完整文本 → 记 `(keys → 完整文本)` 为**强信号**，权重等同 retype
- 下次同 keys：该文本进前 2；同会话内被纠过则直接第 1
- 只记最终结果，不记中间步骤；用现有 run / composing 生命周期判断，不新造状态机

## B. 上下文自适应长度、长者优先

- 取上文末尾 1–4 个**词**做键，逐级查表
- 4 词命中 > 3 > 2 > 1；同长度再比条件概率
- 只认连着的词：中间有 `，。？！、；：` 或跨句即断链，只取断点之后
- 表里查不到就降一级，最后回语言模型原序；上下文只影响排序，不造候选
- 字级兜底：词级 ngram 缺失时按「上文末字 + 候选首字」加权

## 验收

- 新增 `huixin-assemble-probe`：
  - `assemble: keys=wzdl parts=2 result=我知道了 learned=<1|0>`，重放同 keys `first=我知道了`
  - `charctx: prev=一次 keys=ba first=吧 ok=<0|1>`
  - `longctx: prev=再来 一次 keys=ba first=吧 ok=<0|1>`（长匹配压过短匹配）
  - `nocontam: prev=<无上文> keys=ba first=<词>`（不污染）
  - `total=<n> pass=<n> fail=<n>`
- `huixin-replay` full top1 ≥ 0.968、holdout ≥ 0.881
- `check-deb` ≥ 29/29
- `docs/verification/b19.md` 贴原始输出
- 真机用例：`wzdl` 选 3 → 再选 1 得「我知道了」→ 重开应用 → 打 `wzdl` 第一条即「我知道了」

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO
- `VERSION` 第三位 +1
