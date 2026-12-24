"""Draw data/effect/environment_puff.png, the ball of cloud from which the effects build their clouds.

The game has round shapes with few, clear steps of light. The ball follows that: a lit top, a body and a shaded base.
"""
from pathlib import Path
import numpy as np
from PIL import Image

SIZE, FINE = 256, 4
# Circles of the outline: x, y, radius, in halves of the picture. The first ones lie behind.
LUMPS = ((0.00, 0.12, 0.60), (-0.44, 0.20, 0.38), (0.46, 0.18, 0.36), (-0.24, -0.24, 0.44), (0.26, -0.20, 0.42), (0.02, -0.40, 0.36), (-0.02, 0.40, 0.40))


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def main():
    n = SIZE * FINE
    y, x = np.mgrid[0:n, 0:n] / (n / 2) - 1 + 1 / n
    alpha, light = np.zeros((n, n)), np.full((n, n), 0.80)
    for cx, cy, r in LUMPS:
        away = np.hypot(x - cx, y - cy) / r
        inside = 1 - smooth(0.86, 1.0, away)
        height = np.sqrt(np.clip(1 - away ** 2, 0, 1))
        # The light comes from above and a little from the left.
        sun = (-(y - cy) / r) * 0.80 + (-(x - cx) / r) * 0.28 + height * 0.45
        own = 0.80 + 0.10 * smooth(-0.26, 0.02, sun) + 0.10 * smooth(0.44, 0.66, sun)
        light = light * (1 - inside) + own * inside
        alpha = np.maximum(alpha, inside)
    light *= 1 - 0.14 * smooth(0.05, 0.75, y)
    small = lambda a: a.reshape(SIZE, FINE, SIZE, FINE).mean((1, 3))
    alpha, light = small(alpha), small(light)
    # A cool tone in the shade, none in the light.
    tone = np.stack([light - (1 - light) * 0.10, light, light + (1 - light) * 0.22], -1)
    picture = np.dstack([np.clip(tone, 0, 1), alpha])
    target = Path(__file__).resolve().parents[1] / "data/effect/environment_puff.png"
    Image.fromarray((picture * 255 + 0.5).astype(np.uint8)).save(target, optimize=True)
    print(f"info: {target} {target.stat().st_size} bytes")


if __name__ == "__main__":
    main()
