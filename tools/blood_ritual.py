"""A florr-style blood sacrifice animation drawn with Pillow.

Run: python tools/blood_ritual.py
Use --tier super, eternal, or primordial. Unique shares the Eternal effect.
Keys 1/2/3 switch tiers, Space replays, R changes particles, S saves, Escape closes.
Use --snapshot image.png or --gif animation.gif to export without a window.
"""

from __future__ import annotations

import argparse
import math
import random
import time
from pathlib import Path

from PIL import Image, ImageDraw

TAU = math.tau
DURATION = 8.0
BLOOD = "#ff3333"
BLOOD_EDGE = "#cf2929"


def smoothstep(value: float) -> float:
    value = max(0.0, min(1.0, value))
    return value * value * (3 - 2 * value)


class BloodRitual:
    """Coordinates use a 1000-unit square and are supersampled for clean outlines."""

    def __init__(self, size: int = 720, seed: int = 13, tier: str = "super"):
        self.size = size
        self.seed = seed
        self.tier = "eternal" if tier == "unique" else tier
        self.detail = {"super": 0, "eternal": 1, "primordial": 2}[self.tier]
        self.resolution = size * 2
        self.scale = self.resolution / 1000
        rng = random.Random(seed)
        self.particles = [
            (rng.random(), rng.random() * TAU, rng.uniform(.7, 1.3), rng.uniform(3.2, 6.0))
            for _ in range((24, 36, 52)[self.detail])
        ]
        self.background = self.make_background(random.Random(seed + 17))

    def coordinates(self, points):
        return [(x * self.scale, y * self.scale) for x, y in points]

    def line(self, draw, points, color, width):
        points = self.coordinates(points)
        thickness = max(1, round(width * self.scale))
        draw.line(points, fill=color, width=thickness, joint="curve")
        radius = thickness / 2
        for x, y in points:
            draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=color)

    def circle(self, draw, center, radius, fill=None, outline=None, width=1):
        x, y = center
        bounds = ((x - radius) * self.scale, (y - radius) * self.scale,
                  (x + radius) * self.scale, (y + radius) * self.scale)
        draw.ellipse(bounds, fill=fill, outline=outline, width=max(1, round(width * self.scale)))

    @staticmethod
    def polar(radius, angle, center=(500, 500)):
        return center[0] + radius * math.cos(angle), center[1] + radius * math.sin(angle)

    def star(self, radius, angle):
        return [self.polar(radius, angle + i * TAU / 5) for i in (0, 2, 4, 1, 3, 0)]

    def make_background(self, rng):
        image = Image.new("RGBA", (self.resolution, self.resolution), "#1b9857")
        draw = ImageDraw.Draw(image)
        for row in range(10):
            for column in range(10):
                x = column * 105 + rng.uniform(-23, 23)
                y = row * 105 + rng.uniform(-23, 23)
                angle = rng.random() * TAU
                radius = rng.uniform(12, 25)
                points = [self.polar(radius, angle + i * TAU / 3, (x, y)) for i in range(3)]
                draw.polygon(self.coordinates(points), fill=rng.choice(["#199253", "#198f51", "#1d9b5a"]))
        return image

    def stroke_star(self, draw, points, progress, color, width):
        remaining = max(0, min(1, progress)) * 5
        for a, b in zip(points, points[1:]):
            if remaining <= 0:
                break
            fraction = min(1, remaining)
            tip = (a[0] + (b[0] - a[0]) * fraction, a[1] + (b[1] - a[1]) * fraction)
            self.line(draw, [a, tip], color, width)
            remaining -= 1

    def angular_details(self, draw, phase, angle, progress):
        if self.detail == 0:
            return
        reveal = smoothstep((progress - .45) / .55)
        if reveal <= 0:
            return
        for i in range(5):
            heading = angle + i * TAU / 5
            # Open corner seals share the star's five directions.
            for radius, spread in ((318, .11), (345, .075)):
                corner = [
                    self.polar(radius - 18, heading - spread),
                    self.polar(radius + 14, heading),
                    self.polar(radius - 18, heading + spread),
                ]
                self.line(draw, corner, BLOOD_EDGE, 7 * reveal)
                self.line(draw, corner, "#f86b6b", 3 * reveal)

        inner_angle = -angle - math.pi / 5 + .08 * math.sin(phase * .9)
        inner = self.star(162, inner_angle)
        self.stroke_star(draw, inner, reveal, BLOOD_EDGE, 7)
        self.stroke_star(draw, inner, reveal, "#f66c6c", 3.2)
        if self.detail < 2:
            return

        # Primordial adds a second pointed silhouette with a moving cutout edge.
        crown = []
        for i in range(10):
            radius = 376 if i % 2 == 0 else 218
            crown.append(self.polar(radius, angle + i * math.pi / 5))
        self.line(draw, crown + crown[:1], BLOOD_EDGE, 7 * reveal)
        self.line(draw, crown + crown[:1], "#ff7e7e", 2.8 * reveal)
        for i in range(5):
            heading = angle + math.pi / 5 + i * TAU / 5 + .045 * math.sin(phase * 1.7)
            distance = 323 + 8 * math.sin(phase * 2.4 + i)
            blade = [
                self.polar(distance + 23, heading),
                self.polar(distance - 9, heading + .031),
                self.polar(distance - 22, heading),
                self.polar(distance - 9, heading - .031),
            ]
            draw.polygon(self.coordinates(blade), fill="#f96969")
            self.line(draw, blade + blade[:1], BLOOD_EDGE, 3)
            for side in (-1, 1):
                shard_angle = heading + side * .09
                shard = [
                    self.polar(distance - 2, shard_angle),
                    self.polar(distance - 16, shard_angle + .015),
                    self.polar(distance - 23, shard_angle),
                    self.polar(distance - 16, shard_angle - .015),
                ]
                draw.polygon(self.coordinates(shard), fill=BLOOD)

    def flower(self, image, seconds, casting):
        draw = ImageDraw.Draw(image)
        center = (500, 500)
        radius = 39
        self.circle(draw, center, radius, "#ffe763", "#cfbc50", 3.7)
        look_x, look_y = math.sin(seconds * .8) * 1.7, -2.8
        for x in (489.1, 510.9):
            box = ((x - 4.7) * self.scale, 482.8 * self.scale,
                   (x + 4.7) * self.scale, 501.6 * self.scale)
            draw.ellipse(box, fill="#222222")
            self.circle(draw, (x + look_x, 492.2 + look_y), 3.7, "#ffffff")
        if casting:
            # The expression cover uses the same fill as the face.
            points = [(481, 477), (519, 477), (519, 483), (500, 489), (481, 483)]
            draw.polygon(self.coordinates(points), fill="#ffe763")
        control_y = 511 if casting else 525
        mouth = []
        for i in range(25):
            t = i / 24
            mouth.append(((1 - t) ** 2 * 490.6 + 2 * (1 - t) * t * 500 + t * t * 509.4,
                          (1 - t) ** 2 * 515.6 + 2 * (1 - t) * t * control_y + t * t * 515.6))
        self.line(draw, mouth, "#222222", 2.4)

    def render(self, seconds: float) -> Image.Image:
        phase = seconds % DURATION
        alpha = smoothstep(phase / .45) * (1 - smoothstep((phase - 6.8) / 1.2))
        image = self.background.copy()
        effect = Image.new("RGBA", image.size)
        draw = ImageDraw.Draw(effect)
        angle = -math.pi / 2 + .055 * math.sin(phase * .8)
        pulse = (1 - math.cos(phase * TAU / 1.35)) / 2

        # A translucent outer star matches the game's ground-effect silhouette.
        silhouette = []
        for i in range(10):
            radius = (379 + pulse * 8) if i % 2 == 0 else 147
            silhouette.append(self.polar(radius, angle + i * math.pi / 5))
        draw.polygon(self.coordinates(silhouette), fill=(100, 38, 38, 35 + self.detail * 8))
        image = Image.alpha_composite(image, effect)

        ink = Image.new("RGBA", image.size)
        draw = ImageDraw.Draw(ink)
        progress = smoothstep((phase - .15) / 1.8)
        self.angular_details(draw, phase, angle, progress)
        points = self.star(280, angle)
        self.stroke_star(draw, points, progress, BLOOD_EDGE, 14 + self.detail * 3)
        self.stroke_star(draw, points, progress, BLOOD, 7.5 + self.detail * 1.5)
        if self.detail == 2:
            self.stroke_star(draw, points, progress, "#ff9090", 2.2)

        for i in range(5):
            node_angle = angle + i * TAU / 5
            reveal = smoothstep((progress * 5 - ((i * 3) % 5)) * 2)
            if reveal > 0:
                distance = 339 + math.sin(phase * 2.3 + i) * 6
                shard = [
                    self.polar(distance + 14, node_angle),
                    self.polar(distance, node_angle + .023),
                    self.polar(distance - 10, node_angle),
                    self.polar(distance, node_angle - .023),
                ]
                draw.polygon(self.coordinates(shard), fill=BLOOD)
                self.line(draw, shard + shard[:1], BLOOD_EDGE, 2.3)

        # Compact round particles run along the traced segments.
        travel = max(0, phase - .3) * 1.4
        for i in range(5 * (self.detail + 1)):
            position = (travel + i / (self.detail + 1)) % 5
            index, fraction = int(position), position % 1
            if position > progress * 5:
                continue
            a, b = points[index], points[index + 1]
            for lag in range(3 + self.detail):
                t = max(0, fraction - lag * .025)
                center = (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
                self.circle(draw, center, max(1.2, 4.5 - lag * .8), "#ff9999")

        # Each pulse expands another pentagram along the same five directions.
        wave = ((phase - 1.95) / 1.35) % 1
        if phase > 1.95:
            echo = Image.new("RGBA", image.size)
            echo_draw = ImageDraw.Draw(echo)
            self.stroke_star(echo_draw, self.star(85 + wave * 275, angle), 1,
                             (255, 75, 75, round(95 * (1 - wave) ** 2)), 3)
            ink = Image.alpha_composite(ink, echo)
            draw = ImageDraw.Draw(ink)

        for offset, heading, speed, size in self.particles:
            age = (offset + phase * .21 * speed) % 1
            distance = 365 * (1 - age) + 50
            direction = heading + age * .75
            particle_radius = size * math.sin(age * math.pi)
            if particle_radius > .8:
                self.circle(draw, self.polar(distance, direction), particle_radius, BLOOD, BLOOD_EDGE, 1.6)

        image = Image.alpha_composite(image, ink)
        self.flower(image, phase, .5 < phase < 6.9)

        # Fade the whole ritual over the persistent garden and caster.
        if alpha < 1:
            base = self.background.copy()
            self.flower(base, phase, .5 < phase < 6.9)
            image = Image.blend(base, image, alpha)
        return image.convert("RGB").resize((self.size, self.size), Image.Resampling.LANCZOS)


def export_gif(renderer: BloodRitual, destination: Path, fps: int):
    frames = [
        renderer.render(frame / fps).quantize(colors=96, method=Image.Quantize.FASTOCTREE,
                                              dither=Image.Dither.NONE)
        for frame in range(round(DURATION * fps))
    ]
    durations = [
        (round((frame + 1) * 100 / fps) - round(frame * 100 / fps)) * 10
        for frame in range(len(frames))
    ]
    destination.parent.mkdir(parents=True, exist_ok=True)
    frames[0].save(destination, save_all=True, append_images=frames[1:],
                   duration=durations, loop=0, disposal=2, optimize=False)


def show_window(renderer: BloodRitual, fps: int, run_seconds: float | None):
    import tkinter as tk
    from PIL import ImageTk

    root = tk.Tk()
    root.title("florr · 血祭法阵 · " + renderer.tier.title())
    root.configure(bg="#177c49")
    root.resizable(False, False)
    canvas = tk.Label(root, bg="#1b9857", borderwidth=0)
    canvas.pack()
    hint = tk.Label(root, text="1/2/3 切换档位    空格 重播    R 更换粒子    S 保存    Esc 退出",
                    bg="#177c49", fg="#e5f3dc", font=("Microsoft YaHei", 10), pady=8)
    hint.pack(fill="x")
    started = origin = time.perf_counter()
    active_renderer = renderer
    current_frame = None
    running = True

    def restart(_=None):
        nonlocal origin
        origin = time.perf_counter()

    def regenerate(_=None):
        nonlocal active_renderer
        active_renderer = BloodRitual(renderer.size, random.randrange(1_000_000), active_renderer.tier)
        restart()

    def switch_tier(tier):
        nonlocal active_renderer
        active_renderer = BloodRitual(renderer.size, active_renderer.seed, tier)
        root.title("florr · 血祭法阵 · " + active_renderer.tier.title())
        restart()

    def save_frame(_=None):
        if current_frame is not None:
            destination = Path("artifacts/blood-ritual") / (
                active_renderer.tier + "-" + time.strftime("%Y%m%d-%H%M%S") + ".png")
            destination.parent.mkdir(parents=True, exist_ok=True)
            current_frame.save(destination)
            hint.configure(text="已保存 " + str(destination))

    def close(_=None):
        nonlocal running
        running = False
        root.destroy()

    def update():
        nonlocal current_frame
        if not running:
            return
        tick = time.perf_counter()
        if run_seconds is not None and tick - started >= run_seconds:
            close()
            return
        current_frame = active_renderer.render(tick - origin)
        canvas.image = ImageTk.PhotoImage(current_frame)
        canvas.configure(image=canvas.image)
        root.after(max(1, round(1000 / fps - (time.perf_counter() - tick) * 1000)), update)

    root.bind("<space>", restart)
    root.bind("r", regenerate)
    root.bind("s", save_frame)
    root.bind("1", lambda _: switch_tier("super"))
    root.bind("2", lambda _: switch_tier("eternal"))
    root.bind("3", lambda _: switch_tier("primordial"))
    root.bind("<Escape>", close)
    root.protocol("WM_DELETE_WINDOW", close)
    update()
    root.mainloop()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--size", type=int, default=720, help="Square rendering size, 320-1600 pixels")
    parser.add_argument("--fps", type=int, default=30, help="Window refresh rate")
    parser.add_argument("--seed", type=int, default=13, help="Garden and particle seed")
    parser.add_argument("--tier", choices=("super", "unique", "eternal", "primordial"), default="super",
                        help="Effect tier; Unique and Eternal share the middle version")
    parser.add_argument("--snapshot", type=Path, help="Save a PNG and exit")
    parser.add_argument("--time", type=float, default=3.8, help="Animation time for the PNG")
    parser.add_argument("--gif", type=Path, help="Export the eight-second animation and exit")
    parser.add_argument("--gif-fps", type=int, default=12, help="GIF frame rate")
    parser.add_argument("--run-seconds", type=float, help="Close the preview window after this duration")
    args = parser.parse_args()
    if not 320 <= args.size <= 1600:
        parser.error("--size must be between 320 and 1600")
    if not 1 <= args.fps <= 120 or not 1 <= args.gif_fps <= 30:
        parser.error("--fps must be 1-120 and --gif-fps must be 1-30")
    if not math.isfinite(args.time) or (args.run_seconds is not None and
                                      (not math.isfinite(args.run_seconds) or args.run_seconds <= 0)):
        parser.error("Time values must be finite and --run-seconds must be positive")
    renderer = BloodRitual(args.size, args.seed, args.tier)
    if args.snapshot:
        args.snapshot.parent.mkdir(parents=True, exist_ok=True)
        renderer.render(args.time).save(args.snapshot)
        print("Saved", args.snapshot)
    if args.gif:
        export_gif(renderer, args.gif, args.gif_fps)
        print("Saved", args.gif)
    if not args.snapshot and not args.gif:
        show_window(renderer, args.fps, args.run_seconds)


if __name__ == "__main__":
    main()
