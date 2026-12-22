# 阶段发版检查单

> 触发条件：一个阶段（M1、M2……）的**全部 issue 已关闭**，且 `main` 上 CI 全绿。
> 在此之前，任何人都不得改 `VERSION` 的第二位，也不得打 tag。
> 自动任务只允许提升第三位；第二位与 tag 只由人来做。

## 1. 前置

- [ ] 本阶段 issue 全部 closed（`gh issue list --state open --label stage/M1` 为空）
- [ ] 本阶段所有 PR 已 squash 合并，无遗留分支
- [ ] `main` 最新一次 CI 四项全绿
- [ ] 工作区干净，`git pull --ff-only` 成功

## 2. 真机实测（必须逐条跑，贴原始输出）

在本机 Ubuntu 26.10 + fcitx5 5.1.22 上：

```bash
./scripts/build.sh --deb
sudo dpkg -i build/huixin-ime_<版本>_amd64.deb
fcitx5 -rd
```

| # | 动作 | 期望 | 证据 |
|---|---|---|---|
| 1 | `fcitx5-diagnose` | 无 error，输入法列表含「会心」 | 输出片段 |
| 2 | 打 `nihao` | 候选首条「你好」 | 截图或日志 |
| 3 | 空格上屏 | 得到「你好」 | 日志 commit 行 |
| 4 | 数字键选第 2 个候选 | 上屏的是第 2 条 | 日志 index=1 |
| 5 | 打错后退格重打 | 候选跟随后退 | 日志 retype 行 |
| 6 | 切 3 个应用、连打 20 个词 | 无崩溃、无卡顿（p99 < 8ms） | `journalctl` + 统计 |
| 7 | 密码框输入 | 日志零新增 | 前后 `wc -l` 对比 |

任何一条不过 → 回退到 PR 修，不发版。

## 3. 记录验收

新建 `docs/verification/v<版本>.md`，写：

```markdown
# v0.1.2 验收（YYYY-MM-DD）

- 系统：Ubuntu 26.10 / fcitx5 5.1.22 / libime 1.1.15
- deb：huixin-ime_0.1.2_amd64.deb，sha256 <...>

## 1. fcitx5-diagnose
<原始输出>

## 2. 打 nihao
<原始日志行>

...（7 条逐条）
```

这份文件随发版 PR 一起进仓库，是「实测通过」的唯一凭据。

## 4. 发版

```bash
git switch -c release/0.1.2
echo 0.1.2 > VERSION          # 第二位 +1，第三位归零（或按实际阶段号）
git add VERSION docs/verification/v0.1.2.md
git commit -m "release: 0.1.2"
# 提 PR → CI 绿 → squash 合并
git switch main && git pull
git tag -a v0.1.2 -m "v0.1.2: M2 完成（日志与回放器）"
git push origin v0.1.2
```

tag 触发 Release 工作流：22.04 / 24.04 / 26.04 各出一个 deb + SHA256SUMS，按正式版本发布（v0.5.1 起不再标 pre-release）。

## 5. 发完

- [ ] Release 页面四个资产都在（三个 deb + 校验和，共四个资产）
- [ ] 下载回来 `sha256sum -c` 通过
- [ ] `docs/DEVELOPMENT-PROCESS.md` 的队列表更新到下一阶段
- [ ] 下一阶段 issue 建好后再往 `.cc/queue.txt` 加任务
