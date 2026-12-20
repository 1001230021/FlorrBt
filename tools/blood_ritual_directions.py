"""Ten florr-style blood ritual directions, with a numbered animated gallery.

python tools/blood_ritual_directions.py --export-all
python tools/blood_ritual_directions.py --direction 9
Space draws a random direction; Left/Right browse; R replays; Escape closes.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ProcessPoolExecutor
import json
import math
from pathlib import Path
import random
import time

from PIL import Image, ImageDraw, ImageFont, ImageSequence, ImageTk

from blood_ritual import BloodRitual, smoothstep
from blood_ritual_directions_a import DIRECTION_INFO as INFO_A, draw_direction as draw_a
from blood_ritual_directions_b import DIRECTION_INFO as INFO_B, draw_direction as draw_b


DURATION = 6.0
DIRECTIONS = sorted(INFO_A + INFO_B)
OUTPUT = Path(__file__).resolve().parents[1] / "artifacts" / "blood-ritual-directions"


class RitualDirection(BloodRitual):
    def __init__(self, size=480, seed=13, direction=1):
        super().__init__(size, seed, "super")
        if direction not in range(1, 11):
            raise ValueError("Direction must be between 1 and 10")
        self.direction = direction

    def render(self, seconds, *, transparent=False):
        t = seconds % DURATION
        reveal = smoothstep(t / .8)
        fade = smoothstep(t / .22) * (1 - smoothstep((t - 5.65) / .35))
        angle = -math.pi / 2 + .025 * math.sin(t * math.tau / DURATION)
        pulse = (1 - math.cos(t * math.tau / 1.2)) * .5
        effect = Image.new("RGBA", (self.resolution, self.resolution))
        draw = ImageDraw.Draw(effect)
        (draw_a if self.direction <= 5 else draw_b)(self, draw, t, angle, reveal, pulse)

        # Keep the star dominant; ornament stays sparse, flat, and secondary.
        points = self.star(285, angle)
        progress = smoothstep((t - .08) / .95)
        self.stroke_star(draw, points, progress, "#bc3e42", 14)
        self.stroke_star(draw, points, progress, "#f55356", 9)
        if fade < 1:
            effect.putalpha(effect.getchannel("A").point(lambda value: round(value * fade)))
        if transparent:
            return effect.resize((self.size, self.size), Image.Resampling.LANCZOS)
        image = Image.alpha_composite(self.background, effect)
        self.flower(image, t, True)
        return image.convert("RGB").resize((self.size, self.size), Image.Resampling.LANCZOS)


def export_direction(job):
    direction, output_string, size, fps = job
    output = Path(output_string)
    renderer = RitualDirection(size=size, direction=direction)
    identifier = f"{direction:02d}"
    renderer.render(3.15).save(output / f"{identifier}.png")
    # A reusable pure effect, without the garden or the caster.
    RitualDirection(size=720, direction=direction).render(3.15, transparent=True).save(output / f"{identifier}-effect.png")
    frames = [renderer.render(index / fps).quantize(colors=128, method=Image.Quantize.FASTOCTREE,
                                                   dither=Image.Dither.NONE)
              for index in range(round(DURATION * fps))]
    durations = [(round((index + 1) * 100 / fps) - round(index * 100 / fps)) * 10
                 for index in range(len(frames))]
    frames[0].save(output / f"{identifier}.gif", save_all=True, append_images=frames[1:],
                   duration=durations, loop=0, disposal=2, optimize=False)
    with Image.open(output / f"{identifier}.gif") as gif:
        # Pillow merges identical adjacent frames in quiet animations.
        elapsed = sum(frame.info.get("duration", 0) for frame in ImageSequence.Iterator(gif))
        if gif.n_frames < 2 or elapsed != sum(durations):
            raise RuntimeError(f"Incomplete animation: {identifier}")
    return direction


def font(size, bold=False):
    for path in (Path("C:/Windows/Fonts/msyhbd.ttc" if bold else "C:/Windows/Fonts/msyh.ttc"),
                 Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf")):
        if path.exists():
            return ImageFont.truetype(str(path), size)
    return ImageFont.load_default()


def contact_sheet(output):
    tile, gap, label = 320, 18, 70
    width, height = gap + 5 * (tile + gap), 110 + 2 * (tile + label + gap)
    sheet = Image.new("RGB", (width, height), "#123c2a")
    draw = ImageDraw.Draw(sheet)
    draw.text((22, 14), "血祭 · 十种方向", font=font(34, True), fill="#fff1e8")
    draw.text((24, 65), "简洁 / 抽象 / 平面 / 略华丽", font=font(18), fill="#b5c8b9")
    for index, (number, name, _) in enumerate(DIRECTIONS):
        x, y = gap + (index % 5) * (tile + gap), 110 + (index // 5) * (tile + label + gap)
        with Image.open(output / f"{number:02d}.png") as frame:
            sheet.paste(frame.resize((tile, tile), Image.Resampling.LANCZOS), (x, y))
        draw.text((x + 9, y + tile + 11), f"{number:02d}  {name}", font=font(23, True), fill="#ffece4")
    sheet.save(output / "十组总览.png")


def gallery(output):
    cards = "\n".join(
        f'<button class="card" data-number="{number}" aria-label="放大 {number:02d} {name}">'
        f'<span class="preview"><img src="{number:02d}.gif" alt="{name}动态预览" loading="lazy">'
        f'<b>{number:02d}</b></span><span class="card-title">{name}</span><span class="description">{description}</span></button>'
        for number, name, description in DIRECTIONS)
    html = GALLERY_HTML.replace("__CARDS__", cards).replace("__DIRECTIONS__", json.dumps(DIRECTIONS, ensure_ascii=False))
    (output / "打开我-十组抽卡.html").write_text(html, encoding="utf-8")


GALLERY_HTML = r'''<!doctype html>
<html lang="zh-Hans"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>血祭 · 十种方向</title><style>
*{box-sizing:border-box}body{margin:0;background:#102c21;color:#f5ece3;font-family:"Microsoft YaHei",system-ui,sans-serif}
main{max-width:1440px;margin:auto;padding:40px 26px 50px}header{display:flex;align-items:center;justify-content:space-between;gap:22px;margin-bottom:28px}
.eyebrow{color:#f07770;font-size:12px;letter-spacing:3px}h1{font-size:34px;margin:8px 0 10px}p{color:#bac7bb;font-size:14px;margin:0;line-height:1.7}
button{font:inherit;cursor:pointer}#draw,.primary{border:2px solid #f16a63;border-radius:12px;background:#ca3938;color:#fff5ec;padding:14px 24px;font-weight:bold;white-space:nowrap;box-shadow:0 4px 0 #802b30}
#draw:active,.primary:active{transform:translateY(2px);box-shadow:0 2px 0 #802b30}.grid{display:grid;grid-template-columns:repeat(5,minmax(0,1fr));gap:18px}
.card{background:#193e2d;border:1px solid #3d5944;border-radius:16px;text-align:left;padding:9px 9px 17px;color:inherit;transition:transform .18s,border-color .18s;min-width:0;overflow:hidden}
.card:hover,.card:focus-visible{transform:translateY(-4px);border-color:#ef7a70;outline:none}.preview{display:block;position:relative;aspect-ratio:1;border-radius:10px;overflow:hidden;background:#1b9857}
.preview img{display:block;width:100%;height:100%;object-fit:contain}.preview b{position:absolute;top:9px;left:9px;background:#1b372ae8;color:#f6e4d9;padding:4px 8px;border-radius:6px;font-size:13px}
.card-title{display:block;font-size:17px;font-weight:bold;margin:14px 6px 6px}.description{display:block;font-size:12px;line-height:1.65;color:#b6c8b6;margin:0 6px;min-height:40px}
footer{margin-top:24px;color:#8fa68f;font-size:12px}dialog{border:1px solid #5b6e50;border-radius:20px;background:#163c2a;color:#fff2e7;padding:0;width:min(92vw,620px);max-height:94vh;box-shadow:0 24px 90px #0007;overflow:auto}
dialog::backdrop{background:#071710cb;backdrop-filter:blur(5px)}.modal-top{display:flex;align-items:center;justify-content:space-between;padding:19px 22px}h2{margin:0;font-size:23px}
#close{border:0;border-radius:8px;background:#2e5138;color:#dfebd8;width:34px;height:34px;font-size:23px}#featured{display:block;width:100%;aspect-ratio:1;object-fit:contain;background:#1b9857}
.modal-bottom{padding:20px 22px}.modal-bottom p{margin-bottom:18px}.actions{display:flex;flex-wrap:wrap;align-items:center;gap:12px}.actions a{color:#d9e4cf;text-decoration:none;border:1px solid #587058;border-radius:9px;padding:10px 13px;font-size:13px}
.primary{padding:11px 19px}.rolling{animation:roll .14s ease-in-out infinite}@keyframes roll{50%{transform:scale(.96);filter:brightness(1.2)}}
@media(max-width:1100px){.grid{grid-template-columns:repeat(3,minmax(0,1fr))}}@media(max-width:650px){main{padding:25px 14px}header{align-items:flex-start;flex-direction:column}h1{font-size:29px}.grid{grid-template-columns:repeat(2,minmax(0,1fr));gap:11px}.card-title{font-size:15px}.description{font-size:11px}#draw{width:100%}.modal-top{padding:15px}.modal-bottom{padding:16px}}
@media(prefers-reduced-motion:reduce){*{animation:none!important;transition:none!important}}
</style></head><body><main>
<header><div><div class="eyebrow">BLOOD RITUAL / 10 DIRECTIONS</div><h1>一点修饰，刚好。</h1><p>简洁、抽象、平面，略带华丽。点卡片看大图，或随机抽一组。</p></div><button id="draw">✦ 随机抽一组</button></header>
<div class="grid">__CARDS__</div><footer>所有预览为 6 秒循环。选中后告诉我编号，就能沿这个方向继续细化。</footer>
</main><dialog id="viewer" aria-labelledby="selection-title"><div class="modal-top"><h2 id="selection-title"></h2><button id="close" aria-label="关闭">×</button></div>
<img id="featured" alt="所选血祭特效"><div class="modal-bottom"><p id="selection-description"></p><div class="actions"><button id="again" class="primary">再抽一组</button><a id="download-animation" download>保存动画</a><a id="download-effect" download>保存透明贴图</a></div></div></dialog>
<script>
const directions=__DIRECTIONS__, viewer=document.querySelector('#viewer'), featured=document.querySelector('#featured');let current=-1,rolling=false;
function show(index){current=index;const [number,name,description]=directions[index],id=String(number).padStart(2,'0');
document.querySelector('#selection-title').textContent=id+' · '+name;document.querySelector('#selection-description').textContent=description;
featured.src=id+'.gif';featured.alt=name+'动态预览';document.querySelector('#download-animation').href=id+'.gif';document.querySelector('#download-effect').href=id+'-effect.png';
if(!viewer.open)viewer.showModal();}
function draw(){if(rolling)return;rolling=true;const choices=directions.map((_,index)=>index).filter(index=>index!==current);const target=choices[Math.floor(Math.random()*choices.length)];
show(current<0?0:current);featured.classList.add('rolling');let ticks=0;const timer=setInterval(()=>{show(Math.floor(Math.random()*directions.length));if(++ticks>=7){clearInterval(timer);show(target);featured.classList.remove('rolling');rolling=false;}},85);}
document.querySelectorAll('.card').forEach(card=>card.addEventListener('click',()=>{if(!rolling)show(Number(card.dataset.number)-1);}));
document.querySelector('#draw').addEventListener('click',draw);document.querySelector('#again').addEventListener('click',draw);document.querySelector('#close').addEventListener('click',()=>viewer.close());
viewer.addEventListener('click',event=>{if(event.target===viewer){const box=viewer.getBoundingClientRect();if(event.clientX<box.left||event.clientX>box.right||event.clientY<box.top||event.clientY>box.bottom)viewer.close();}});
document.addEventListener('keydown',event=>{if(!viewer.open||rolling)return;if(event.key==='ArrowRight')show((current+1)%directions.length);if(event.key==='ArrowLeft')show((current+directions.length-1)%directions.length);});
</script></body></html>'''


def export_all(output, size, fps, workers):
    output.mkdir(parents=True, exist_ok=True)
    jobs = [(number, str(output), size, fps) for number, _, _ in DIRECTIONS]
    with ProcessPoolExecutor(max_workers=workers) as executor:
        for number in executor.map(export_direction, jobs):
            print(f"Exported {number:02d} / 10", flush=True)
    contact_sheet(output)
    gallery(output)
    (output / "说明.txt").write_text(
        "打开「打开我-十组抽卡.html」同时看十组动画，点卡片可放大，或点击随机抽一组。\n"
        "编号 GIF 为动画，编号 PNG 为静态预览，effect PNG 为不含花朵和背景的透明贴图。\n\n" +
        "\n".join(f"{number:02d} {name}：{description}" for number, name, description in DIRECTIONS), encoding="utf-8")
    print("Gallery:", output / "打开我-十组抽卡.html", flush=True)


def show_window(direction, size):
    import tkinter as tk

    root = tk.Tk()
    root.configure(bg="#163c2a")
    picture = tk.Label(root, bd=0, bg="#1b9857")
    picture.pack()
    caption = tk.Label(root, fg="#ffede3", bg="#163c2a", font=("Microsoft YaHei", 13), pady=10)
    caption.pack()
    hint = tk.Label(root, text="空格 抽一组  /  ← → 切换  /  R 重播  /  Esc 退出", fg="#bac7bb", bg="#163c2a", pady=8)
    hint.pack()
    renderer, origin = RitualDirection(size=size, direction=direction), time.perf_counter()

    def choose(number):
        nonlocal renderer, origin
        renderer = RitualDirection(size=size, direction=number)
        origin = time.perf_counter()
        _, name, description = DIRECTIONS[number - 1]
        root.title(f"{number:02d} · {name} · 血祭方向抽卡")
        caption.configure(text=f"{number:02d}  {name}  /  {description}")

    def draw_card(_=None):
        choose(random.choice([number for number in range(1, 11) if number != renderer.direction]))

    def update():
        frame = renderer.render(time.perf_counter() - origin)
        picture.image = ImageTk.PhotoImage(frame)
        picture.configure(image=picture.image)
        root.after(40, update)

    root.bind("<space>", draw_card)
    root.bind("<Right>", lambda _: choose(renderer.direction % 10 + 1))
    root.bind("<Left>", lambda _: choose((renderer.direction - 2) % 10 + 1))
    root.bind("r", lambda _: choose(renderer.direction))
    root.bind("<Escape>", lambda _: root.destroy())
    choose(direction)
    update()
    root.mainloop()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--direction", type=int, choices=range(1, 11), default=1)
    parser.add_argument("--size", type=int, default=440)
    parser.add_argument("--fps", type=int, default=12)
    parser.add_argument("--workers", type=int, default=3)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument("--export-all", action="store_true")
    parser.add_argument("--snapshot", type=Path)
    parser.add_argument("--time", type=float, default=3.15)
    args = parser.parse_args()
    if not 240 <= args.size <= 1200 or not 1 <= args.fps <= 30 or not 1 <= args.workers <= 8:
        parser.error("size: 240..1200, fps: 1..30, workers: 1..8")
    if not math.isfinite(args.time):
        parser.error("--time must be finite")
    if args.export_all:
        export_all(args.output.resolve(), args.size, args.fps, args.workers)
    elif args.snapshot:
        args.snapshot.parent.mkdir(parents=True, exist_ok=True)
        RitualDirection(args.size, direction=args.direction).render(args.time).save(args.snapshot)
    else:
        show_window(args.direction, args.size)


if __name__ == "__main__":
    main()
