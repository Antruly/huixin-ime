# 任务：b42 收口——整句落位判死（只交文档，代码一律不入 main，Refs #183）

closes: no

## 背景

第 4 轮把容错切分做出来了（分支 `origin/task/task-b42-r4-1211050657`，`b36599d`）：
构建、探针、会话用例全过，`miss_parse` 9→3，绝对 top1/top3 一条没掉。缺口是救回的整句
`push_back` 在列表尾部，落在第 21/33/35/41/43/44 名，用户翻四页也看不到。

第 5 轮（分支 `origin/task/task-b42-r5-1211061006`，`1bb1099`）改为按 libime 句子分除以字数
重排，实测原地踏步甚至更远：

```text
fabyu      21  发布于
smde       24  说明的
duoguimk   24  多轨模块
jaingquang 40  景区昂
fangjlai   23  放假来
gogntogn   21  个哦概念图哦功能
```

也就是说「同一把尺子」在句分层面根本不成立——整句分与单词候选不在同一量纲，除以字数只是把它
推到候选表的中后段。**本轮判死这条路**，不再试第 6 种落位写法，把数据和结论落成文档，交人定
后续口径（要么从解码侧直接取多切法的句分，要么放弃整句召回、只留解析类 miss 的其它来源）。

## 要做（只写一份文档，不改任何代码）

写 `docs/verification/b42-r6.md`，必须包含：

1. `## 1. 结论`：一句话——整句按句分落位不可行，b42 整句召回判死；`miss_parse 9→3` 的切分成果
   保留在分支 `task/task-b42-r4-1211050657`，未入 main，另立单评估。
2. `## 2. 对照方法`：A/B 两边各自的 commit（main 与 `1bb1099`），跑的命令原样。
3. `## 3. 原始输出`：下面每条命令的完整 stdout/stderr，原样贴，不许改写数字。
4. `## 4. 判死依据`：把 6 条的位置列成表，写清「前 3 名才看得见，实测最好 21 名」。

## 复现方式（在工作区里临时取 WIP 代码，采完必须还原）

```bash
for f in src/correction.cpp src/correction.h src/pinyin_core.cpp \
         src/pinyin_core.h tests/correction/cases.tsv; do
  git show origin/task/task-b42-r5-1211061006:$f > $f
done
./scripts/build.sh
./build/huixin-key-probe --keys fabyu --keys smde --keys duoguimk \
    --keys jaingquang --keys fangjlai --keys gogntogn
./build/huixin-probe --cases tests/correction/cases.tsv
./build/huixin-session-probe --cases tests/session/cases.tsv
# 采完立刻还原，工作区只留文档改动：
git checkout -- src tests
git status --porcelain    # 只应看到 docs/verification/b42-r6.md
```

main 侧的对照：`git stash` 不需要——直接 `git checkout origin/main -- src tests` 再建一次，
重复上面三条探针命令，记下这 6 串在 main 上的名次（预期是「没有这条候选」），然后把工作区还原
到本轮分支的起点。

## 禁止

- 不许改 `src/`、`tests/`、`VERSION`、`CMakeLists.txt` 并提交：`git status --porcelain` 里除了
  `docs/verification/b42-r6.md` 出现任何文件，这一轮就算失败。
- 不许跑 `huixin-replay` 全量（本轮不重跑 replay，只在文档里引用任务单里的基线数字并标明来源）。
- 不许跑 `fcitx5`、`fcitx5-rd`、`fcitx5-remote`、`dpkg -i`、`apt`、`systemctl`。
- 不许 `git push -f`、不许动 `main`、不许改 `~/.config/fcitx5/`、不许碰 `.cc/queue.txt`。
- 不许仓库外一次性脚本当验收；代码/注释/提交信息/文档里不许出现任何 AI 或 IDE 助手名字。
