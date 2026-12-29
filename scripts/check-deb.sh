#!/usr/bin/env bash
# 校验 deb 内容与元数据：只读产物，解包到 build/pkg-root，不碰系统路径。
# 用法：scripts/check-deb.sh <deb 路径>
# 退出码：0 全过，1 有 FAIL，2 参数缺失或 deb 不可读。
set -euo pipefail

if [ "$#" -ne 1 ]; then
    echo "用法: $0 <deb 路径>" >&2
    exit 2
fi

deb=$1
if [ ! -f "$deb" ] || [ ! -r "$deb" ]; then
    echo "无法读取 deb: $deb" >&2
    exit 2
fi
deb=$(realpath "$deb")

cd "$(dirname "$0")/.."

root_dir=build/pkg-root
ctrl_dir=build/check-deb-ctrl
list_file=build/check-deb-list.txt
theme_out=build/check-deb-theme-out.txt
failures=0
total=0

cleanup() {
    rm -rf "$root_dir" "$ctrl_dir" "$list_file" "$theme_out"
}
trap cleanup EXIT

pass() {
    total=$((total + 1))
    echo "PASS $1"
}

fail() {
    total=$((total + 1))
    failures=$((failures + 1))
    echo "FAIL $1: $2"
}

# 清单里带 ./ 前缀；这里按子串查，先落盘避免 SIGPIPE 误判。
list_has() {
    grep -Fq "$1" "$list_file"
}

cleanup
mkdir -p "$root_dir" "$ctrl_dir"
dpkg-deb -c "$deb" > "$list_file"
dpkg-deb -x "$deb" "$root_dir"
dpkg-deb -e "$deb" "$ctrl_dir"

# 1. 基本字段
package=$(dpkg-deb -f "$deb" Package)
if [ "$package" = "huixin-ime" ]; then
    pass "Package=huixin-ime"
else
    fail "Package=huixin-ime" "实际 ${package:-<空>}"
fi

expected_version=$(cat VERSION)
version=$(dpkg-deb -f "$deb" Version)
if [ "$version" = "$expected_version" ]; then
    pass "Version=$expected_version"
else
    fail "Version=$expected_version" "实际 ${version:-<空>}"
fi

host_arch=$(dpkg --print-architecture)
arch=$(dpkg-deb -f "$deb" Architecture)
if [ "$arch" = "$host_arch" ]; then
    pass "Architecture=$host_arch"
else
    fail "Architecture=$host_arch" "实际 ${arch:-<空>}"
fi

# 2. 插件与数据文件
if grep -Eq '\./usr/lib/[^/]+/fcitx5/libhuixin\.so$' "$list_file"; then
    pass "包含 usr/lib/<multiarch>/fcitx5/libhuixin.so"
else
    fail "包含 usr/lib/<multiarch>/fcitx5/libhuixin.so" "清单里没有"
fi
for f in usr/share/fcitx5/addon/huixin.conf \
         usr/share/fcitx5/inputmethod/huixin.conf \
         usr/share/huixin/typos.tsv \
         usr/share/huixin/typo-common.tsv \
         usr/share/huixin/kaomoji.tsv \
         usr/share/fcitx5/themes/huixin/theme.conf \
         usr/share/fcitx5/themes/huixin-fresh/theme.conf \
         usr/share/fcitx5/themes/huixin-neon/theme.conf \
         usr/bin/huixin-theme; do
    if list_has "./$f"; then
        pass "包含 $f"
    else
        fail "包含 $f" "清单里没有"
    fi
done

# 主题文件得真能读，不然 classicui 回落到默认主题。
theme_conf="$root_dir/usr/share/fcitx5/themes/huixin/theme.conf"
if [ -r "$theme_conf" ] && grep -qx 'Name=Huixin' "$theme_conf"; then
    pass "主题 theme.conf 可读且 Name=Huixin"
else
    fail "主题 theme.conf 可读且 Name=Huixin" "文件缺失或没有该行"
fi

# 清新与霓虹主题的面板与高亮圆角图随包发布。
for theme in huixin-fresh huixin-neon; do
    for png in panel.png highlight.png; do
        png_rel="usr/share/fcitx5/themes/$theme/$png"
        if list_has "./$png_rel" && [ -s "$root_dir/$png_rel" ]; then
            pass "包含 $png_rel"
        else
            fail "包含 $png_rel" "清单里没有或文件为空"
        fi
    done
done

# 切换脚本要可执行，装上才能直接跑。
if [ -x "$root_dir/usr/bin/huixin-theme" ]; then
    pass "usr/bin/huixin-theme 可执行"
else
    fail "usr/bin/huixin-theme 可执行" "没有执行位"
fi

# 安装后脚本：启用默认皮肤并记原值，且不得自动重启 fcitx5。
postinst="$ctrl_dir/postinst"
if [ -f "$postinst" ] && grep -q 'huixin-theme setup\|"$theme_bin" setup' "$postinst"; then
    pass "控制脚本 postinst 调用 huixin-theme setup"
else
    fail "控制脚本 postinst 调用 huixin-theme setup" "缺 postinst 或未调用 setup"
fi
if [ -f "$postinst" ] && ! grep -Ev '^[[:space:]]*#' "$postinst" | grep -Eq 'fcitx5|systemctl|pkill|killall'; then
    pass "postinst 不自动重启 fcitx5"
else
    fail "postinst 不自动重启 fcitx5" "postinst 里出现重启命令或文件缺失"
fi

# 包里自带的 huixin-theme 自检要用解包后的主题夹具跑通。
if HUIXIN_THEME_ROOT="$root_dir/usr/share/fcitx5/themes" \
    "$root_dir/usr/bin/huixin-theme" --selftest > "$theme_out" 2>&1; then
    theme_last=$(awk 'NF { line = $0 } END { print line }' "$theme_out")
    if [[ "$theme_last" =~ ^total=([0-9]+)\ pass=([0-9]+)\ fail=0$ ]] \
        && [ "${BASH_REMATCH[1]}" -ge 1 ] \
        && [ "${BASH_REMATCH[1]}" -eq "${BASH_REMATCH[2]}" ]; then
        pass "huixin-theme --selftest ($theme_last)"
    else
        fail "huixin-theme --selftest" "汇总行不符: ${theme_last:-<空>}"
    fi
else
    fail "huixin-theme --selftest" "退出码非零或无法运行"
fi

# 面板自检要带上皮肤跟随与菜单字段。
if "$root_dir/usr/bin/huixin-panel" --selftest > "$theme_out" 2>&1; then
    if grep -Eq '^selftest: config=ok lock=ok dbus=(ok|na) map=ok click_hides=[01] show_on_english=ok no_accept_focus=1 logo=ok emoji_grid=ok kaomoji=ok vkeyboard=ok theme_menu=ok skin_follow=ok logo_tint=ok logo_style=auto logo_px=24 alt_overlay=ok phrases_gui=ok icons=ok fullwidth_toggle=ok fullwidth_icon=ok pinyin_toggle=ok context_menu=ok logo_menu=ok toggle_zh_en=ok toggle_punct=ok skin_popup=ok panel_conf_roundtrip=ok user_emoji=ok custom_remove=ok custom_menu=ok custom_add=ok custom_add_menu=ok$' "$theme_out"; then
        pass "huixin-panel --selftest（选择器/软键盘/皮肤菜单/跟随/图标/右键菜单）"
    else
        fail "huixin-panel --selftest（选择器/软键盘/皮肤菜单/跟随/图标/右键菜单）" "输出字段不符"
    fi
else
    fail "huixin-panel --selftest（选择器/软键盘/皮肤菜单/跟随/图标/右键菜单）" "退出码非零或无法运行"
fi

# 设置中心自检要在解包后的包内二进制上跑通（offscreen）。
if "$root_dir/usr/bin/huixin-settings-ui" --selftest > "$theme_out" 2>&1; then
    settings_last=$(awk 'NF { line = $0 } END { print line }' "$theme_out")
    if [[ "$settings_last" =~ ^total=([0-9]+)\ pass=([0-9]+)\ fail=0$ ]] \
        && [ "${BASH_REMATCH[1]}" -ge 1 ] \
        && [ "${BASH_REMATCH[1]}" -eq "${BASH_REMATCH[2]}" ] \
        && grep -Fq $'PASS\tpalette\t' "$theme_out" \
        && grep -Fq $'PASS\tcustom-export-import\t' "$theme_out"; then
        pass "huixin-settings-ui --selftest ($settings_last)"
    else
        fail "huixin-settings-ui --selftest" "汇总行不符或缺 palette/custom-export-import 断言: ${settings_last:-<空>}"
    fi
else
    fail "huixin-settings-ui --selftest" "退出码非零或无法运行"
fi

# 自定义用户表工具自检：导出清空导入往返与 sha256 拒绝。
if "$root_dir/usr/bin/huixin-custom" --selftest > "$theme_out" 2>&1; then
    custom_last=$(awk 'NF { line = $0 } END { print line }' "$theme_out")
    if [[ "$custom_last" =~ ^total=([0-9]+)\ pass=([0-9]+)\ fail=0$ ]] \
        && [ "${BASH_REMATCH[1]}" -ge 1 ] \
        && [ "${BASH_REMATCH[1]}" -eq "${BASH_REMATCH[2]}" ] \
        && grep -Fq $'PASS\t导出清空导入往返一致\t' "$theme_out" \
        && grep -Fq $'PASS\tsha256 不匹配时拒绝\t' "$theme_out"; then
        pass "huixin-custom --selftest ($custom_last)"
    else
        fail "huixin-custom --selftest" "汇总行不符或缺往返/sha256 断言: ${custom_last:-<空>}"
    fi
else
    fail "huixin-custom --selftest" "退出码非零或无法运行"
fi

# 3. 用户态可执行
for f in huixin-replay huixin-probe huixin-session-probe \
         huixin-retop-probe huixin-unlearn-probe huixin-learn-probe \
         huixin-jianpin-probe huixin-xrep-probe \
         huixin-config-probe huixin-settings huixin-panel \
         huixin-phrases-gui huixin-settings-ui huixin-custom huixin-sync huixin-typos \
         huixin-dict huixin-import huixin-learn-report huixin-doctor \
         huixin-feedback; do
    if list_has "./usr/bin/$f"; then
        pass "包含 usr/bin/$f"
    else
        fail "包含 usr/bin/$f" "清单里没有"
    fi
done

# 开机自启文件，缺了会话里面板不会自己起来。
if list_has "./etc/xdg/autostart/huixin-panel.desktop"; then
    pass "包含 etc/xdg/autostart/huixin-panel.desktop"
else
    fail "包含 etc/xdg/autostart/huixin-panel.desktop" "清单里没有"
fi

# 短语编辑器要可执行，设置中心与独立入口都能用。
if [ -x "$root_dir/usr/bin/huixin-phrases-gui" ]; then
    pass "usr/bin/huixin-phrases-gui 可执行"
else
    fail "usr/bin/huixin-phrases-gui 可执行" "没有该文件或没有执行位"
fi

# 设置中心要可执行，悬浮条「设置」按钮直接调它。
if [ -x "$root_dir/usr/bin/huixin-settings-ui" ]; then
    pass "usr/bin/huixin-settings-ui 可执行"
else
    fail "usr/bin/huixin-settings-ui 可执行" "没有该文件或没有执行位"
fi

# 自定义用户表导出导入工具要可执行，设置中心按钮直接调它。
if [ -x "$root_dir/usr/bin/huixin-custom" ]; then
    pass "usr/bin/huixin-custom 可执行"
else
    fail "usr/bin/huixin-custom 可执行" "没有该文件或没有执行位"
fi

# 短语编辑器桌面入口，缺了应用菜单里找不到。
if list_has "./usr/share/applications/huixin-phrases-gui.desktop"; then
    pass "包含 usr/share/applications/huixin-phrases-gui.desktop"
else
    fail "包含 usr/share/applications/huixin-phrases-gui.desktop" "清单里没有"
fi

# 4. 六档图标，解包后的尺寸要对得上目录名
for size in 16 22 24 48 128 256; do
    icon="./usr/share/icons/hicolor/${size}x${size}/apps/huixin.png"
    if ! list_has "$icon"; then
        fail "图标 ${size}x${size}" "清单里没有 $icon"
        continue
    fi
    png="$root_dir/usr/share/icons/hicolor/${size}x${size}/apps/huixin.png"
    dims=$(file "$png")
    if [[ "$dims" == *" ${size} x ${size},"* ]]; then
        pass "图标 ${size}x${size}"
    else
        fail "图标 ${size}x${size}" "尺寸不符: $dims"
    fi
done

# 深色主题悬浮条用的亮色 logo，三档小尺寸都在。
for size in 16 22 24; do
    icon="./usr/share/icons/hicolor/${size}x${size}/apps/huixin-bright-${size}.png"
    if ! list_has "$icon"; then
        fail "亮色图标 ${size}x${size}" "清单里没有 $icon"
        continue
    fi
    png="$root_dir/usr/share/icons/hicolor/${size}x${size}/apps/huixin-bright-${size}.png"
    dims=$(file "$png")
    if [[ "$dims" == *" ${size} x ${size},"* ]]; then
        pass "亮色图标 ${size}x${size}"
    else
        fail "亮色图标 ${size}x${size}" "尺寸不符: $dims"
    fi
done

# 5. 配置文件内容
addon_conf="$root_dir/usr/share/fcitx5/addon/huixin.conf"
if [ -f "$addon_conf" ] && grep -qx 'Library=libhuixin' "$addon_conf"; then
    pass "addon Library=libhuixin"
else
    fail "addon Library=libhuixin" "插件会按 <值>.so 找库，写成 huixin 会加载失败"
fi
if [ -f "$addon_conf" ] && grep -qx 'Configurable=True' "$addon_conf"; then
    pass "addon conf Configurable=True"
else
    fail "addon conf Configurable=True" "文件缺失或没有该行"
fi

im_conf="$root_dir/usr/share/fcitx5/inputmethod/huixin.conf"
if [ -f "$im_conf" ] && grep -qx 'Icon=huixin' "$im_conf"; then
    pass "inputmethod conf Icon=huixin"
else
    fail "inputmethod conf Icon=huixin" "文件缺失或没有该行"
fi

# 6. 依赖关系
depends=$(dpkg-deb -f "$deb" Depends 2>/dev/null || true)
if echo "$depends" | grep -Eq '(^|, *)fcitx5( |,|$)'; then
    pass "Depends 含 fcitx5"
else
    fail "Depends 含 fcitx5" "实际 ${depends:-<空>}"
fi

if echo "$depends" | grep -Eq '(^|, *)libfcitx5config6( |,|$)'; then
    pass "Depends 含 libfcitx5config6"
else
    fail "Depends 含 libfcitx5config6" "实际 ${depends:-<空>}"
fi

recommends=$(dpkg-deb -f "$deb" Recommends 2>/dev/null || true)
if echo "$recommends" | grep -Eq '(^|, *)fcitx5-config-qt( |,|$)'; then
    pass "Recommends 含 fcitx5-config-qt"
else
    fail "Recommends 含 fcitx5-config-qt" "实际 ${recommends:-<空>}"
fi

# 7. 许可证
copyright="$root_dir/usr/share/doc/huixin-ime/copyright"
if [ -s "$copyright" ]; then
    pass "存在 usr/share/doc/huixin-ime/copyright"
else
    fail "存在 usr/share/doc/huixin-ime/copyright" "文件缺失或为空"
fi

echo "total=$total pass=$((total - failures)) fail=$failures"

if [ "$failures" -ne 0 ]; then
    exit 1
fi
exit 0
