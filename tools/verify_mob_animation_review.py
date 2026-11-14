"""核对审查 GIF 和逐项动作采样，不连接游戏服务。"""
import hashlib
import json
from pathlib import Path
from PIL import Image

root = Path(__file__).resolve().parents[1] / "artifacts/mob-animation-review"
index = json.loads((root / "index.json").read_text(encoding="utf-8"))
gif_path = root / "all-mob-animations.gif"
with Image.open(gif_path) as gif:
    size = gif.size
    frames = gif.n_frames
    loop = gif.info.get("loop")
    duration = 0
    for frame in range(frames):
        gif.seek(frame)
        duration += gif.info["duration"]
assert size == (index["width"], index["height"])
assert frames == index["fps"] * index["secondsPerPage"] * len(index["pages"])
assert duration == 24000 and loop == 0
samples = []
for page_number, page in enumerate(index["pages"]):
    snapshots = []
    for seconds in (0, 1.6, 3.5, 6.3, 8, 9.5):
        frame = page_number * index["fps"] * index["secondsPerPage"] + int(seconds * index["fps"])
        snapshots.append(Image.open(root / f"frames/frame-{frame:04d}.png").convert("RGB"))
    for cell, entry in enumerate(page):
        x, y = 20 + (cell % 8) * 220, 94 + (cell // 8) * 196
        digests = {hashlib.sha256(image.crop((x+3, y+30, x+217, y+167)).tobytes()).hexdigest() for image in snapshots}
        samples.append({"number": entry["number"], "name": entry["name"], "distinctSamples": len(digests)})
result = {"version": "1.1.3", "width": size[0], "height": size[1], "frames": frames,
          "durationMs": duration, "loop": loop, "entries": len(samples),
          "gifBytes": gif_path.stat().st_size, "motionSamples": samples}
(root / "verification.json").write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
print(f"PASS {frames} frames, {len(samples)} entries, {duration} ms, infinite loop")
