"""Contact sheet and standalone gallery for the five shallow/offset stages."""

from __future__ import annotations

from html import escape
import json
from pathlib import Path

from PIL import Image, ImageDraw

from blood_ritual_directions import font


STAGES = [
    (1, "简易", "淡色星印与一层错位星线。"),
    (2, "轻饰", "错位星线外，增加五处短刻线。"),
    (3, "精致", "第二道细星线与小菱形，层次更清楚。"),
    (4, "繁丽", "交错星线配断续五边框。"),
    (5, "华丽", "多层薄印、错位星线与开放折角。"),
]


def write_contact_sheet(output: Path):
    tile, gap, top = 320, 18, 112
    sheet = Image.new("RGB", (gap + 5 * (tile + gap), top + tile + 112), "#123c2a")
    draw = ImageDraw.Draw(sheet)
    draw.text((24, 15), "浅印 × 错位", font=font(36, True), fill="#fff1e8")
    draw.text((26, 66), "从简易到华丽，同一风格五档递进  /  简洁 · 抽象 · 平面 · 略华丽",
              font=font(20), fill="#b5c8b9")
    for index, (number, name, description) in enumerate(STAGES):
        x = gap + index * (tile + gap)
        with Image.open(output / f"{number:02d}.png") as frame:
            sheet.paste(frame.convert("RGB").resize((tile, tile), Image.Resampling.LANCZOS), (x, top))
        draw.text((x + 8, top + tile + 12), f"{number:02d}  {name}", font=font(24, True), fill="#ffece4")
        # Two short lines keep each caption inside its own stage column.
        for line, start in enumerate(range(0, len(description), 17)):
            draw.text((x + 8, top + tile + 51 + line * 25), description[start:start + 17],
                      font=font(17), fill="#b5c8b9")
    sheet.save(output / "五档总览.png")


def write_gallery(output: Path):
    cards = "\n".join(
        f'<button class="card" data-stage="{number - 1}" aria-label="放大 {number:02d} {escape(name)}">'
        f'<span class="preview"><img src="{number:02d}.gif" alt="{escape(name)}动态预览" loading="lazy">'
        f'<b>{number:02d}</b></span><span class="card-title">{escape(name)}</span>'
        f'<span class="description">{escape(description)}</span></button>'
        for number, name, description in STAGES)
    html = GALLERY_HTML.replace("__CARDS__", cards).replace("__STAGES__", json.dumps(STAGES, ensure_ascii=False))
    (output / "打开我-五档演进.html").write_text(html, encoding="utf-8")


GALLERY_HTML = r'''<!doctype html>
<html lang="zh-Hans"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>浅印 × 错位 · 五档演进</title><style>
*{box-sizing:border-box}body{margin:0;background:#102c21;color:#f5ece3;font-family:"Microsoft YaHei",system-ui,sans-serif}
main{max-width:1500px;margin:auto;padding:38px 26px 40px}header{margin-bottom:27px}
.eyebrow{color:#f07770;font-size:12px;letter-spacing:3px}h1{font-size:36px;margin:9px 0 11px}
p{color:#bac7bb;font-size:14px;margin:0;line-height:1.8}button,a{font:inherit;-webkit-tap-highlight-color:transparent}
button{cursor:pointer}button:focus-visible,a:focus-visible{outline:2px solid #ffaca0;outline-offset:4px}
.grid{display:grid;grid-template-columns:repeat(5,minmax(0,1fr));gap:16px}
.card{background:#193e2d;border:1px solid #3d5944;border-radius:15px;text-align:left;padding:8px 8px 18px;color:inherit;min-width:0;overflow:hidden;transition:transform .18s,border-color .18s}
.card:hover{transform:translateY(-4px);border-color:#ef7a70}.preview{display:block;position:relative;aspect-ratio:1;border-radius:9px;overflow:hidden;background:#1b9857}
.preview img{display:block;width:100%;height:100%;object-fit:contain}.preview b{position:absolute;top:8px;left:8px;background:#1b372ae8;color:#f6e4d9;padding:4px 8px;border-radius:6px;font-size:13px}
.card-title{display:block;font-size:18px;font-weight:bold;margin:14px 6px 6px}.description{display:block;font-size:12px;line-height:1.7;color:#b6c8b6;margin:0 6px;min-height:42px}
footer{margin-top:23px;color:#98ac99;font-size:12px;line-height:1.8}
dialog{border:1px solid #5b6e50;border-radius:18px;background:#163c2a;color:#fff2e7;padding:0;width:min(94vw,610px);max-height:94vh;overflow:auto;box-shadow:0 24px 90px #0007}
dialog::backdrop{background:#071710d4;backdrop-filter:blur(4px)}.modal-top{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:16px 20px}
h2{margin:0;font-size:23px}#close{flex:none;border:0;border-radius:8px;background:#2e5138;color:#dfebd8;width:34px;height:34px;font-size:24px}
#featured{display:block;width:100%;aspect-ratio:1;max-height:54vh;object-fit:contain;background:#1b9857}
.modal-bottom{padding:17px 20px 20px}.modal-bottom p{margin-bottom:17px}.navigation{display:flex;align-items:center;justify-content:space-between;gap:8px;margin-bottom:15px}
.navigation button{border:1px solid #6e7960;border-radius:9px;background:#284b33;color:#f5ece3;padding:10px 13px;font-size:13px}
.navigation button:disabled{opacity:.35;cursor:default}#position{font-size:12px;color:#bac7bb;white-space:nowrap}
.downloads{display:flex;flex-wrap:wrap;gap:10px}.downloads a{color:#f2e8dc;text-decoration:none;border:1px solid #587058;border-radius:9px;padding:10px 13px;font-size:13px}
.downloads a:first-child{border-color:#e66c64;background:#ad3838}.hint{font-size:11px;color:#98ac99;margin-top:13px}
@media(max-width:1100px){.grid{grid-template-columns:repeat(3,minmax(0,1fr))}}
@media(max-width:650px){main{padding:27px 14px}.grid{grid-template-columns:repeat(2,minmax(0,1fr));gap:11px}h1{font-size:30px}.card-title{font-size:16px}.description{font-size:11px}.modal-top{padding:13px 15px}.modal-bottom{padding:15px}h2{font-size:21px}}
@media(max-width:390px){main{padding:24px 12px}.grid{grid-template-columns:minmax(0,1fr)}.card{padding:9px 9px 16px}.description{min-height:0;font-size:12px}.eyebrow{font-size:10px;letter-spacing:2px}.navigation button{padding:10px;font-size:12px}.downloads a{padding:10px;font-size:12px}}
@media(prefers-reduced-motion:reduce){*{transition:none!important}}
</style></head><body><main>
<header><div class="eyebrow">BLOOD RITUAL / 5 STAGES</div><h1>浅印 × 错位</h1>
<p>从简易到华丽、同一风格五档递进。<br>保留简洁、抽象、平面的气质，让装饰逐级生长。</p></header>
<div class="grid">__CARDS__</div><footer>点击卡片放大查看。每档均为 6 秒循环动画，并提供透明特效贴图。</footer>
</main><dialog id="viewer" aria-labelledby="selection-title" aria-describedby="selection-description">
<div class="modal-top"><h2 id="selection-title"></h2><button id="close" aria-label="关闭">×</button></div>
<img id="featured" alt="所选血祭特效"><div class="modal-bottom"><p id="selection-description"></p>
<div class="navigation"><button id="previous">← 上一档</button><span id="position"></span><button id="next">下一档 →</button></div>
<div class="downloads"><a id="download-animation" download>下载 GIF 动画</a><a id="download-effect" download>下载透明 PNG</a></div>
<div class="hint">← / → 切换档位 · Esc 关闭</div></div></dialog>
<script>
const stages=__STAGES__, viewer=document.querySelector('#viewer'), featured=document.querySelector('#featured');
const previous=document.querySelector('#previous'), next=document.querySelector('#next');let current=0;
function show(index){
  current=Math.max(0,Math.min(stages.length-1,index));
  const [number,name,description]=stages[current], id=String(number).padStart(2,'0');
  document.querySelector('#selection-title').textContent=id+' · '+name;
  document.querySelector('#selection-description').textContent=description;
  document.querySelector('#position').textContent=(current+1)+' / '+stages.length;
  featured.src=id+'.gif';featured.alt=name+'动态预览';
  document.querySelector('#download-animation').href=id+'.gif';
  document.querySelector('#download-effect').href=id+'-effect.png';
  previous.disabled=current===0;next.disabled=current===stages.length-1;
  if(!viewer.open)viewer.showModal();
}
document.querySelectorAll('.card').forEach(card=>card.addEventListener('click',()=>show(Number(card.dataset.stage))));
previous.addEventListener('click',()=>show(current-1));next.addEventListener('click',()=>show(current+1));
document.querySelector('#close').addEventListener('click',()=>viewer.close());
viewer.addEventListener('click',event=>{if(event.target!==viewer)return;const r=viewer.getBoundingClientRect();
  if(event.clientX<r.left||event.clientX>r.right||event.clientY<r.top||event.clientY>r.bottom)viewer.close();});
document.addEventListener('keydown',event=>{if(!viewer.open)return;
  if(event.key==='ArrowRight'){event.preventDefault();show(current+1);}
  if(event.key==='ArrowLeft'){event.preventDefault();show(current-1);}});
</script></body></html>'''
