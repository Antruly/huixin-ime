#!/usr/bin/env bash
# 用无头 Chrome 把 SVG 渲染成指定尺寸的 PNG（无外部依赖，透明背景保留）
# 用法: render-icon.sh <input.svg> <output.png> <size>
set -euo pipefail
svg="$1"; out="$2"; size="$3"
tmp="$(mktemp -d)"
cat > "$tmp/render.html" <<HTML
<!doctype html><meta charset="utf-8">
<style>html,body{margin:0;padding:0;background:transparent;overflow:hidden}
img{display:block;width:${size}px;height:${size}px}</style>
<img src="file://$(realpath "$svg")">
HTML
google-chrome --headless=new --disable-gpu --hide-scrollbars --no-sandbox \
  --default-background-color=00000000 \
  --force-device-scale-factor=1 \
  --window-size="${size},${size}" \
  --screenshot="$out" "file://$tmp/render.html" >/dev/null 2>&1
rm -rf "$tmp"
