# 会心输入法 · 品牌与图标规范

## 1. 名字

| 项 | 内容 |
|---|---|
| 中文名 | **会心** |
| 拼音 | huì xīn |
| 代号 / 仓库 | `huixin` / `huixin-ime` |
| 英文写法 | Huixin |
| 读法 | 「会心一笑」的会心 |

**释义**：不用解释，彼此就懂了。
「会」是汇聚（把退格、重选、撤回、拆字这些碎片信号汇到一处），「心」是意图。名字即算法：**汇聚碎片，读出意图**。

**Slogan**

- 主：**把删掉的字，捡回来。**
- 副：言为心声。
- EN：*It remembers what you meant.*

**禁用写法**：会心输入法 Pro / 会心极速版 / HuiXin IME（中间不要驼峰）/ 会心·智能输入。

---

## 2. 标志

### 2.1 构成

墨底 + 一颗**实心的心**，心上写着一个**朱红文本光标**。

不是「心 + 图标」两个东西拼在一起，而是一颗心当纸、光标当字：会心——字从心里过一遍。

| 元素 | 含义 |
|---|---|
| 心（实心） | 会心。笔画饱满，重心略高于画布中心（尖端轻，视觉才平衡） |
| 光标（I 形） | 输入法。竖线 + 上下短横，32px 以上都认得出 |
| 光标只在心上 | 朱色占比 < 5%，是唯一彩色，也是「正在输入」的位置 |
| 墨底 | 深色与浅色界面都稳；红在白心上仍是最高对比 |

### 2.2 栅格（1024 画布）

```
心的外接框      约 520 × 540，中心 (512, 530)
心尖            底边约 800，留白 224
光标竖线        64 × 200，rx 32
光标上下横      140 × 56，rx 28
光标位置        心的上部中线，整体略高于心形视觉中心
留白            上 ~260 / 下 ~220 / 左右 ~252
```

心是实心的，所以小尺寸不需要另做描边修正；只把光标加粗一点即可。

### 2.3 尺寸策略

| 场景 | 文件 | 说明 |
|---|---|---|
| ≥ 48 px | `huixin.svg` | 标准版，三横 + 细口 |
| 16–32 px | `huixin-small.svg` | 同构放大：光标加粗、心略放大，24px 仍能读出「心 + 光标」 |
| 托盘 16–24 px | `huixin-mono-small.svg` | 单色、`currentColor`、留白收紧 |
| 任意（单色） | `huixin-mono.svg` | 面板/菜单/打印用 |
| 印刷/贴纸 | `huixin-seal.svg` | 朱底白字，带内框 |

**最小尺寸**：16 px（用 small 版）。小于 16 px 不要使用标志，改用纯色方块。

### 2.4 使用规则

1. 不要在标志上加投影、描边、内发光、玻璃质感 —— 它靠对比，不靠特效。
2. 不要旋转、拉伸、改圆角比例。
3. 红底上不要再用朱点（用 `huixin-seal.svg`，点与底同色）。
4. 单色场景（打印、水印、禁用态）一律用 mono 版，不要自行去色。
5. 图标四周留白 ≥ 图标宽度的 8%。

---

## 3. 颜色

| 名称 | Hex | 用途 |
|---|---|---|
| 墨 · 深 | `#0A0E14` | 图标渐变终点、深色界面底 |
| 墨 · 中 | `#171E28` | 图标渐变中点、面板底 |
| 墨 · 浅 | `#2B3442` | 图标渐变起点、分割线 |
| 宣 | `#F4EEE2` | 标志主色、深色界面正文 |
| 宣 · 暗 | `#D9D2C4` | 次要文字 |
| 朱 | `#C9492F` | 唯一强调色：候选 0 标记、学习状态、警示 |
| 青 | `#3E7C77` | 次要状态（学习中/已同步），慎用 |

比例建议：墨 70% / 宣 25% / 朱 5%。**朱色永远不超过 5%**，否则失去「一点朱砂」的意味。

---

## 4. 字体

| 用途 | 字体 |
|---|---|
| 界面 | Noto Sans CJK SC / 思源黑体（本机已装） |
| 标志字（会心二字，用于文档头图） | 思源宋体 SemiBold，字距 +2% |
| 候选窗 | 跟随系统；可配 LXGW WenKai |

标志本身是纯几何路径，**不依赖任何字体**，换机器不会变形。

---

## 5. 文件清单

```
assets/icons/
├── huixin.svg              标准版（≥48px）
├── huixin-small.svg        小尺寸光学版（16–32px）
├── huixin-mono.svg         单色版（currentColor）
├── huixin-mono-small.svg   托盘单色版（16–24px）
├── huixin-seal.svg         朱印版（README / 印刷）
└── png/
    ├── huixin-{16,22,24,32}.png      ← small 版渲染
    ├── huixin-{48,64,128,256,512,1024}.png
    └── huixin-mono-{16,22,24}.png
```

安装到系统时：

```bash
install -Dm644 png/huixin-48.png  ~/.local/share/icons/hicolor/48x48/apps/huixin.png
install -Dm644 png/huixin-128.png ~/.local/share/icons/hicolor/128x128/apps/huixin.png
install -Dm644 png/huixin-256.png ~/.local/share/icons/hicolor/256x256/apps/huixin.png
gtk-update-icon-cache ~/.local/share/icons/hicolor 2>/dev/null || true
```

输入法配置里的图标名固定为 `huixin`（`Icon=huixin`）。

---

## 6. 重新生成

```bash
./tools/render-icon.sh assets/icons/huixin.svg assets/icons/png/huixin-512.png 512
# 或批量：见 tools/build-icons.sh
```

渲染用无头 Chrome（`--default-background-color=00000000` 保留透明），不依赖 ImageMagick / Inkscape。
