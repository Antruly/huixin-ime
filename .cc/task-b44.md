你在仓库 ~/dev/huixin-ime 里工作。先读 `src/huixin.cpp` 候选 label 生成、`data/` 里现有的 `.conf.in` 安装规则、`CMakeLists.txt` 的 install 段。

# 任务：B44 皮肤（路线 B）——用主题文件把观感做起来，不换候选窗

## 目标

用户要「像参考实现那样有自己的皮肤」，但**继续用 fcitx5 候选窗**（不自绘窗口）。靠 fcitx5 主题 + 我们的 label/排版把观感拉齐，做到「同样效果」。

## 要做的

### 1. 随包发一套主题

- 新增 `data/themes/huixin/`：`theme.conf` + 需要的 9-patch/圆角图（或纯色 + 圆角参数）
- 装到 `/usr/share/fcitx5/themes/huixin/`
- 配色沿用品牌：墨 `#2B3442`、象牙 `#F4EEE2`、朱砂 `#C9492F`
- 候选窗：圆角 8px、内边距 6/10、选中项朱砂描边、序号与文字同色不同粗细

### 2. 一键切换，不动用户其它输入法配置

- 新增 `/usr/bin/huixin-theme`：
  - `huixin-theme` → 打印当前 fcitx5 全局主题名
  - `huixin-theme install` → 确认主题文件已安装，输出路径与文件清单
  - `huixin-theme on` → 把 fcitx5 全局主题设为 `huixin`（写 `~/.config/fcitx5/conf/classicui.conf` 的 `Theme=`）
  - `huixin-theme off` → 备份原主题名到 `~/.config/huixin/theme.prev` 并恢复
- 该脚本只改 `Theme=` 一行，不碰其它键；改完提示用户 `fcitx5 -rd` 生效（**脚本不自己重启输入法**）

### 3. 候选 label 与主题配套

- 候选序号用等宽数字，确保 1–9 对齐；`1●`/`1↳` 标记与数字之间不加空格（保持既有规则）
- 备用集标记（b43 的 `⌥`）字号略小

### 4. 文档

- `docs/verification/b44.md`：`huixin-theme` 三种调用的原始输出、deb 内主题文件清单（`dpkg-deb -c` 截取）、`check-deb` 的 `total=` 行
- `docs/THEME.md`：怎么改颜色、怎么做自己的主题（给用户看的，不是给开发看的）

## 验收（硬指标）

- `huixin-theme` 无参数时输出形如 `theme=default`
- `huixin-theme install` 打印 `/usr/share/fcitx5/themes/huixin/theme.conf` 存在且可读
- `huixin-theme on` 后 `grep '^Theme=' ~/.config/fcitx5/conf/classicui.conf` = `Theme=huixin`
- `huixin-theme off` 后恢复为备份值（探针里用临时 HOME 演练，不许动真配置）
- deb 内包含 `usr/share/fcitx5/themes/huixin/theme.conf` 与 `/usr/bin/huixin-theme`
- 既有探针全不回归（punct 75/75、smartpunct 99/99、session 35/35、split 12/12、paging 8/8）
- replay full top1 ≥ 0.800、holdout ≥ 0.881（纯 UI 改动，不许动排序）

## 硬规则

- 不许碰用户桌面；不许 git commit / push / 开 PR / 合 PR
- 不许在 `keyEvent` 里加任何东西（本单纯 UI/打包）
- 脚本禁止调用 `fcitx5 -rd`、`dpkg`、`apt`、`systemctl`
- 提交只加本单文件（不许 `git add -A`）
- `VERSION` 第三位 +1
