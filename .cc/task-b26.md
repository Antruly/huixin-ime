你在仓库 ~/dev/huixin-ime 里工作。先读 `src/huixin.cpp`（翻页键分支、标点分支、`contextTail`）、`src/punctuation.{h,cpp}`。

# 任务：B26 翻页越界别漏字符 + 标点还原只在当下生效

## 用户实测（两条）

1. **翻页**：候选翻到最后一页（或第一页）后再按 `-` / `=`，输入框里直接打出 `-` `=` 这两个字符。
   期望：**到头就不再翻**，按键被吃掉，不许漏字符到应用。
2. **标点还原过头**：数字后面按 `.` 出过「。」之后，**后面每次**都一直是「。」，再也回不到小数点。
   期望：退格还原**只对当前这一次生效**；连续两次「删掉 → 重打同一个标点」才认为用户要长期保持（会话级），并且这时只对**同一个场景**（同一上文类别：数字 / 字母 / URL / 中文）生效，`;` 和 `:` 同理。

## 要做的

1. 翻页键：`-`/`=`（以及 `,`/`.` 若也做翻页）在任何情况下都只用于翻页，**永不透传**给应用；已在首页按 `-`、末页按 `=` → `filterAndAccept()` 吞掉，不动候选
2. 标点还原改成两段式：
   - 单次「半角标点被退格删掉」→ 仅**下一次**同场景标点回全角，用完即失效（一次性）
   - 同一场景**连续两次**都被退格删掉（2 分钟内）→ 升级为会话级覆盖，之后该场景一直全角，直到会话结束或用户手动改配置
   - 「同场景」按上文类别判定：数字 / 纯 ASCII / URL / 中文（中文本来就全角，不参与）
3. 不许影响 B20/B21/B23 已有的 smartpunct 规则（数字小数点、ASCII 后的 `;:`、scheme）

## 验收（硬指标）

`huixin-smartpunct-probe` 追加：
- `bs1: prev=1 key=. out=。 ok=1`（第一次删后回全角）
- `bs1next: prev=1 key=. out=. ok=1`（只有一次，下一次回到半角）
- `bs2: prev=1 key=. twice=1 out=。 ok=1` + `bs2keep: prev=1 key=. out=。 ok=1`（两次后保持）
- `bs2scope: prev=abc key=. out=. ok=1`（升级只影响数字场景，不串到 ASCII）
- `total=<n> pass=<n> fail=<n>`

新增/扩充 paging 断言：
- `page: at_first key=- consumed=1 leak=0 ok=1`
- `page: at_last key== consumed=1 leak=0 ok=1`
- `total=<n> pass=<n> fail=<n>`

另需：punct 75/75、session 30/30、config 15/15 不回归；`huixin-replay` full top1 ≥ 0.974、holdout ≥ 0.881；`check-deb` ≥ 29/29；`docs/verification/b26.md` 贴原始输出。

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- `keyEvent` 里不许文件 IO
- `VERSION` 第三位 +1
