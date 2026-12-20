"""Five flat blood-ritual versions combining the shallow print and offset star.

python tools/blood_ritual_hybrid.py              # Export five versions and gallery.
python tools/blood_ritual_hybrid.py --preview    # Keys 1..5 switch, Space replays.
python tools/blood_ritual_hybrid.py --stage 3 --snapshot preview.png
"""

from __future__ import annotations

import argparse
from concurrent.futures import ProcessPoolExecutor
import math
from pathlib import Path
import time

from PIL import Image, ImageDraw, ImageSequence

from blood_ritual import BloodRitual, smoothstep
from blood_ritual_hybrid_gallery import STAGES, write_contact_sheet, write_gallery


DURATION = 6.0
OUTPUT = Path(__file__).resolve().parents[1] / "artifacts" / "blood-ritual-hybrid"


class HybridRitual(BloodRitual):
    def __init__(self, size=560, stage=1):
        if stage not in range(1, 6):
            raise ValueError("Stage must be between 1 and 5")
        super().__init__(size=size, seed=13, tier="super")
        self.stage = stage

    def axis(self, radius, tangent, heading):
        c, s = math.cos(heading), math.sin(heading)
        return 500 + radius * c - tangent * s, 500 + radius * s + tangent * c

    def print_star(self, draw, radius, angle, opacity):
        points = [self.polar(radius if index % 2 == 0 else radius * .394,
                             angle + index * math.pi / 5) for index in range(10)]
        draw.polygon(self.coordinates(points), fill=(215, 64, 76, round(opacity)))

    def accents(self, draw, t, angle, reveal):
        level, phase = self.stage, t * math.tau / DURATION
        for index in range(5):
            heading = angle + index * math.tau / 5
            drift = math.sin(phase + index * math.tau / 5) * 2.5
            if level == 2:
                self.line(draw, [self.axis(340 + drift, -12 * reveal, heading),
                                 self.axis(340 + drift, 12 * reveal, heading)], "#e95960", 4)
            elif level >= 3:
                radius = (343 if level == 3 else 372) + drift
                diamond = [self.axis(radius - 7, 0, heading), self.axis(radius, -4, heading),
                           self.axis(radius + 7, 0, heading), self.axis(radius, 4, heading)]
                draw.polygon(self.coordinates(diamond), fill="#e95960")

            if level >= 4:
                # Five disconnected straight sides keep the outer frame light.
                a = self.polar(362, angle + index * math.tau / 5)
                b = self.polar(362, angle + (index + 1) * math.tau / 5)
                gap = .24 + .015 * math.sin(phase)
                start = (a[0] + (b[0] - a[0]) * gap, a[1] + (b[1] - a[1]) * gap)
                end_fraction = gap + (1 - 2 * gap) * reveal
                end = (a[0] + (b[0] - a[0]) * end_fraction,
                       a[1] + (b[1] - a[1]) * end_fraction)
                self.line(draw, [start, end], "#d94b53", 3.2)

            if level == 5:
                # Two open corners at each tip: ornament through empty space.
                for radius, spread, width in ((336, 29, 3.4), (397, 18, 3)):
                    points = [self.axis(radius - 10, -spread * reveal, heading),
                              self.axis(radius + 6, 0, heading),
                              self.axis(radius - 10, spread * reveal, heading)]
                    self.line(draw, points, "#df555d", width)

    def render(self, seconds, *, transparent=False):
        t = seconds % DURATION
        phase = t * math.tau / DURATION
        reveal = smoothstep(t / .85)
        fade = smoothstep(t / .22) * (1 - smoothstep((t - 5.65) / .35))
        angle = -math.pi / 2 + .013 * math.sin(phase)
        effect = Image.new("RGBA", (self.resolution, self.resolution))
        draw = ImageDraw.Draw(effect)

        # Flat translucent print: no blur, lighting, or dimensional shading.
        if self.stage == 5:
            self.print_star(draw, 342, angle + .045, 22 * reveal)
        self.print_star(draw, 313 + (self.stage - 1) * 2, angle - .018,
                        (48 + (self.stage - 1) * 3 + 5 * math.sin(phase)) * reveal)

        offset = (.075, .09, .105, .12, .13)[self.stage - 1]
        radius = (305, 310, 315, 319, 322)[self.stage - 1]
        offset_angle = angle + offset + .018 * math.sin(phase)
        self.stroke_star(draw, self.star(radius, offset_angle), smoothstep((t - .14) / .95), "#d94b53", 3)
        if self.stage >= 3:
            self.stroke_star(draw, self.star(278, angle - .085 - .014 * math.sin(phase)),
                             smoothstep((t - .28) / 1.05), "#dc5960", 2.4)
        self.accents(draw, t, angle, reveal)

        # Shared red pentagram is the strongest stroke in every version.
        points = self.star(285, angle)
        progress = smoothstep((t - .07) / .9)
        self.stroke_star(draw, points, progress, "#bc3e46", 14)
        self.stroke_star(draw, points, progress, "#f55356", 9)
        if fade < 1:
            effect.putalpha(effect.getchannel("A").point(lambda value: round(value * fade)))
        if transparent:
            return effect.resize((self.size, self.size), Image.Resampling.LANCZOS)
        image = Image.alpha_composite(self.background, effect)
        self.flower(image, t, True)
        return image.convert("RGB").resize((self.size, self.size), Image.Resampling.LANCZOS)


def export_stage(job):
    stage, output_string, size, fps = job
    output, identifier = Path(output_string), f"{stage:02d}"
    renderer = HybridRitual(size=size, stage=stage)
    renderer.render(3.15).save(output / f"{identifier}.png")
    HybridRitual(size=900, stage=stage).render(3.15, transparent=True).save(output / f"{identifier}-effect.png")
    frames = [renderer.render(index / fps).quantize(colors=128, method=Image.Quantize.FASTOCTREE,
                                                   dither=Image.Dither.NONE)
              for index in range(round(DURATION * fps))]
    durations = [(round((index + 1) * 100 / fps) - round(index * 100 / fps)) * 10
                 for index in range(len(frames))]
    frames[0].save(output / f"{identifier}.gif", save_all=True, append_images=frames[1:],
                   duration=durations, loop=0, disposal=2, optimize=False)
    with Image.open(output / f"{identifier}.gif") as animation:
        elapsed = sum(frame.info.get("duration", 0) for frame in ImageSequence.Iterator(animation))
        if animation.n_frames < 2 or elapsed != sum(durations):
            raise RuntimeError(f"Incomplete animation: {identifier}")
    return stage


def export_all(output, size, fps):
    output.mkdir(parents=True, exist_ok=True)
    with ProcessPoolExecutor(max_workers=3) as executor:
        for stage in executor.map(export_stage, [(stage, str(output), size, fps) for stage, _, _ in STAGES]):
            print(f"Exported {stage} / 5", flush=True)
    write_contact_sheet(output)
    write_gallery(output)
    (output / "说明.txt").write_text(
        "浅印 × 错位：同一风格，从简易到华丽的五档演进。\n"
        "打开「打开我-五档演进.html」并排看动画，点卡片可放大，左右键切换版本。\n"
        "编号 GIF 为动画，编号 PNG 为静态预览，effect PNG 为不含花朵和背景的透明贴图。\n\n" +
        "\n".join(f"{number:02d} {name}：{description}" for number, name, description in STAGES), encoding="utf-8")


def preview(stage, size):
    import tkinter as tk
    from PIL import ImageTk

    root = tk.Tk()
    root.configure(bg="#163c2a")
    picture = tk.Label(root, bd=0)
    picture.pack()
    caption = tk.Label(root, fg="#ffede3", bg="#163c2a", font=("Microsoft YaHei", 12), pady=12)
    caption.pack()
    renderer, origin = HybridRitual(size, stage), time.perf_counter()

    def choose(number):
        nonlocal renderer, origin
        renderer, origin = HybridRitual(size, number), time.perf_counter()
        root.title(f"浅印 × 错位 · {STAGES[number - 1][1]}")
        caption.configure(text=f"{number} · {STAGES[number - 1][1]}    /    1–5 切换，空格重播")

    def update():
        picture.image = ImageTk.PhotoImage(renderer.render(time.perf_counter() - origin))
        picture.configure(image=picture.image)
        root.after(40, update)

    for number in range(1, 6):
        root.bind(str(number), lambda _, number=number: choose(number))
    root.bind("<space>", lambda _: choose(renderer.stage))
    root.bind("<Escape>", lambda _: root.destroy())
    choose(stage)
    update()
    root.mainloop()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--stage", type=int, choices=range(1, 6), default=1)
    parser.add_argument("--size", type=int, default=560)
    parser.add_argument("--fps", type=int, default=12)
    parser.add_argument("--output", type=Path, default=OUTPUT)
    parser.add_argument("--snapshot", type=Path)
    parser.add_argument("--time", type=float, default=3.15)
    parser.add_argument("--preview", action="store_true")
    args = parser.parse_args()
    if not 240 <= args.size <= 1200 or not 1 <= args.fps <= 30 or not math.isfinite(args.time):
        parser.error("size: 240..1200, fps: 1..30, time must be finite")
    if args.snapshot:
        args.snapshot.parent.mkdir(parents=True, exist_ok=True)
        HybridRitual(args.size, args.stage).render(args.time).save(args.snapshot)
    elif args.preview:
        preview(args.stage, args.size)
    else:
        export_all(args.output.resolve(), args.size, args.fps)


if __name__ == "__main__":
    main()
