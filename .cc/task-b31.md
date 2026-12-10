你在仓库 ~/dev/huixin-ime 里工作。先读 `src/huixin.cpp` 里标点分支与 `appendContextTail` 的所有调用点、`src/punctuation.{h,cpp}` 的 `scenario`/`codeLine`/`hasLine` 逻辑、以及 b26 引入的「还原只生效一次」状态。

# 任务：B31 数字小数点仍然失效，且一旦变成「。」就永久粘住（0.2.11 实测）

## 用户实测（装的是 0.2.11）

1. 打 `11.2424` → 上屏是「11。2424」：数字后面的 `.` 仍然是全角句号。
2. 一旦某次变成「。」，**之后所有数字后的 `.` 一直都是「。」**，改不回来。

## 定位方向（按这个顺序查，别猜）

1. **数字没进上下文尾巴**：数字键在「组句为空」时走放行路径，检查这条路径上是否调用 `appendContextTail`；若只在 `selectable` 分支里记，那么打 `11` 时尾巴是空的，`. ` 判定自然拿不到数字
2. **判定读的字段不对**：数字判定要读「光标前一个字符」，不能读「上屏中文末字」；`surroundingText` 可用时优先用它取光标前 1–2 字符
3. **b26 的「一次性还原」状态没复位**：`stickyOnce` 之类的标记在第一次置位后没有被消费（应为「用一次即清」），导致永久全角；改成显式 `consume()`，用完立刻清零
4. 检查 b26 的「连续两次升级为会话级」计数是否被误触发（同一场景连续两次，实际可能把一次击键算成两次）

## 要做的

1. 数字后 `.` 出半角小数点；`11.2424` 必须原样上屏
2. `1,` `2:` `3;` 同理半角
3. 「一次性还原」严格一次性：`bs1` 之后下一次击键消费掉，再下一次回到半角；连删两次才升级为会话级，且只对本场景
4. 中文上下文（前面是汉字/中文标点）仍然出「。」

## 验收（硬指标）

`huixin-smartpunct-probe` 必须包含，逐条打印原始输出：
- `dec: keys=11.2424 out=11.2424 ok=1`
- `dec2: keys=3.14 out=3.14 ok=1`
- `dec3: keys=1. out=1. ok=1`
- `oneshot1: prev=1 bs=1 key=. out=。 ok=1`
- `oneshot2: prev=1 bs=1 key=. out=。 next_keys=1. out=1. ok=1`（一次性，不许粘）
- `oneshot3: same_scene_twice=1 keep_fullwidth=1 ok=1`
- `cjk: prev=中文 key=. out=。 ok=1`
- `total=<n> pass=<n> fail=<n>`

另需：punct 75/75、paging 8/8、session 35/35、config 15/15 不回归；replay full top1 ≥ 0.796、holdout ≥ 0.881 不回归；check-deb ≥ 30/30；`docs/verification/b31.md` 贴原始输出。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO
- `VERSION` 第三位 +1
