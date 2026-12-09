# 任务：验收文档脱敏 + lint 防回归（doc-hygiene，Refs/Closes #172）

## 目标

仓库硬规则要求文档不出现代理/IDE 助手名，验收记录的路径也不能落在会被清理的会话缓存目录（此前审查打回就是这条）。现在有两处违规，同时缺一条自动防线。

## 已核实事实（不要再自己翻）

- `docs/verification/b6.md` 第 92/94/96 行：
  ```
  PASS	bad	/home/zwy/.hermes/cache/scratch/huixin-emoji-probe-bad-ZR29vK
  PASS	alias	/home/zwy/.hermes/cache/scratch/huixin-emoji-probe-alias-YzZRio
  PASS	missing	/home/zwy/.hermes/cache/scratch/huixin-emoji-probe-missing-HWfKGy
  ```
  同文件其它行是 `[build] 使用本地前缀 /home/zwy/.local/opt/huixin-deps/usr`，属于允许范围，**不要动**。
- `docs/DATA-ANALYSIS.md` 第 105 行：`| hermes-webapp | 331 | 12.5% |`。
- `.github/workflows/ci.yml` 的 `lint` 作业（第 50 行起）已有尾随空白、制表符、version-bump 三步，照它的写法加新步骤。
- 全仓 `docs/` 用下面这条规则扫，命中的只有 b6.md 三行；huixin-deps 与 qingjian 记录路径要放过。

## 要做（三件，缺一不算完成）

1. **b6.md 脱敏**：三条 PASS 行路径改成 `<probe-tmp>/huixin-emoji-probe-bad-ZR29vK` 这种形式（保留目录后缀名，`PASS`、计数、列数不变）。在包含这三行的代码块前加一行说明：
   `临时目录已脱敏为 <probe-tmp>；用例与 PASS 结果未变。`
2. **DATA-ANALYSIS.md 脱敏**：该行应用名改成 `网页应用`，次数 `331`、占比 `12.5%` 不动；表格下方加一句 `应用名已脱敏。`
3. **CI lint 新步骤**，名字 `docs 路径脱敏`，放在 `lint` 作业里：
   ```yaml
      - name: docs 路径脱敏
        run: |
          hits=$(git grep -nE '/home/[A-Za-z0-9._-]+/\.' -- docs || true)
          bad=$(printf '%s\n' "$hits" | grep -vE '\.local/opt/huixin-deps/|\.local/share/qingjian/' || true)
          if [ -n "$bad" ]; then
            printf 'docs 中出现家目录点目录绝对路径：\n%s\n' "$bad"
            exit 1
          fi
   ```
   缩进与相邻步骤一致；规则里不许写任何代理/IDE 工具名。

## 不许

- 不改 `src/`、`data/`、`assets/`、`scripts/`；不动 `VERSION`（本任务只改文档与 CI，CI 的 version-bump 不检查这两处）。
- 不改其它验收文档的历史数字或结论；不重跑探针。
- 提交信息、注释、文档里都不出现代理/IDE 工具名。

## 交付物

- 上述三处改动。
- `docs/verification/doc-hygiene.md`，必须有 `## 3. 原始输出` 一节（PR 正文会自动摘这一节，必须能独立看懂）：
  - 脱敏前计数：`git grep -nIE '\.hermes|hermes-webapp' -- docs | wc -l`（应为 4）与命中行；
  - 脱敏后同命令输出（应为 0 行，贴 `wc -l` 的 0）；
  - 新 lint 命令在仓库根原样跑一遍的完整输出，退出码 0；
  - `./scripts/build.sh` 末尾 8 行。
- `## 4. 结论` 一节：CI 四项绿 + 上述阈值逐条核对。

## 预算

最多 60 轮，构建最多 2 次。改完先本地跑两条 grep 再提交。
