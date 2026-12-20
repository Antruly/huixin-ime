#!/usr/bin/env bash
# 跨平台编译闸门：只构建 core + platform + 探针，不找 fcitx5 / Qt5。
# 用法：scripts/check-core-only.sh
# 退出码：0 全过，1 构建或探针失败。
set -euo pipefail
cd "$(dirname "$0")/.."

prefix_args=()
if [ -d "${HOME}/.local/opt/huixin-deps/usr/lib/x86_64-linux-gnu/cmake/LibIMECore" ] \
    && ! pkg-config --exists LibIMECore 2>/dev/null; then
    echo "[core-only] 使用本地前缀 ${HOME}/.local/opt/huixin-deps/usr"
    prefix_args=(-DCMAKE_PREFIX_PATH="${HOME}/.local/opt/huixin-deps/usr")
fi

cmake -S . -B build-core -DCMAKE_BUILD_TYPE=Release \
      -DHUIXIN_CORE_ONLY=ON "${prefix_args[@]}"
cmake --build build-core --parallel "$(nproc)"

if find build-core -maxdepth 2 -name 'libhuixin.so*' | grep -q .; then
    echo "[core-only] 失败：core-only 构建里出现了 libhuixin.so" >&2
    exit 1
fi

run_probe() {
    echo "[core-only] $1"
    "./build-core/$1" "${@:2}"
}

run_probe huixin-money-probe
run_probe huixin-paging-probe
run_probe huixin-actions-probe
run_probe huixin-money-key-probe
run_probe huixin-selection-probe
run_probe huixin-key-probe
run_probe huixin-config-probe --cases tests/config/cases.tsv
run_probe huixin-split-probe
run_probe huixin-unlearn-probe

echo "[core-only] ok"
