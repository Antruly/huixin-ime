# 贡献指南

本项目对**所有**改动走同一条路：**issue → 分支 → PR → CI 全绿 → 审查 → 合并**。`main` 受保护，直推会被拒绝。

先有 issue 再写代码。需求写在阶段 issue 里（`[M1]`、`[M2]`…），PR 正文用 `Closes #N` 关联；没有 issue 的功能不做。

## 1. 分支

| 类型 | 命名 | 说明 |
|---|---|---|
| 功能 | `feat/<短描述>` | 对应一个 issue 或一个里程碑子项 |
| 修复 | `fix/<短描述>` | |
| 文档/杂务 | `docs/<短描述>`、`chore/<短描述>` | 不影响 `VERSION` |
| 发布收尾 | `release/<版本>` | 只改 `VERSION` 与 CHANGELOG |

一次 PR 只做一件事。顺手重构请单独开 PR。

## 2. 提交信息

Conventional Commits，标题用中文，正文说「为什么」：

```
feat(ranker): 会话内退格重打后把目标词提到首选

退格重打是唯一可信的纠错信号；先做会话级，全局学习留到 M5。
```

署名固定：

```
git config user.name zhuweiye
git config user.email 61441059+Antruly@users.noreply.github.com
```

提交信息、PR 描述、文档里**不出现任何工具或代理的名字**。

## 3. PR 要求

1. 描述按模板填：改了什么、为什么、**验证证据**、版本号。
2. CI 四项必须绿：`build (ubuntu-22.04)`、`build (ubuntu-24.04)`、`lint`、`version-bump`。
3. 至少一位 reviewer 批准（见第 7 节单人维护说明）。
4. 所有 review 对话标记 resolved。
5. 合并方式：**Squash**。合并后删除分支。

## 4. 代码约定

- C++20（fcitx5 5.1 的日志宏需要 `std::source_location`），4 空格缩进，不用制表符，无行尾空白。
- `keyEvent` 内禁止文件 IO、网络、大块分配；日志走后台线程 + 环形缓冲。
- 新增行为必须有一条可执行的验证：单测、回放用例，或真机命令。
- 私有状态（会话权重、学习表）不进 libime 源码，全部通过 `LanguageModelBase` 注入。
- 默认零网络。任何联网行为必须默认关闭，并在 PR 里单独说明。

## 5. 「做完」的定义

不是「代码写了」，而是：

- CI 全绿；
- `dpkg-deb -c` 的产物清单符合预期；
- 真机上 `fcitx5 -rd` 后能看到「会心」并上屏；
- 有可复查的输出（日志行 / 回放数字 / 探针原始输出）。

「应该可以」「已修复」不算。

## 6. 版本号与发版

见 [`docs/VERSIONING.md`](docs/VERSIONING.md) 与 [`docs/RELEASE-CHECKLIST.md`](docs/RELEASE-CHECKLIST.md)。
摘要：动了代码就 `Z` +1；`Y` 只在**阶段全部 issue 关闭且真机验收逐条通过**后 +1；`X` 只能人工拍板。

## 7. 单人维护期的审查

GitHub 不允许批准自己的 PR。当前只有一位维护者，所以：

- 仓库设置为**必须走 PR**、必须 CI 全绿、必须解决全部对话、线性历史、禁止强推；`enforce_admins` 开着，**维护者本人也一样被拦**（直推会收到 `GH006`）；
- 批准数设为 0（否则自己永远合不了），由 PR 模板里的自审清单 + CI 门禁承担审查职责；
- 有第二位维护者后，立刻把「必需批准数」改为 1，并在本文件删除这一节。

这条规则是**临时妥协**，不是长期制度。

## 8. 安全

- 输入日志默认关闭；打开后只写本机，不上传。
- 密码框（`CapabilityFlag::Password`）永不记录。
- 发现安全问题请开 private security advisory，不要开公开 issue。
