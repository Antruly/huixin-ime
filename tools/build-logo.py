#!/usr/bin/env python3
"""从 assets/source/huixin-logo.svg 派生各个配色与尺寸版本。

源文件是 Illustrator 导出的三类路径：
  .st0  白色笔画（心）
  .st1  渐变底（圆角方块）
  .st2  红色心
本脚本只换颜色、加描边、去底，几何一律不动。
"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "assets/source/huixin-logo.svg"
OUT = ROOT / "assets/icons"

INK_TOP, INK_MID, INK_BOT = "#2B3442", "#171E28", "#0A0E14"
XUAN, ZHU = "#F4EEE2", "#C9492F"
PAPER, INK_TEXT = "#F7F1E6", "#20263A"

raw = SRC.read_text()

def variant(bg_top, bg_mid, bg_bot, stroke, heart, stroke_width=0, bg=True):
    s = raw
    # 渐变底：两段色换成目标色
    s = s.replace('#2F3B5B', bg_top).replace('#202844', bg_mid)
    # 笔画
    s = s.replace('.st0{fill:#FFFFFF;}', '.st0{fill:%s;}' % stroke)
    # 心
    s = s.replace('.st2{fill:#BF1A20;}', '.st2{fill:%s;}' % heart)
    if stroke_width:
        # 小尺寸光学修正：给笔画加同色描边，轮廓不变粗一圈
        s = s.replace('<g>', '<g stroke="%s" stroke-width="%d" stroke-linejoin="round">' % (stroke, stroke_width), 1)
    if not bg:
        # 去底：把渐变底那条路径整段删掉
        s = re.sub(r'<path class="st1"[^>]*/>', '', s, flags=re.S)
        s = re.sub(r'<linearGradient id="SVGID_1_".*?</linearGradient>', '', s, flags=re.S)
        s = s.replace('.st1{fill:url(#SVGID_1_);}', '')
    return s

def write(name, svg):
    (OUT / name).write_text(svg)
    print(name, len(svg))

# 1 主图标：墨底 + 宣白 + 朱心
write("huixin.svg", variant(INK_TOP, INK_MID, INK_BOT, XUAN, ZHU))
# 2 小尺寸：笔画加粗（2267 画布下 44 约等于 2px@24）
write("huixin-small.svg", variant(INK_TOP, INK_MID, INK_BOT, XUAN, ZHU, stroke_width=120))
# 3 朱砂底：印面风，笔画象牙白，心用墨色（红压红看不见）
write("huixin-seal.svg", variant("#D2503A", "#BF1A20", "#BF1A20", PAPER, PAPER))
# 4 亮朱：更亮的一档朱砂
write("huixin-bright.svg", variant("#E85C3E", "#C9391F", "#C9391F", PAPER, PAPER))
# 5 浅底：给浅色界面
write("huixin-light.svg", variant(PAPER, PAPER, PAPER, INK_TEXT, ZHU))
# 6 单色（去底）
mono = variant(INK_TOP, INK_MID, INK_BOT, "currentColor", "currentColor", bg=False)
write("huixin-mono.svg", mono)
write("huixin-mono-small.svg", variant(INK_TOP, INK_MID, INK_BOT, "currentColor", "currentColor", stroke_width=110, bg=False))
