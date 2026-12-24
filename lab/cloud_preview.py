"""Draws the clouds of this mod over pictures of the game, without the game.

python lab/cloud_preview.py OUT_DIR SHOTS.json [--time] [--slow-card]
SHOTS.json: a list of {"name", "scene", "weather", "hour", "bodies": [[kind, x, z, radius, strength, seed, flash]], "film": seconds, ...}
"""
import argparse
import json
import math
import re
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image

MOD = Path(__file__).resolve().parents[1]
MT2 = MOD.parent
RECORDS, PICTURES = MT2 / "_game-test/radiance/out", MT2 / "_game-test/pictures/final"
SIZE = (1920, 1080)


def camera(at, distance, yaw, pitch):
    """The view of the game: x right, y up, z forward."""
    y, p = math.radians(yaw), math.radians(pitch)
    forward = np.array([math.sin(y) * math.cos(p), -math.sin(p), math.cos(y) * math.cos(p)])
    right = np.cross([0, 1, 0], forward); right /= np.linalg.norm(right)
    rows = np.array([right, np.cross(forward, right), forward])
    eye = np.array(at, float) - forward * distance
    view = np.identity(4); view[:3, :3] = rows; view[:3, 3] = -rows @ eye
    near, far = distance / 10, distance * 10
    projection = np.zeros((4, 4)); projection[0, 0], projection[1, 1] = 0.974278, 1.73205
    projection[2, 2], projection[2, 3], projection[3, 2] = (far + near) / (far - near), -2 * far * near / (far - near), 1
    return view, projection


def scene(name, spec, folder):
    """Color, depth and camera of one picture."""
    if "record" in spec:
        # Another recording can name its files itself.
        text = (Path(spec["camera"]) if "camera" in spec else RECORDS / f"{spec['record']}.txt").read_text(encoding="utf-8")
        color = np.fromfile(RECORDS / spec.get("color", f"{spec['record']}_color.raw"), np.float16).reshape(SIZE[1], SIZE[0], 4)
        color = (np.clip(color.astype(np.float32), 0, 1) * 255 + 0.5).astype(np.uint8)
        depth = np.fromfile(RECORDS / spec.get("depth", f"{spec['record']}_depth.raw"), np.float32).reshape(SIZE[1], SIZE[0])
        view, projection = (np.array([float(v) for v in re.search(rf"value {key} (.*)", text)[1].split()]).reshape(4, 4).T for key in ("view", "projection"))
    else:
        # A store picture has no depth. The ground is a plane at the height that the camera looks at.
        color = np.asarray(Image.open(PICTURES / f"{spec['picture']}.png").convert("RGBA"))[::-1].copy()
        view, projection = camera(spec["at"], spec["distance"], spec["yaw"], spec["pitch"])
        v, u = np.mgrid[0:SIZE[1], 0:SIZE[0]]
        way = np.stack([((u + 0.5) / SIZE[0] * 2 - 1) / projection[0, 0], ((v + 0.5) / SIZE[1] * 2 - 1) / projection[1, 1], np.ones_like(u, float)], -1) @ view[:3, :3]
        eye = -view[:3, :3].T @ view[:3, 3]
        z = np.where(way[..., 1] < -1e-4, (spec["at"][1] - eye[1]) / np.minimum(way[..., 1], -1e-4), 1e9)
        z = np.clip(z, 1, spec["distance"] * 10)
        if "sky" in spec:
            # From the top of the picture down, the sky ends at the first hard edge. What stands below it hides the clouds.
            top_down = color[::-1, :, :3].astype(int)
            even = np.vstack([np.ones((1, SIZE[0]), bool), np.abs(np.diff(top_down, axis=0)).max(-1) <= spec["sky"]])
            sky = np.logical_and.accumulate(even, axis=0)[::-1]
            z = np.where(sky, 1e9, np.minimum(z, spec["distance"] * 9))
        depth = np.clip(((projection[2, 2] + projection[2, 3] / z) + 1) / 2, 0, 1).astype(np.float32)
    color.tofile(folder / f"{name}.rgba8"); depth.astype(np.float32).tofile(folder / f"{name}.f32")
    eye = -view[:3, :3].T @ view[:3, 3]
    target = spec.get("at") or (eye + view[2, :3] * (eye[1] / -view[2, 1])).tolist()
    print(f"info: {name}: eye {eye.round().tolist()}, looks at {np.round(target).tolist()}")
    return [f"picture {SIZE[0]} {SIZE[1]} {(folder / f'{name}.rgba8').as_posix()} {(folder / f'{name}.f32').as_posix()}",
            f"view {numbers(view)}", f"projection {numbers(projection)}", "target " + " ".join(f"{v:.6g}" for v in target)]


def numbers(m):
    return " ".join(f"{x:.9g}" for x in m.T.flatten())


def way(points, part):
    """[at, distance, yaw, pitch, share of the closer picture] at one moment of a camera way of [moment, ...] rows."""
    before = max((p for p in points if p[0] <= part), key=lambda p: p[0]); after = min((p for p in points if p[0] >= part), key=lambda p: p[0])
    f = (part - before[0]) / max(after[0] - before[0], 1e-9); f = f * f * (3 - 2 * f)
    at = [a + (b - a) * f for a, b in zip(before[1], after[1])]
    return at, math.exp(math.log(before[2]) * (1 - f) + math.log(after[2]) * f), *(a + (b - a) * f for a, b in zip(before[3:], after[3:]))


def shot(s, seconds=0.0, part=0.0):
    wind = s.get("wind", [3.4, 1.6])
    hour = s.get("hour", 13); hour += (s.get("hour_to", hour) - hour) * part
    # Every bolt is a start time in the film and a place in the clouds.
    bolts = [(math.exp(-(seconds - t) * 7), place) for t, place in s.get("bolts", []) if seconds >= t]
    flash, place = max(bolts, default=(s.get("flash", 0), s.get("place", 0.4)))
    lines = [f"weather {s.get('weather', 0)} {hour:.4f} {s.get('night_light', 1)}", *(f"mix {k} {v}" for k, v in s.get("mix", {}).items()),
             f"noon {' '.join(map(str, s.get('noon', [0.31, 0.92, 0.11])))}", f"layer {s.get('layer', 1)}", f"quality {s.get('quality', 1)}",
             f"seconds {s.get('seconds', 40) + seconds}", f"flash {flash:.4f}", f"place {place}", f"ground {s.get('ground_light', 1)}",
             f"drift {s.get('drift', [0, 0])[0] - wind[0] * seconds:.6g} {s.get('drift', [0, 0])[1] - wind[1] * seconds:.6g}", "nobody"]
    lines += ["norings", *("ring " + " ".join(map(str, r)) for r in s.get("rings", []))]
    if "camera" in s:
        at, distance, yaw, pitch, share = way(s["camera"], part)
        view, projection = camera(at, distance, yaw, pitch)
        lines += [f"move {share:.4f} {numbers(view)} {numbers(projection)}", "target " + " ".join(f"{v:.6g}" for v in at)]
    for kind, x, z, radius, strength, seed, flash in s.get("bodies", []):
        lines.append(f"body {kind} {x + wind[0] * 0.35 * seconds:.6g} {s.get('ground', 5)} {z + wind[1] * 0.35 * seconds:.6g} {radius} {strength} {seed} {flash}")
    return lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("out", type=Path); parser.add_argument("shots", type=Path); parser.add_argument("--time", action="store_true")
    parser.add_argument("--slow-card", action="store_true")
    args = parser.parse_args()
    folder = args.out.resolve(); folder.mkdir(parents=True, exist_ok=True)
    book = json.loads(args.shots.read_text(encoding="utf-8"))
    lines, wanted, films, last = [], [], [], None
    for s in book["shots"]:
        if s["scene"] != last:
            spec = book["scenes"][s["scene"]]; last = s["scene"]
            lines += scene(last, spec, folder)
            if "closer" in spec:
                files, view, projection, _ = scene(f"{last}_closer", book["scenes"][spec["closer"]], folder)
                lines.append(" ".join(["second", *files.split()[3:], *view.split()[1:], *projection.split()[1:]]))
        lines += shot(s) + [f"save {(folder / s['name']).as_posix()}.raw"]; wanted.append(s["name"])
        if args.time: lines.append(f"time {s.get('time', 300)}")
        if s.get("film"):
            rate = s.get("rate", 20); speed = s.get("speed", 1)
            for i in range(int(s["film"] * rate)):
                lines += shot(s, i / rate * speed, i / (s['film'] * rate - 1)) + [f"save {(folder / s['name']).as_posix()}_{i:04d}.raw"]
            films.append((s["name"], int(s["film"] * rate), rate))
    (folder / "commands.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    result = subprocess.run([str(MOD / f"build/Release/cloud_preview{'_slow' if args.slow_card else ''}.exe"), str(folder / "commands.txt")], capture_output=True, text=True, timeout=600)
    if result.returncode: raise SystemExit(f"error: cloud_preview: {result.stderr[:3000]}")
    times = re.findall(r"time ([\d.]+) ms", result.stdout)
    print("info:", result.stdout.splitlines()[0], *(f"\nCOST {n}: {t} ms" for n, t in zip(wanted, times)))
    def load(path):
        im = Image.frombytes("RGBA", SIZE, path.read_bytes()).transpose(Image.FLIP_TOP_BOTTOM).convert("RGB"); path.unlink(); return im
    for name in wanted: load(folder / f"{name}.raw").save(folder / f"{name}.png")
    for name, count, rate in films:
        frames = folder / f"{name}_frames"; frames.mkdir(exist_ok=True)
        for i in range(count): load(folder / f"{name}_{i:04d}.raw").save(frames / f"{i:04d}.png", compress_level=1)
        print(f"info: {count} frames at {rate} per second in {frames}")


if __name__ == "__main__":
    main()
