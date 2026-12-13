# b101 阶段验收留档：把 v0.3.x 已验证据收进一份可查文档（Refs #536）

Refs #536（保持 open）
closes: no

## 背景

`#536` 挂在「`RELEASE-CHECKLIST` §2 七条真机项缺 `docs/verification/v0.3.0.md`」上，一直没人收口：
证据散在 `docs/verification/b9*.md` 与 PR 里，发版时找不到一处能逐条对照的地方。
本单只做文档收口，不改引擎、不加新数字。

## 已核实事实

- `docs/verification/` 下 b90–b99 各单文档齐备（`ls docs/verification/ | tail -20` 可查）。
- `docs/RELEASE-CHECKLIST.md` §2 列了七条真机项；`docs/verification/v0.3.0.md` 当前不存在
  （`ls docs/verification/v0.3.0.md` 报 No such file）。
- 当前 `VERSION` = 0.3.12（开工以 `cat VERSION` 现读为准）。

## 要做（只做这一件）

1. 建 `docs/verification/v0.3.x.md`（不要用 v0.3.0 这名字，版本早已走到 0.3.12）。
2. 按 `RELEASE-CHECKLIST.md` §2 的七条逐条列成表：**每条一行**，列 `条目 | 状态 | 证据 | 备注`。
   - `状态` 只能是 `已验证` / `待真机` / `不适用` 三选一。
   - `证据` 只许写仓库内已存在的文件路径 + 该文件里的节号或命令（例如
     `docs/verification/b99.md §3`、`scripts/check-deb.sh` 输出），**不许写新数字、不许写本机
     绝对路径**（CI lint 会查 `home` 路径脱敏）。
   - 拿不到仓库内证据的一律写 `待真机`，并在备注里写清要人在自己会话里做什么（例如
     「装 deb 后重启输入法，打 `nihao` 看首条」）。
3. 文档开头写清口径：这份表只做**索引**，不改任何既有判据；已验收的数字以引用文档为准。

## 硬不变量

- 不动 `src/`、`data/`、`assets/`、`CMakeLists.txt`、`VERSION`、`tests/`、`.github/`。
- 不复制粘贴别人的原始输出当自己的证据；每条 `证据` 必须指向真实存在的文件与节号，
  写完用 `ls`/`grep` 自查一遍。
- 七条一条不许合并、不许删；`待真机` 不算失败，藏起来才算。
- 文档里不出现任何工具名（AI/代理/IDE 助手）。

## 判据

| 判据 | 门槛 |
| --- | --- |
| 表格行数 | §2 七条一条不漏，逐条有 `状态` |
| 引用有效性 | 每个 `证据` 路径 `ls` 存在，节号在该文件里 `grep` 得到 |
| 新数字 | 0 个（只有引用，没有新测量） |
| 绝对路径 | 0 处（不出现 `/home/`） |
| 构建 | `./scripts/build.sh` 退出 0（未改源码，等同回归） |
| lint | 无行尾空白、无制表符 |

## 不许

- 不为了「已验证」把没验的项写成已验证。
- 不顺手改 `RELEASE-CHECKLIST.md` 的条文（只读引用）。
- 不在本单改任何代码或版本号。

## 交付物

- `docs/verification/v0.3.x.md`（七行表 + 口径说明）。
- 不改 `VERSION`（本单不触 `src/`；若不小心改了源码就必须第三位 +1 并在 PR 里说明）。
- PR 正文 `Refs #536`（不带关闭关键字）。
