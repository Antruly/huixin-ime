# 会心主题：换个颜色，不改输入法

会心自带的候选窗配色叫「会心」：墨色字、象牙底，选中项一圈朱砂。
它只是 fcitx5 的一个主题文件，不换候选窗、不装插件、不影响别的输入法。

## 1. 装上

装完 `huixin-ime` 包，主题就在：

```
/usr/share/fcitx5/themes/huixin/
├── theme.conf      配色与边距
├── panel.png       候选窗底：象牙色圆角
├── highlight.png   选中项底：朱砂描边圆角
├── prev.svg        上一页箭头
├── next.svg        下一页箭头
├── radio.svg       菜单勾选
└── arrow.svg       子菜单箭头
```

先确认文件都在：

```bash
huixin-theme install
```

输出里每条都是 `ok=1` 就没问题。

## 2. 打开、关掉

```bash
huixin-theme on     # 切到会心
huixin-theme off    # 回到原来的主题
huixin-theme        # 看当前用的是哪个主题
huixin-theme --version  # 打版本号
```

改完执行一次：

```bash
fcitx5 -rd
```

`huixin-theme` 只写你配置里的一行 `Theme=`，不会重启输入法，也不会碰
输入法列表、快捷键这些设置。第一次 `on` 时它会把原来的主题名记到
`~/.config/huixin/theme.prev`，`off` 就是按那份记录恢复。

如果 `huixin-theme` 提示 `UseDarkTheme=True`，说明 fcitx5 开着「跟随系统深色」，
这时实际用的是 `DarkTheme` 里的主题。到 fcitx5 配置工具里关掉这一项，
再用 `huixin-theme on`。

不想用脚本也行：打开 **fcitx5 配置 → 附加组件 → 经典用户界面 → 主题**，
选「会心」。效果一样。

### 换一套配色

包里带四套配色，目录名就是主题名：

| 名字 | 配置工具里显示 | 样子 |
|---|---|---|
| `huixin` | 会心 | 墨字象牙底，朱砂描边 |
| `huixin-ink` | 会心·墨 | 深底宣纸字，夜里用 |
| `huixin-ivory` | 会心·象牙 | 浅中性底，偏素 |
| `huixin-contrast` | 会心·高对比 | 纯黑白加明黄高亮，看得最清 |

先看装了哪几套：

```bash
huixin-theme list
```

每行一套，`current=1` 是当前在用的。切换时名字可以简写（`ink` / `ivory` /
`contrast`），也可以写全：

```bash
huixin-theme on ink         # 切到 huixin-ink
huixin-theme on contrast    # 再切到 huixin-contrast
huixin-theme off            # 回到切换前的那套
```

连续 `on` 不会覆盖备份：`theme.prev` 记的始终是第一次切换之前的主题。
`install` 不带名字会一次检查四套，带上名字只查那一套：

```bash
huixin-theme install ink
```

### JSON 输出

`--json` 可放在子命令前后任意位置，五个入口输出单行 JSON（键序固定、字段间无空格）。
出错时 stdout 为空，stderr 与退出码同文本模式。

| 命令 | 一行输出样例 |
|---|---|
| `huixin-theme --json` | `{"theme":"huixin","use_dark_theme":false}` |
| `huixin-theme list --json` | `{"count":4,"themes":[{"theme":"huixin","name":"Huixin","path":"/usr/share/fcitx5/themes/huixin/theme.conf","current":true},…]}` |
| `huixin-theme install ink --json` | `{"ok":true,"themes":[{"theme":"huixin-ink","theme_dir":"/usr/share/fcitx5/themes/huixin-ink","theme_conf":"/usr/share/fcitx5/themes/huixin-ink/theme.conf","conf_ok":true,"files":[{"name":"arrow.svg","ok":true},…]}]}` |
| `huixin-theme on ink --json` | `{"theme":"huixin-ink","config":"~/.config/fcitx5/conf/classicui.conf","theme_file":"/usr/share/fcitx5/themes/huixin-ink/theme.conf","prev":"default"}` |
| `huixin-theme off --json` | `{"theme":"default","config":"~/.config/fcitx5/conf/classicui.conf","restored":"default"}` |
| `huixin-theme --version` | `huixin-theme 0.3.41` |

## 3. 改颜色

所有颜色都在 `theme.conf`。改之前先备份：

```bash
sudo cp /usr/share/fcitx5/themes/huixin/theme.conf \
        /usr/share/fcitx5/themes/huixin/theme.conf.bak
sudoedit /usr/share/fcitx5/themes/huixin/theme.conf
```

最常改的几行：

```ini
[InputPanel]
NormalColor=#2B3442                    # 候选文字
HighlightCandidateColor=#2B3442        # 选中项文字
CandidateLabelColor=#2B3442            # 候选序号
HighlightBackgroundColor=#F6E3DD       # 选中项底色
LabelTextSizeFactor=90                 # 序号字号，百分比，100 是原大小

[InputPanel/Background]
Color=#F4EEE2                          # 候选窗底色
BorderColor=#2B3442                    # 候选窗描边
BorderWidth=1

[InputPanel/Highlight]
Color=#F6E3DD                          # 选中项底色（跟上面保持一致）
BorderColor=#C9492F                    # 选中项朱砂描边
```

改完保存，`fcitx5 -rd` 一次就能看到。

**注意**：底色和描边若想真正看到圆角，要改 `panel.png` 和 `highlight.png`
这两张图；`Color=` 只是给图片打底的纯色。不想动图的话，把
`[InputPanel/Background]` 里的 `Image=panel.png` 整行删掉，就退回直角纯色。

## 4. 做一套自己的主题

主题名就是文件夹名。复制一份改个名字：

```bash
cp -r /usr/share/fcitx5/themes/huixin ~/.local/share/fcitx5/themes/mytheme
```

`~/.local/share/fcitx5/themes/` 下的主题只对你这个用户生效，不用 sudo。
然后：

1. 改 `~/.local/share/fcitx5/themes/mytheme/theme.conf` 里的 `Name=`
   和 `Name[zh_CN]=`，这两个是配置工具里显示的名字；
2. 按上一节改颜色；
3. 想换圆角，直接改 `panel.png` / `highlight.png`：任意画图软件画一张
   带透明圆角的方图就行，fcitx5 会把四角切出来、中间拉伸；
4. 在 fcitx5 配置工具里选 `mytheme`，或把 `Theme=mytheme` 写进
   `~/.config/fcitx5/conf/classicui.conf`，再 `fcitx5 -rd`。

做完想发出来，把整个文件夹打包即可——里面只有 `theme.conf` 和几张图，
别人解压到自己的 `~/.local/share/fcitx5/themes/` 就能用。

## 5. 出问题怎么退回去

- 找不到主题、候选窗变回默认：多半是 `theme.conf` 里写错了键值，
  fcitx5 解析失败就静默回落。把 `.bak` 拷回去，`fcitx5 -rd`。
- 想彻底不管：删掉 `~/.local/share/fcitx5/themes/mytheme`，
  再把 `Theme=` 改回 `default`。
- 脚本改了 `Theme=` 却像没生效：确认改的是当前用户的
  `~/.config/fcitx5/conf/classicui.conf`，并且执行过 `fcitx5 -rd`。

更细的配色常量（墨 `#2B3442`、象牙 `#F4EEE2`、朱砂 `#C9492F`）见
`docs/BRAND.md`。比例建议墨 70% / 象牙 25% / 朱砂 5%，朱砂别用多。
