#!/usr/bin/env bash
# 统一构建入口：本机没有装 fcitx5 开发包时，退回 ~/.local/opt/huixin-deps 里的本地前缀。
# CI 上会走真正的系统包，不需要这个前缀。
set -euo pipefail
cd "$(dirname "$0")/.."

prefix_args=()
if pkg-config --exists Fcitx5Core 2>/dev/null; then
  echo "[build] 使用系统 fcitx5 开发包"
elif [ -d "${HOME}/.local/opt/huixin-deps/usr/lib/x86_64-linux-gnu/cmake/Fcitx5Core" ]; then
  echo "[build] 使用本地前缀 ${HOME}/.local/opt/huixin-deps/usr"
  prefix_args=(-DCMAKE_PREFIX_PATH="${HOME}/.local/opt/huixin-deps/usr")
else
  echo "[build] 找不到 Fcitx5Core 开发文件：装 libfcitx5core-dev，或准备本地前缀" >&2
  exit 2
fi

./scripts/check-libime-compat.sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr "${prefix_args[@]}"
cmake --build build --parallel "$(nproc)"

if [ "${1:-}" = "--deb" ]; then
  (cd build && cpack -G DEB)
  ls -1 build/*.deb
fi
