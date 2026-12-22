<p align="center">
  <img src="assets/icons/png/huixin-256.png" width="120" alt="会心">
</p>

<h1 align="center">会心输入法</h1>

<p align="center">
  <b>把删掉的字，捡回来。</b><br>
  <sub>huixin IME · 一个会从你的退格里学习的 Fcitx5 拼音输入法</sub>
</p>

<p align="center">
  <a href="https://github.com/Antruly/huixin-ime/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/Antruly/huixin-ime/actions/workflows/ci.yml/badge.svg"></a>
  <a href="https://github.com/Antruly/huixin-ime/releases"><img alt="release" src="https://img.shields.io/github/v/release/Antruly/huixin-ime?label=release"></a>
  <img alt="license" src="https://img.shields.io/badge/license-GPL--3.0-C9492F">
  <img alt="platform" src="https://img.shields.io/badge/Ubuntu-22.04%2B-2B3442">
</p>

---

## 它是什么

一句话：**候选顺序跟着你这一刻想说的话走，而不是跟着词库走。**

普通输入法把「你打了什么」当成全部信息。会心多看一层——**你改了什么**：

| 你做的事 | 它学到的事 | 作用范围 |
|---|---|---|
| 打错、退格、重打 | 这个串该出什么 | 本会话，秒级生效 |
| 上屏后又撤回改选 | 刚才那条排错了 | 本会话，强信号 |
| 拆开打：`wai` 选「外」+ `jian` 选「检」 | `waijian` 应该出「外检」 | 本会话 → 长期 |
| 打多了就退格 | 什么都不学（这是噪声） | — |
| 整句删掉重写 | 什么都不学（这是改主意） | — |

长期记忆只在**强信号攒够、且这个输入串本身不歧义**时才写入，30 天半衰期，可逐条撤销。

## 现在到哪了

**v0.5.1 · 首个正式版本**：Fcitx5 拼音输入法，已可日常使用。

- 退格重打即置顶（`1●`）、上下文贪心 / 应用分桶 / 全局三层权重；
- 按字衰减的贪心长效衰减（`GreedyDecayMode=chars`）与双轨展示默认开启；
- 简拼、纠错（含相邻换位）、模糊音、整串组装、联想下一词、智能备用集、情境标点、金额大写、简繁切换；
- 悬浮工具条 `huixin-panel`、会心设置中心 `huixin-settings-ui`（含一键修复页）、主题皮肤、自定义表情/符号/颜文字；
- 专业词库（编程 / 医学 / 法律）与 `huixin-doctor` 自助诊断（`--fix` 一键修复）；
- 默认零网络、密码框永不记录，学习数据可撤销。

完整清单见 [官网](https://antruly.github.io/huixin-ime/) 与 [`docs/PLAN.md`](docs/PLAN.md)。

## 安装

支持 **Ubuntu 22.04 / 24.04 / 26.04**（amd64，`.deb`）。

```bash
# 到官网取最新安装包，或直接到 Releases 下载
# https://antruly.github.io/huixin-ime/  ·  https://github.com/Antruly/huixin-ime/releases
sudo apt install ./huixin-ime_0.5.1_amd64_ubuntu-24.04.deb
fcitx5 -r -d
# 然后在 fcitx5 配置里添加「会心」
```

装完如果悬浮栏 / 插件状态不对，打开「会心设置中心 → 修复」点「一键修复」，或 `huixin-doctor --fix`。

## 版本

`0.5.1` 是首个正式发布版本（GitHub Release 不再标 pre-release）。版本号三段：第三位是开发版本号（每次改动 +1），第二位是阶段发布号（里程碑完成 +1），第一位人工拍板。细则见 [`docs/VERSIONING.md`](docs/VERSIONING.md)。

## 文档

| 文件 | 内容 |
|---|---|
| [`docs/PLAN.md`](docs/PLAN.md) | 开发计划：诊断、命名、产品设计、架构、算法、里程碑、验收 |
| [`docs/DATA-ANALYSIS.md`](docs/DATA-ANALYSIS.md) | 本机 3302 条输入日志的实测分析 |
| [`docs/BRAND.md`](docs/BRAND.md) | 品牌与图标规范 |
| [`docs/VERSIONING.md`](docs/VERSIONING.md) | 版本与发布规则 |
| [`docs/DEVELOPMENT-PROCESS.md`](docs/DEVELOPMENT-PROCESS.md) | issue → PR → 审查 → 合并 → 阶段发版 |
| [`docs/RELEASE-CHECKLIST.md`](docs/RELEASE-CHECKLIST.md) | 阶段发版检查单（含 7 条真机验收） |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | 分支、PR、审查、合并规则 |

## 三个数字

实测 4 天、2652 次上屏：

- 首选 **89.8%**，第 2 位 6.1%，第 3 位 2.3% —— 提升空间全在「差一位」。
- 退格 **6.5%** + 撤回 **0.6%** —— 每 14 次上屏返工一次。
- 9 格候选里第 4 格以后，4 天只用过 **8 次**。

所以：每页 5 格、把力气押在 1→0 的跃迁、把「删完重打」当唯一可信的纠错信号。

## 目录

```
src/             引擎（C++20 核心 + fcitx5 宿主适配）
data/            fcitx5 addon / inputmethod 配置与词表
tools/           设置中心、悬浮条、诊断、探针与命令行工具
assets/icons/    标志（SVG + 全套 PNG + 预览页）
docs/            计划、数据、品牌、版本规则与验收记录
```

## 许可

[GPL-3.0](LICENSE)。会心输入法链接 libime（LGPL-2.1）与 Fcitx5（LGPL-2.1+），运行时动态链接。
