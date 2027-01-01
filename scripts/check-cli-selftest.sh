#!/usr/bin/env bash
# 用户态 CLI 统一冒烟：逐个跑各工具的 --version / --version --json / --selftest / --help / 未知参数。
# 用法：scripts/check-cli-selftest.sh [构建目录]
# 退出码：0 全过，1 有 FAIL，2 用法错误。

usage() {
    echo "用法: scripts/check-cli-selftest.sh [构建目录]"
    echo "  依次运行各用户态 CLI 的 --version / --version --json / --selftest / --help / 未知参数。"
    echo "  构建目录缺省为 build（相对仓库根）。"
}

cd "$(dirname "$0")/.." || exit 2

case "${1:-}" in
    -h|--help)
        if [ "$#" -ne 1 ]; then
            usage >&2
            exit 2
        fi
        usage
        exit 0
        ;;
esac

if [ "$#" -gt 1 ]; then
    usage >&2
    exit 2
fi

build_dir=${1:-build}
version=$(tr -d '[:space:]' < VERSION)

tmp=$(mktemp -d)
cleanup() {
    rm -rf "$tmp"
}
trap cleanup EXIT

export XDG_DATA_HOME="$tmp/data"
export XDG_CONFIG_HOME="$tmp/config"
mkdir -p "$XDG_DATA_HOME" "$XDG_CONFIG_HOME"

out_file="$tmp/out.txt"
err_file="$tmp/err.txt"

total=0
pass=0
fail=0

record_pass() {
    total=$((total + 1))
    pass=$((pass + 1))
    echo "PASS $1"
}

record_fail() {
    total=$((total + 1))
    fail=$((fail + 1))
    echo "FAIL $1 ($2)"
}

tools=(
    huixin-settings
    huixin-theme
    huixin-dict
    huixin-typos
    huixin-import
    huixin-learn-report
    huixin-doctor
    huixin-feedback
    huixin-replay
    huixin-probe
    huixin-custom
    huixin-sync
    huixin-phrases-gui
    huixin-settings-ui
    huixin-panel
)

for tool in "${tools[@]}"; do
    bin="$build_dir/$tool"

    if [ ! -e "$bin" ]; then
        record_fail "$tool --version" "缺少二进制"
        record_fail "$tool --version --json" "缺少二进制"
        record_fail "$tool --selftest" "缺少二进制"
        record_fail "$tool --help" "缺少二进制"
        record_fail "$tool 未知参数" "缺少二进制"
        continue
    fi
    if [ ! -x "$bin" ]; then
        record_fail "$tool --version" "不可执行"
        record_fail "$tool --version --json" "不可执行"
        record_fail "$tool --selftest" "不可执行"
        record_fail "$tool --help" "不可执行"
        record_fail "$tool 未知参数" "不可执行"
        continue
    fi

    # --version：rc=0，stdout 恰为 "<工具名> <VERSION>" 一行。
    "$bin" --version > "$out_file" 2> "$err_file"
    rc=$?
    got=$(cat "$out_file")
    expected="$tool $version"
    if [ "$rc" -ne 0 ]; then
        record_fail "$tool --version" "rc=$rc"
    elif [ "$got" != "$expected" ]; then
        record_fail "$tool --version" "输出不符: ${got:-<空>}"
    elif [ "$(wc -l < "$out_file")" -gt 1 ]; then
        record_fail "$tool --version" "输出不是一行"
    else
        record_pass "$tool --version ($got)"
    fi

    # --version --json：rc=0，stderr 空，stdout 恰为单行 {"version":"<VERSION>"}。
    "$bin" --version --json > "$out_file" 2> "$err_file"
    rc=$?
    got=$(cat "$out_file")
    expected="{\"version\":\"$version\"}"
    if [ "$rc" -ne 0 ]; then
        record_fail "$tool --version --json" "rc=$rc"
    elif [ -s "$err_file" ]; then
        record_fail "$tool --version --json" "stderr 非空"
    elif [ "$got" != "$expected" ]; then
        record_fail "$tool --version --json" "输出不符: ${got:-<空>}"
    elif [ "$(wc -l < "$out_file")" -gt 1 ]; then
        record_fail "$tool --version --json" "输出不是一行"
    else
        record_pass "$tool --version --json ($got)"
    fi

    # --selftest：rc=0，末个非空行是自洽的汇总行。
    "$bin" --selftest > "$out_file" 2> "$err_file"
    rc=$?
    last=$(awk 'NF { line = $0 } END { print line }' "$out_file")
    if [ "$rc" -ne 0 ]; then
        record_fail "$tool --selftest" "rc=$rc"
    elif [[ ! "$last" =~ ^(selftest: )?total=([0-9]+)\ pass=([0-9]+)\ fail=0$ ]]; then
        record_fail "$tool --selftest" "汇总行不符: ${last:-<空>}"
    else
        t=${BASH_REMATCH[2]}
        p=${BASH_REMATCH[3]}
        if [ "$t" -lt 1 ]; then
            record_fail "$tool --selftest" "total=$t 小于 1"
        elif [ "$t" -ne "$p" ]; then
            record_fail "$tool --selftest" "total=$t 与 pass=$p 不一致"
        else
            record_pass "$tool --selftest ($last)"
        fi

        # 关键工具的 --selftest 还要覆盖本单新增断言与字段。
        if [ "$tool" = "huixin-theme" ]; then
            missing=""
            for expect in \
                $'PASS\tsetup 干净配置写 Theme 与 Font' \
                $'PASS\tsetup 备份原值正确' \
                $'PASS\tsetup 已有不同 Theme 不覆盖' \
                $'PASS\ton 写 Theme 与 Font 并保留其它键与段序' \
                $'PASS\toff 恢复 Theme 与 Font' \
                $'PASS\t备份文件内容正确（Theme 与 Font 两键）'; do
                if ! grep -Fqx -- "$expect" "$out_file"; then
                    missing=$expect
                    break
                fi
            done
            if [ -z "$missing" ]; then
                record_pass "huixin-theme 新断言（Theme+Font 写入/还原/不覆盖/备份）"
            else
                record_fail "huixin-theme 新断言（Theme+Font 写入/还原/不覆盖/备份）" "缺少: $missing"
            fi
        fi
        if [ "$tool" = "huixin-panel" ]; then
            if grep -Eq '^selftest: config=ok lock=ok dbus=(ok|na) map=ok click_hides=[01] show_on_english=ok no_accept_focus=1 logo=ok emoji_grid=ok kaomoji=ok vkeyboard=ok theme_menu=ok skin_follow=ok logo_tint=ok logo_style=auto logo_px=24 alt_overlay=ok phrases_gui=ok icons=ok fullwidth_toggle=ok fullwidth_icon=ok pinyin_toggle=ok context_menu=ok logo_menu=ok toggle_zh_en=ok toggle_punct=ok skin_popup=ok panel_conf_roundtrip=ok user_emoji=ok custom_remove=ok custom_menu=ok custom_add=ok custom_add_menu=ok$' "$out_file"; then
                record_pass "huixin-panel 新字段（emoji_grid/kaomoji/vkeyboard/theme_menu/skin_follow/logo_tint/logo_px/phrases_gui/icons/fullwidth_toggle/fullwidth_icon/context_menu）"
            else
                record_fail "huixin-panel 新字段（emoji_grid/kaomoji/vkeyboard/theme_menu/skin_follow/logo_tint/logo_px/phrases_gui/icons/fullwidth_toggle/fullwidth_icon/context_menu）" "字段缺失或旧字段变化"
            fi
        fi
        if [ "$tool" = "huixin-settings-ui" ]; then
            if grep -Fq $'PASS\tpalette\t' "$out_file"; then
                record_pass "huixin-settings-ui 新断言（palette 六套主题 QSS 与 theme.conf 一致）"
            else
                record_fail "huixin-settings-ui 新断言（palette 六套主题 QSS 与 theme.conf 一致）" "缺少 PASS palette"
            fi
            if grep -Fq $'PASS\tcustom-export-import\t' "$out_file"; then
                record_pass "huixin-settings-ui 新断言（自定义表导出清空导入往返与 sha256 拒绝）"
            else
                record_fail "huixin-settings-ui 新断言（自定义表导出清空导入往返与 sha256 拒绝）" "缺少 PASS custom-export-import"
            fi
        fi
        if [ "$tool" = "huixin-custom" ]; then
            if grep -Fq $'PASS\t导出清空导入往返一致\t' "$out_file" \
                && grep -Fq $'PASS\tsha256 不匹配时拒绝\t' "$out_file"; then
                record_pass "huixin-custom 新断言（导出清空导入往返与 sha256 拒绝）"
            else
                record_fail "huixin-custom 新断言（导出清空导入往返与 sha256 拒绝）" "缺少往返或 sha256 断言"
            fi
        fi
        if [ "$tool" = "huixin-sync" ]; then
            if grep -Fq $'PASS\tcustom 三表导出清空导入往返一致' "$out_file" \
                && grep -Fq $'PASS\tcustom 三表 pull 与 sha256 不匹配拒绝' "$out_file"; then
                record_pass "huixin-sync 新断言（自定义三表往返与 sha256 拒绝）"
            else
                record_fail "huixin-sync 新断言（自定义三表往返与 sha256 拒绝）" "缺少 custom 往返或 sha256 断言"
            fi
        fi
        if [ "$tool" = "huixin-phrases-gui" ]; then
            if grep -Fq 'PASS palette ' "$out_file"; then
                record_pass "huixin-phrases-gui 新断言（palette 调色板生成 QSS）"
            else
                record_fail "huixin-phrases-gui 新断言（palette 调色板生成 QSS）" "缺少 PASS palette"
            fi
        fi
    fi

    # --help：rc=0，stdout 首行以「用法: 」开头，含退出码行，stderr 为空。
    "$bin" --help > "$out_file" 2> "$err_file"
    rc=$?
    first=$(head -n 1 "$out_file")
    if [ "$rc" -ne 0 ]; then
        record_fail "$tool --help" "rc=$rc"
    elif ! grep -q '^用法: ' "$out_file"; then
        record_fail "$tool --help" "stdout 无用法"
    elif ! grep -q '退出码: ' "$out_file"; then
        record_fail "$tool --help" "帮助无退出码行"
    elif [ -s "$err_file" ]; then
        record_fail "$tool --help" "stderr 非空"
    else
        record_pass "$tool --help ($first)"
    fi

    # 未知参数：rc=2，stdout 为空，stderr 非空。
    "$bin" --no-such-flag > "$out_file" 2> "$err_file"
    rc=$?
    if [ "$rc" -ne 2 ]; then
        record_fail "$tool 未知参数" "rc=$rc"
    elif [ -s "$out_file" ]; then
        record_fail "$tool 未知参数" "stdout 非空"
    elif [ ! -s "$err_file" ]; then
        record_fail "$tool 未知参数" "stderr 空"
    else
        record_pass "$tool 未知参数 (rc=2)"
    fi
done

echo "total=$total pass=$pass fail=$fail"

if [ "$fail" -ne 0 ]; then
    exit 1
fi
exit 0
