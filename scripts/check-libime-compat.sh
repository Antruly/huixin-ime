#!/usr/bin/env bash
# libime 22.04 兼容守门：candidateFullPinyin 只许走只收下标的包装。
# 22.04 的 libime 没有 candidateFullPinyin(const SentenceResult &) 重载，
# 直调会在 CI 的 ubuntu-22.04 上编译失败。本机头文件较新，只能靠这条守门提前拦住。
set -euo pipefail
cd "$(dirname "$0")/.."

pattern='candidateFullPinyin\('

# 包装定义那一行是唯一放行点：形如 return context.candidateFullPinyin(index);
is_wrapper_line() {
    local line=$1
    [[ $line == *return* && $line == *'candidateFullPinyin(index)'* ]]
}

# 把 grep 命中拆成「文件:行:内容」，内容取第二个冒号之后。
hit_content() {
    local rest=${1#*:}
    printf '%s' "${rest#*:}"
}

scan() {
    local roots=("$@")
    local fail=0 hit content
    while IFS= read -r hit; do
        [ -n "$hit" ] || continue
        content=$(hit_content "$hit")
        if is_wrapper_line "$content"; then
            continue
        fi
        printf 'libime-compat: %s\n' "$hit" >&2
        fail=1
    done < <(grep -rn --include='*.h' --include='*.cpp' -E "$pattern" "${roots[@]}" \
        | grep -vE ':[0-9]+:[[:space:]]*//' || true)
    return "$fail"
}

selftest() {
    local root="build/libime-compat-selftest.$$"
    local total=0 pass=0 out code
    rm -rf "$root"
    mkdir -p "$root"

    write_clean() { printf '%s\n' 'auto p = candidateFullPinyinAt(context, origin);' > "$1"; }
    write_bad() { printf '%s\n' 'x.candidateFullPinyin(results[i]);' > "$1"; }
    write_comment() { printf '%s\n' '// 旧写法：x.candidateFullPinyin(results[i]);' > "$1"; }

    # 1. 干净夹具：通过。
    total=$((total + 1))
    write_clean "$root/clean.cpp"
    out=$(./scripts/check-libime-compat.sh "$root" 2>&1) && code=0 || code=$?
    if [ "$code" -eq 0 ] && [[ $out == *'libime-compat: ok'* ]]; then
        pass=$((pass + 1))
        printf 'selftest: clean ok\n'
    else
        printf 'selftest: clean FAIL exit=%s out=%s\n' "$code" "$out" >&2
    fi

    # 2. 坏夹具：直调必须被拦下。
    total=$((total + 1))
    rm -f "$root/clean.cpp"
    write_bad "$root/bad.cpp"
    out=$(./scripts/check-libime-compat.sh "$root" 2>&1) && code=0 || code=$?
    if [ "$code" -eq 1 ] && [[ $out == *'/bad.cpp:'* ]] \
        && [[ $out != *'libime-compat: ok'* ]]; then
        pass=$((pass + 1))
        printf 'selftest: bad ok，拦下原文：\n%s\n' \
            "$(printf '%s\n' "$out" | grep -F '/bad.cpp:' || true)"
    else
        printf 'selftest: bad FAIL exit=%s out=%s\n' "$code" "$out" >&2
    fi

    # 3. 注释夹具：整行注释里提到不算。
    total=$((total + 1))
    rm -f "$root/bad.cpp"
    write_comment "$root/comment.cpp"
    out=$(./scripts/check-libime-compat.sh "$root" 2>&1) && code=0 || code=$?
    if [ "$code" -eq 0 ] && [[ $out == *'libime-compat: ok'* ]]; then
        pass=$((pass + 1))
        printf 'selftest: comment ok\n'
    else
        printf 'selftest: comment FAIL exit=%s out=%s\n' "$code" "$out" >&2
    fi

    rm -rf "$root"
    printf 'total=%s pass=%s\n' "$total" "$pass"
    [ "$pass" -eq "$total" ]
}

if [ "${1:-}" = "--selftest" ]; then
    selftest
    exit $?
fi

roots=("$@")
if [ ${#roots[@]} -eq 0 ]; then
    roots=(src tools)
fi
for root in "${roots[@]}"; do
    if [ ! -d "$root" ]; then
        printf 'libime-compat: 目录不存在: %s\n' "$root" >&2
        exit 2
    fi
done

if scan "${roots[@]}"; then
    printf 'libime-compat: ok\n'
    exit 0
fi

printf 'libime-compat: 失败——candidateFullPinyin 只许经 candidateFullPinyinAt 调用\n' >&2
exit 1
