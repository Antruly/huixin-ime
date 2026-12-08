# 生成标志用的「心」字形轮廓（仅开发用）
# 依赖 fonttools：python3 -m pip install fonttools
# 输出 JSON 供设计时使用；最终 SVG 已提交在 assets/icons/，构建不依赖字体
import json, sys
from fontTools.ttLib import TTCollection
from fontTools.pens.recordingPen import RecordingPen
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.transformPen import TransformPen

def pick(path, want):
    for f in TTCollection(path).fonts:
        if want in f['name'].getDebugName(4) or want in f['name'].getDebugName(1):
            return f

face = pick('/usr/share/fonts/truetype/arphic/ukai.ttc', 'AR PL UKai CN')
gname = face.getBestCmap()[ord('心')]
rp = RecordingPen(); face.getGlyphSet()[gname].draw(rp)
cs, cur = [], []
for op, args in rp.value:
    if op == 'moveTo':
        if cur: cs.append(cur)
        cur = [(op, args)]
    elif op == 'closePath':
        cur.append((op, args)); cs.append(cur); cur = []
    else:
        cur.append((op, args))
if cur: cs.append(cur)

def bbox(c):
    bp = BoundsPen(None); r = RecordingPen(); r.value = c; r.replay(bp); return bp.bounds

boxes = [bbox(c) for c in cs]
x0 = min(b[0] for b in boxes); y0 = min(b[1] for b in boxes)
x1 = max(b[2] for b in boxes); y1 = max(b[3] for b in boxes)
S = 600.0/max(x1-x0, y1-y0); CX, CY = 512, 512
tx = lambda x: CX + (x-(x0+x1)/2)*S
ty = lambda y: CY - (y-(y0+y1)/2)*S

areas = [(b[2]-b[0])*(b[3]-b[1]) for b in boxes]
cands = [i for i in range(len(boxes)) if areas[i] < 0.55*max(areas)]
dot_i = max(cands, key=lambda i: boxes[i][3])

paths = []
for i, c in enumerate(cs):
    if i == dot_i: continue
    r = RecordingPen(); r.value = c
    sp = SVGPathPen(None)
    r.replay(TransformPen(sp, (S, 0, 0, -S, tx(0), ty(0))))
    paths.append(sp.getCommands())

b = boxes[dot_i]
cx, cy = tx((b[0]+b[2])/2), ty((b[1]+b[3])/2)
hw, hh = (b[2]-b[0])*S*0.78, (b[3]-b[1])*S*0.74

HEART_PTS = [(512,940),(350,826),(280,700),(280,606),(280,514),(344,456),(426,456),(476,456),(504,486),(512,506),
             (520,486),(548,456),(598,456),(680,456),(744,514),(744,606),(744,700),(674,826),(512,940)]
P = [(cx + (p[0]-512)/464*hw, cy + (p[1]-698)/484*hh) for p in HEART_PTS]
f = lambda p: "%.1f %.1f" % p
seg = ["M " + f(P[0])]
i = 1
while i + 2 < len(P):
    seg.append("C " + " ".join(f(P[j]) for j in (i, i+1, i+2))); i += 3
heart = " ".join(seg) + " Z"

json.dump({'paths': paths, 'heart': heart, 'cx': round(cx), 'cy': round(cy), 'w': round(hw), 'h': round(hh)},
          open('/tmp/icon6/ukai.json','w'))
print('paths', len(paths), 'heart at', round(cx), round(cy), round(hw), round(hh))
