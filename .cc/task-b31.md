你在仓库 ~/dev/huixin-ime 里工作。先读 `src/huixin.cpp` 的标点分支与 `appendContextTail` 的调用点、`src/punctuation.{h,cpp}` 的 `punctuationScenario`/`codeLine`/`hasLine`，以及 b26 引入的「还原只生效一次」状态（`RestoreMark`/`takeRestoreLevel`）。

# 任务：B31 数字小数点仍然失效，且一旦变成「。」就永久粘住（0.2.11 实测）

## 用户实测（装的是 0.2.11）

1. 打 `11.2424` → 上屏是「11。2424」：数字后面的 `.` 仍是全角句号。
2. 一旦某次变成「。」，**之后所有数字后的 `.` 一直是「。」**，改不回来。

## 定位方向（按这个顺序查，别猜）

1. **先量尾巴，别假设没记**：数字放行路径已经有两处 `appendContextTail`（`selectionIndex` 分支里不可选的那条，和末尾 passthrough 那条）。先在 `huixin-key-probe` 里逐键打印 `state->contextTail`，看 `1` `1` 之后尾巴到底是 `11`、还是一位、还是空。
2. **判定读的字段**：`punctuationScenario()` 只认 `previous` 的**末字符**是 ASCII 数字。尾巴里若混进空格、全角数字、或别的字符，`digit:` 分支不发声，直接落回全角。`surroundingText` 可用时优先用它取光标前 1–2 字符。
3. **一次性状态没被消费**：`takeRestoreLevel()` 取走即清才对。若 `restoreMarks` 里的档位置位后没清，或场景名与按键时算出来的不一致（`digit:.` vs `digit:。`），就会永久全角。查 `notePunctuationDelete()` 记的 scenario 和判定时用的 scenario 是否同一份。
4. **升级计数被误触发**：b26 的「连续两次删除升级为会话级」可能把一次击键算成两次。会话级只应对**同一场景**生效，且起串/上屏后复位。

## 要做的（只做这一件，不许顺带改别的模块）

1. 数字后 `.` 出半角小数点，`11.2424` 原样上屏。
2. `1,` `2:` `3;` 同理半角。
3. 「一次性还原」严格一次性：退格删掉刚上屏的半角标点后，下一次按键给全角，再下一次回到半角；连删两次才升级为会话级，且只对本场景。
4. 中文上下文（前面是汉字/中文标点）仍然出「。」

## 验收（硬指标，逐条贴原始输出）

### A. 引擎级序列（扩展 `huixin-key-probe`，走真实按键路径，不许只测打分函数）

- `PASS punct seq decimal ... cumulative=11.2424`：逐键 `1,1,.,2,4,2,4`，断言累计 `commitString` 等于 `11.2424`。
- `PASS punct seq cjk-digit ... out=.`：先 commit `价格3`，再按 `.`，断言上屏 `.`。**必须带汉字前缀**——整行 ASCII 判定会先把纯 ASCII 兜成半角，纯数字断言在主线上也可能「假绿」。
- `PASS punct seq cjk ... out=。`：commit `中文` 后按 `.` 仍「。」。
- `PASS punct once ...`：按 `.`（全角）→ 退格 → 下一次 `.` 半角 → 再下一次 `.` 仍半角（一次性，不许粘）。
- `PASS punct sticky scope ...`：连续两次升级为会话级后，`abc` 后 `;` 仍走半角、中文场景不受影响。
- 末行 `total=<n> pass=<n> fail=<n>`。

### B. 模块级 `huixin-smartpunct-probe`

现有 89 条一条不许变红，另加（用探针既有输出格式，不许自造 `keys=…` 这种它打印不出来的行）：

- `smart: prev=11 key=. out=. ok=1`
- `smart: prev=中文3 key=. out=. ok=1`
- 末行 `total=<n> pass=<n> fail=<n>`，`fail=0`。

### C. 红绿两跳都要贴

先在 `origin/main`（未改动）上跑新增断言，把 **RED 原始输出**贴进 `docs/verification/b31.md`；修完在同一份文档里贴 **GREEN 原始输出**。只有 GREEN 不算验收。

### D. 不回归

`huixin-punct-probe` 75/75、`huixin-key-probe` 15/15、`huixin-paging-probe` 8/8、`huixin-session-probe` 35/35、`huixin-config-probe` 15/15；`huixin-replay` full top1 ≥ 0.796、holdout ≥ 0.881；`scripts/check-deb.sh` ≥ 30/30。

### E. 版本

`VERSION` 只动第三位（以当时 `origin/main` 为基数，现在应是 0.2.11 → 0.2.12）。

## 硬规则

- 不许碰用户桌面（不跑 fcitx5 / fcitx5-remote / dpkg / systemctl，不读写 `~/.config/fcitx5`）；验收只用探针与本地构建。
- 不许 git commit / push / 开 PR / 合 PR。
- `keyEvent` 里不许文件 IO、不许网络、不许大分配。
- 真机打字验收标「待人工」，写进 PR 正文，不要声称已验。
