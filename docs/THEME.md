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

`huixin-theme` 只写你配置里的顶层 `Theme=` 与 `Font=`（`on` 同时写
`Font=Sans Bold 10`），不会重启输入法，也不会碰输入法列表、快捷键这些设置。
写完后它会通过 D-Bus 调 fcitx5 的 `Controller1.ReloadAddonConfig("classicui")`
热重载 classicui 附加组件配置，候选窗当场换色（`ReloadConfig` 只重读 fcitx5 全局配置，
不会重读 `classicui.conf`）；输出里的 `reload=ok` 表示已热重载，并提示
`hint=候选窗已热重载`。
如果总线不可用（`reload=fail` 或 `reload=skip`），才按提示手动执行：

```bash
fcitx5 -rd
```

第一次 `on` 时它会把原来的主题名与字体记到
`~/.local/share/huixin/theme.prev`，`off` 就是按那份记录把两行都恢复。
（旧位置 `~/.config/huixin/theme.prev` 里的单行主题名仍能读，也会自动迁移。）

如果 `huixin-theme` 提示 `UseDarkTheme=True`，说明 fcitx5 开着「跟随系统深色」，
这时实际用的是 `DarkTheme` 里的主题。到 fcitx5 配置工具里关掉这一项，
再用 `huixin-theme on`。

不想用脚本也行：打开 **fcitx5 配置 → 附加组件 → 经典用户界面 → 主题**，
选「会心」。效果一样。

### 换一套配色

包里带六套配色，目录名就是主题名：

| 名字 | 配置工具里显示 | 样子 |
|---|---|---|
| `huixin` | 会心 | 墨字象牙底，朱砂描边（默认） |
| `huixin-ink` | 会心·墨 | 深底宣纸字，夜里用 |
| `huixin-ivory` | 会心·象牙 | 浅中性底，偏素 |
| `huixin-contrast` | 会心·高对比 | 纯黑白加明黄高亮，看得最清 |
| `huixin-fresh` | 会心·清新 | 白底蓝字、淡蓝高亮，干净亮色 |
| `huixin-neon` | 会心·霓虹 | 深空底、霓虹青高亮、粉紫序号，科技风暗色 |

先看装了哪几套：

```bash
huixin-theme list
```

每行一套，`current=1` 是当前在用的。切换时名字可以简写（`ink` / `ivory` /
`contrast` / `fresh` / `neon`），也可以写全：

```bash
huixin-theme on ink         # 切到 huixin-ink
huixin-theme on fresh       # 再切到 huixin-fresh（清新·亮蓝）
huixin-theme on neon        # 切到 huixin-neon（霓虹暗色）
huixin-theme on             # 不带名字切回默认 huixin（朱砂）
huixin-theme off            # 回到切换前的那套
```

连续 `on` 不会覆盖备份：`theme.prev` 记的始终是第一次切换之前的主题与字体。
`install` 不带名字会一次检查六套，带上名字只查那一套：

```bash
huixin-theme install ink
```

### 默认皮肤与还原

现在装完 `huixin-ime` 包，postinst 会在用户没有显式设过别的主题时自动启用
默认皮肤「纸墨朱印」：

- 把 `~/.config/fcitx5/conf/classicui.conf` 的顶层写成 `Theme=huixin` 与
  `Font=Sans Bold 10`；
- 写之前先用 `huixin-theme setup` 把原来的 `Theme=` 与 `Font=` 存到
  `~/.local/share/huixin/theme.prev`；
- 如果配置里已经有 `Theme=` 且不是 `huixin`（例如 `Theme=default`），直接跳过，
  不覆盖用户自己的选择，也不建备份；
- 不动 `AccentColorField` 等其它键；不重启输入法。
- 手动跑 `huixin-theme install`（或 `huixin-theme setup`）也会走同一套逻辑，
  已有不同 `Theme=` 时同样跳过。

`theme.prev` 就是两行键值对，缺失的原值留空：

```ini
Theme=default
Font=Sans 10
```

还原有两种办法：

```bash
huixin-theme off        # 按 theme.prev 把 Theme= 与 Font= 一起恢复
```

或者在悬浮工具条的「肤」菜单里点「还原原主题」。`off` 写完配置后同样会热重载
候选窗；总线不可用时才按提示手动 `fcitx5 -r -d`；被备份成空值的键会从配置里删掉。
如果只想临时手动改回去：把 `theme.prev` 里的两行抄回
`~/.config/fcitx5/conf/classicui.conf`，再执行 `fcitx5 -r -d`。

### 悬浮条切换

`huixin-panel` 悬浮工具条会跟随当前主题换肤：启动时和运行中每秒读一次
`classicui.conf` 的顶层 `Theme=`（只读不写），按主题名映射底色、文字、
描边、悬停色、强调色和 logo：

| 当前主题 | 悬浮条配色 |
|---|---|
| `huixin` | 象牙底 `#F4EEE2`、墨字 `#1C2430`、深色 logo |
| `huixin-ink` | 深底 `#1C2027`、宣纸字 `#E8E3D9` |
| `huixin-ivory` | 浅底 `#FAF7F0`、墨字 `#2B3442` |
| `huixin-fresh` | 浅底 `#F7FBFF`、蓝字 `#1B3A5C`、亮蓝强调 `#1F6FD0` |
| `huixin-neon` | 深空底 `#0B1020`、浅冰字 `#C9D6F2`、霓虹青强调 `#2CF2FF` |
| `huixin-contrast` | 从该主题 `theme.conf` 的 `[InputPanel]` `NormalColor` 与 `Background Color` 读取 |
| 其它/读不到 | 沿用深色兜底样式 |

点工具条上的「肤」按钮弹出皮肤菜单：

- 六套会心主题各一项，当前主题打勾；点一项会调用
  `huixin-theme on <名字>`，成功后立即换肤，toast 显示「已切换：会心·墨」；
- 「还原原主题」调用 `huixin-theme off`；
- 「重启输入法」才执行 `fcitx5 -r -d`，切主题不会自动重启输入法；
- 菜单打开期间不会因输入法切换把工具条藏掉。

菜单里的操作只改 `classicui.conf`，面板自己会跟着重绘；`huixin-theme`
写完配置后会自动调 `Controller1.ReloadAddonConfig("classicui")` 让 classicui
重读主题，候选窗即时换色。
总线不可用时脚本输出 `reload=fail` 或 `reload=skip` 并提示手动 `fcitx5 -r -d`
（也可以点菜单里的「重启输入法」），设置中心沿用同一套输出与提示口径。

### JSON 输出

`--json` 可放在子命令前后任意位置，各入口输出单行 JSON（键序固定、字段间无空格）。
出错时 stdout 为空，stderr 与退出码同文本模式。

| 命令 | 一行输出样例 |
|---|---|
| `huixin-theme --json` | `{"theme":"huixin","use_dark_theme":false}` |
| `huixin-theme list --json` | `{"count":6,"themes":[{"theme":"huixin","name":"Huixin","path":"/usr/share/fcitx5/themes/huixin/theme.conf","current":true},…]}` |
| `huixin-theme install ink --json` | `{"ok":true,"themes":[{"theme":"huixin-ink","theme_dir":"/usr/share/fcitx5/themes/huixin-ink","theme_conf":"/usr/share/fcitx5/themes/huixin-ink/theme.conf","conf_ok":true,"files":[{"name":"arrow.svg","ok":true},…]}]}` |
| `huixin-theme setup --json` | `{"theme":"huixin","font":"Sans Bold 10","config":"~/.config/fcitx5/conf/classicui.conf","backup":"~/.local/share/huixin/theme.prev","changed":true,"skipped":false}` |
| `huixin-theme on ink --json` | `{"theme":"huixin-ink","config":"~/.config/fcitx5/conf/classicui.conf","theme_file":"/usr/share/fcitx5/themes/huixin-ink/theme.conf","font":"Sans Bold 10","prev":"default","prev_font":"Sans 10","reload":"ok"}` |
| `huixin-theme off --json` | `{"theme":"default","config":"~/.config/fcitx5/conf/classicui.conf","restored":"default","font":"Sans 10","restored_font":"Sans 10","reload":"ok"}` |
| `huixin-theme --version` | `huixin-theme 0.4.22` |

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

### 用设置中心生成

不想碰文件的话，打开设置中心的「皮肤」页，在「自定义皮肤」区选六个颜色：

| 标签 | 管哪里 | 默认值 |
|---|---|---|
| 背景 | 候选窗底色、菜单底色 | `#F4EEE2` |
| 描边 | 候选窗与菜单描边、分隔线 | `#D9D2C4` |
| 文字 | 候选文字、菜单文字 | `#1C2430` |
| 序号 | 候选序号 | `#7C7568` |
| 高亮文字 | 选中项文字与序号 | `#C9492F` |
| 高亮底 | 选中项底色 | `#EFDACC` |

点任一色块会弹出选色框。选完点「生成并应用」，会在
`~/.local/share/fcitx5/themes/huixin-custom/` 生成完整主题
（`theme.conf`、`panel.png`、`highlight.png` 和四个 svg 图标），
再调 `huixin-theme on huixin-custom` 应用。和 §2 一样，写完后自动热重载
候选窗，不用重启输入法；悬浮条也会跟着换成新配色。
重复点会覆盖同名文件，目录里其它文件不动。

想还原就点「还原原主题」（`huixin-theme off`），或切回六张卡片里的某一套。

改完 `theme.conf` 或导入主题包后，可以点皮肤页的「体检当前主题」，它调
`huixin-theme --json check` 检查当前主题；不通过时把失败项列在提示行里。
不想留着这套自定义主题，直接删掉
`~/.local/share/fcitx5/themes/huixin-custom/` 即可；
如果当前 `Theme=` 还指向它，先切回别的主题或还原原主题再删。

### 手动复制一份改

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
   `~/.config/fcitx5/conf/classicui.conf`，再执行
   `huixin-theme on mytheme`（或者写完配置后通过 D-Bus 调
   `Controller1.ReloadAddonConfig("classicui")` 热重载；只有总线不可用时才手动
   `fcitx5 -rd`）。

### 分享给朋友（export / import）

做完想发出来，用 `export` 打包（不带名字默认导出 `huixin`，名字和
`check` 一样认别名；第二个参数可指定输出文件，缺省是
`./<名字>-theme.tar.gz`）：

```bash
huixin-theme export mytheme
huixin-theme export mytheme ~/mytheme-theme.tar.gz
```

导出前会先体检主题，有失败项就不打包、退出码 `1`。包里只收
`theme.conf`、`*.png`、`*.svg`，同样内容两次导出字节一致。

朋友拿到包后：

```bash
huixin-theme import mytheme-theme.tar.gz [新名字]
huixin-theme import --force mytheme-theme.tar.gz
```

导入会先检查包内成员，只允许 `<主题目录>/theme.conf`、`*.png`、`*.svg`，
拒绝绝对路径、`..`、链接与其它文件；再解到临时目录自动体检，通过才放到
`~/.local/share/fcitx5/themes/<名字>`。不给新名字就用包里的顶层目录名；
目标已存在时默认退出码 `4`，`--force` 只认在文件名之前，会替换旧主题。

退出码：`0` 成功；`1` 体检或导入失败；`2` 用法错误或包不合法；
`3` 要导出的主题目录不存在；`4` 导入目标已存在（加 `--force` 覆盖）。

设置中心「皮肤」页的「导出当前皮肤…」「导入主题包…」两个按钮调的就是
同样的 `export` / `import`：导出默认文件名是 `<当前主题>-theme.tar.gz`；
导入时如果目标主题已存在，会问「覆盖已存在的主题？」，选「是」相当于
`huixin-theme import --force`。

### 验一下

改完或装完后先体检一遍，不改任何文件，只读检查：

```bash
huixin-theme check my-theme
```

`my-theme` 换成主题目录名（`~/.local/share/fcitx5/themes/my-theme`）；
也可以直接传目录路径，或省略名字一次查自带六套主题，再加上系统与用户主题目录
里额外的已装主题（含导入/自定义），按目录名去重、系统目录优先，并顺带检查当前
`classicui.conf` 引用的主题。别名 `ink` / `ivory` / `contrast` / `fresh` /
`neon` 同样可用。

每套主题检查四项：

1. `theme.conf` 可读，且 `[InputPanel]` 的 `NormalColor` /
   `HighlightColor` / `HighlightCandidateColor` /
   `HighlightBackgroundColor` / `CandidateLabelColor`、
   `[InputPanel/Background]` 的 `Color` / `BorderColor`、
   `[InputPanel/Highlight]` 的 `Color` 都在对应段里且是 `#RRGGBB`；
2. `[InputPanel/Background]` 的 `Image=`（缺省 `panel.png`）存在可读，
   文件头是 PNG 且尺寸 48×48；
3. `[InputPanel/Highlight]` 的 `Image=`（缺省 `highlight.png`）同样校验；
4. `prev.svg` / `next.svg` / `radio.svg` / `arrow.svg` 存在且非空。

最后还会查当前 `classicui.conf` 顶层 `Theme=`：空或 `default` 算通过，
否则对应主题目录必须在系统或用户主题目录里。每项一行
`item=<名字> ok=1|0`，失败带 `hint=` 说明原因；`UseDarkTheme=True` 时多打一行
`warn=UseDarkTheme=True 实际会用 DarkTheme`（不影响退出码）。

退出码：`0` 全过；`1` 有失败项；`2` 名字不认识或用法错误；
`3` 单查的主题目录不存在。

只看一行汇总用 `--quiet`，给脚本用 `--json`：

```bash
huixin-theme --quiet check my-theme
# themes=1 checks=5 fail=0

huixin-theme --quiet check
# themes=7 checks=29 fail=0

huixin-theme --json check my-theme
# {"ok":true,"themes":[{"theme":"my-theme","dir":"...","checks":4,"fail":0,"items":[{"name":"theme.conf","ok":true},…]}],"summary":{"themes":1,"checks":5,"fail":0}}
```

无参数时上面示例假设除自带六套外，主题目录里还有一套额外主题；退出码同样不变。

### 看一眼效果（preview）

不想切主题或开 fcitx5，也可以直接看色卡：

```bash
huixin-theme preview my-theme
huixin-theme preview my-theme /tmp/mytheme.svg
```

不带名字默认画 `huixin`，第二个参数可指定输出文件，缺省是
`./<名字>-preview.svg`。输出是一张 320×120 的候选窗 SVG：面板底、
描边、普通候选字、序号、第一格高亮底与高亮字分别取自 `theme.conf`
的六个必填色值，原样写进 SVG，不引用外部文件、不嵌 png。

文本输出：

```text
theme=huixin file=./huixin-preview.svg bytes=...
```

`--json` 输出 `{"ok":true,"theme":"huixin","file":"./huixin-preview.svg","bytes":...}`，
`--quiet` 与文本汇总行相同。`preview` 只读，不碰 `classicui.conf`、
不调 D-Bus，也不需要 fcitx5 在跑。

退出码：`0` 成功；`1` 主题色值不完整、写不了输出文件或输出路径是目录；
`2` 名字不认识或用法错误；`3` 主题目录不存在。

## 5. 出问题怎么退回去

- 找不到主题、候选窗变回默认：多半是 `theme.conf` 里写错了键值，
  fcitx5 解析失败就静默回落。把 `.bak` 拷回去，`fcitx5 -rd`。
- 想彻底不管：删掉 `~/.local/share/fcitx5/themes/mytheme`，
  再把 `Theme=` 改回 `default`。
- 脚本改了 `Theme=` 却像没生效：确认改的是当前用户的
  `~/.config/fcitx5/conf/classicui.conf`，看输出里的 `reload=`；
  `reload=fail` 或 `reload=skip` 说明总线不可用，手动 `fcitx5 -rd` 一次。
  设置中心皮肤页会解析同一份 `--json` 输出，重载失败时在提示行标红提示重启，
  不再把「写进配置但没热重载」显示成成功。
- 想退回安装前的主题与字体：`huixin-theme off`；备份文件在
  `~/.local/share/huixin/theme.prev`，格式是 `Theme=…`、`Font=…` 两行。

更细的配色常量（墨 `#2B3442`、象牙 `#F4EEE2`、朱砂 `#C9492F`）见
`docs/BRAND.md`。比例建议墨 70% / 象牙 25% / 朱砂 5%，朱砂别用多。
