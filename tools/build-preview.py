#!/usr/bin/env python3
"""把 SVG 内联进预览页（避免相对路径在聊天 widget 里失效）。"""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parent.parent
ICONS = ROOT / "assets" / "icons"


def inline(name: str, cls: str, size: str, uid: str) -> str:
    svg = (ICONS / name).read_text(encoding="utf-8")
    svg = svg.replace('width="1024" height="1024"', f'class="{cls}" width="{size}" height="{size}"', 1)
    # 渐变 id 去重
    for gid in re.findall(r'id="([^"]+)"', svg):
        svg = svg.replace(f'id="{gid}"', f'id="{gid}-{uid}"')
        svg = svg.replace(f'url(#{gid})', f'url(#{gid}-{uid})')
    return svg


def main() -> None:
    sizes = [(128, "big"), (64, "big"), (48, "big"), (32, "small"), (24, "small"), (16, "small")]
    row = "\n".join(
        f'<figure>{inline("huixin.svg" if v == "big" else "huixin-small.svg", "ic", str(s), f"s{s}")}'
        f"<figcaption>{s}</figcaption></figure>"
        for s, v in sizes
    )
    seal = inline("huixin-seal.svg", "ic", "120", "seal")
    mono = inline("huixin-mono.svg", "ic mono", "120", "mono")

    html = f"""<!doctype html>
<meta charset="utf-8">
<title>会心 · 品牌图标</title>
<style>
  * {{ box-sizing: border-box; }}
  body {{ color: var(--foreground); font-family: inherit; font-size: 14px; }}
  .wrap {{ max-width: 900px; }}
  h1 {{ font-size: 30px; margin: 0; letter-spacing: .08em; font-weight: 600; }}
  .sub {{ color: var(--muted-foreground); margin: 6px 0 0; font-size: 13px; }}
  header {{ display: flex; gap: 22px; align-items: center; padding: 4px 0 22px; border-bottom: 1px solid var(--border); }}
  header .ic {{ flex: none; border-radius: 22%; }}
  h2 {{ font-size: 13px; font-weight: 600; color: var(--muted-foreground); letter-spacing: .12em;
        margin: 26px 0 12px; text-transform: uppercase; }}
  .row {{ display: flex; gap: 26px; align-items: flex-end; flex-wrap: wrap; }}
  figure {{ margin: 0; text-align: center; height: 168px; display: flex; flex-direction: column;
            justify-content: flex-end; align-items: center; }}
  figcaption {{ font-size: 11px; color: var(--muted-foreground); margin-top: 8px; font-variant-numeric: tabular-nums; }}
  .ic {{ display: block; border-radius: 22.7%; }}
  .strips {{ display: grid; grid-template-columns: 1fr 1fr; gap: 12px; }}
  .strip {{ border-radius: 14px; border: 1px solid var(--border); padding: 22px; display: flex;
            gap: 20px; align-items: center; justify-content: center; }}
  .light {{ background: #FAF7F1; }}
  .dark {{ background: #343A43; }}
  .dark .ic {{ outline: 1px solid rgba(255,255,255,.22); outline-offset: 0; }}
  .mono-light {{ color: #14181F; }}
  .mono-dark {{ color: #F4EEE2; }}
  .pal {{ display: grid; grid-template-columns: repeat(6, minmax(0, 1fr)); gap: 10px; }}
  .palfig {{ margin: 0; height: auto; display: block; }}
  .sw {{ border-radius: 10px; height: 64px; border: 1px solid var(--border); }}
  .palfig span {{ display: block; margin-top: 7px; font-size: 12px; color: var(--foreground); opacity: .72;
                  font-variant-numeric: tabular-nums; letter-spacing: .02em; }}
  .vars {{ display: flex; gap: 22px; align-items: center; flex-wrap: wrap; }}
  .vars figure, .vars .cap {{ margin: 0; height: auto; display: block; }}
  .cap {{ font-size: 12px; color: var(--muted-foreground); }}
  ul {{ margin: 8px 0 0; padding-left: 18px; color: var(--muted-foreground); line-height: 1.8; font-size: 13px; }}
  code {{ background: var(--card); padding: 1px 5px; border-radius: 4px; font-size: 12px; }}
</style>
<div class="wrap">
  <header>
    {inline("huixin.svg", "ic", "96", "hero")}
    <div>
      <h1>会心</h1>
      <p class="sub">huixin IME　·　把删掉的字，捡回来。</p>
      <p class="sub">楷体的一个「心」字，上点是一颗心；字下面一条输入行——在这儿打字。</p>
    </div>
  </header>

  <h2>尺寸</h2>
  <div class="row">{row}</div>

  <h2>浅色 / 深色</h2>
  <div class="strips">
    <div class="strip light">
      {inline("huixin.svg", "ic", "56", "l1")}
      {inline("huixin-small.svg", "ic", "24", "l2")}
      {inline("huixin-mono-small.svg", "ic mono-light", "22", "l3")}
    </div>
    <div class="strip dark">
      {inline("huixin.svg", "ic", "56", "d1")}
      {inline("huixin-small.svg", "ic", "24", "d2")}
      {inline("huixin-mono-small.svg", "ic mono-dark", "22", "d3")}
    </div>
  </div>

  <h2>颜色</h2>
  <div class="pal">
    <figure class="palfig"><div class="sw" style="background:#0A0E14"></div><span>#0A0E14</span></figure>
    <figure class="palfig"><div class="sw" style="background:#171E28"></div><span>#171E28</span></figure>
    <figure class="palfig"><div class="sw" style="background:#2B3442"></div><span>#2B3442</span></figure>
    <figure class="palfig"><div class="sw" style="background:#F4EEE2"></div><span>#F4EEE2</span></figure>
    <figure class="palfig"><div class="sw" style="background:#D9D2C4"></div><span>#D9D2C4</span></figure>
    <figure class="palfig"><div class="sw" style="background:#C9492F"></div><span>#C9492F</span></figure>
  </div>

  <h2>变体</h2>
  <div class="vars">
    {seal}
    <div class="cap">朱印版<br>README / 印刷</div>
    {mono}
    <div class="cap">单色版<br>托盘 / 面板</div>
  </div>

  <h2>规则</h2>
  <ul>
    <li>朱色只占 5%，是「一点朱砂」，不是主色。</li>
    <li>16–32px 换 <code>huixin-small.svg</code>（两横、加粗），不要直接缩标准版。</li>
    <li>不加投影、描边、玻璃质感；单色场景用 mono 版。</li>
  </ul>
</div>
"""
    out = ICONS / "preview.html"
    out.write_text(html, encoding="utf-8")
    print(out)


if __name__ == "__main__":
    main()
