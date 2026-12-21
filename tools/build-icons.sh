#!/usr/bin/env bash
# 重新生成全套 PNG
set -euo pipefail
cd "$(dirname "$0")/.."
I=assets/icons
mkdir -p "$I/png"
for s in 16 22 24 32; do ./tools/render-icon.sh "$I/huixin-small.svg" "$I/png/huixin-$s.png" "$s"; done
for s in 48 64 128 256 512 1024; do ./tools/render-icon.sh "$I/huixin.svg" "$I/png/huixin-$s.png" "$s"; done
for s in 16 22 24; do ./tools/render-icon.sh "$I/huixin-mono-small.svg" "$I/png/huixin-mono-$s.png" "$s"; done
# 面板 logo 按主题着色用：96px 无色剪影，覆盖 24 逻辑像素 × 4 倍 DPR。
./tools/render-icon.sh "$I/huixin-mono-small.svg" "$I/png/huixin-mono-96.png" 96
for s in 16 22 24; do ./tools/render-icon.sh "$I/huixin-bright.svg" "$I/png/huixin-bright-$s.png" "$s"; done
echo "icons rebuilt: $(ls "$I/png" | wc -l) files"
