#!/usr/bin/env bash
# core 纯度检查：src/core/ 只许依赖标准库与 libime。
# 只报代码行：注释里提到 Linux 路径不算违规。
set -euo pipefail
cd "$(dirname "$0")/.."

fail=0

report() {
    printf 'core-purity: %s\n' "$1" >&2
    fail=1
}

# 去掉整行注释，剩下的才检查。
code_hits() {
    local pattern=$1
    grep -rn --include='*.h' --include='*.cpp' -E "$pattern" src/core \
        | grep -vE ':[0-9]+:[[:space:]]*//' || true
}

# 1. 不许 include fcitx5 的任何头文件。
while IFS= read -r hit; do
    report "fcitx 头文件: $hit"
done < <(code_hits '#[[:space:]]*include[[:space:]]*[<"]fcitx')

# 2. 不许直接读 HOME / 拼家目录 / 写死系统路径。
while IFS= read -r hit; do
    report "环境变量或系统路径: $hit"
done < <(code_hits 'getenv\("HOME"\)|getenv\("XDG_|"/usr/|"/home/|\$HOME')

if [ "$fail" -ne 0 ]; then
    printf 'core-purity: 失败\n' >&2
    exit 1
fi

printf 'core-purity: ok\n'
