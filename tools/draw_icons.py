"""Draws the pictures of the buttons in the build bar into assets/: white shapes with a light grey side, as on the buttons of the game."""
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

SIZE, SCALE = 128, 8
WHITE, GREY = 255, 196
OUT = Path(__file__).resolve().parents[1] / "assets"


def mask(draw):
    """A shape from a function that draws into a large picture, in units of the final picture."""
    big = Image.new("L", (SIZE * SCALE,) * 2)
    draw(ImageDraw.Draw(big))
    return big


def circle(d, x, y, r, fill=255): d.ellipse([(x - r) * SCALE, (y - r) * SCALE, (x + r) * SCALE, (y + r) * SCALE], fill=fill)
def shape(d, points, fill=255): d.polygon([(x * SCALE, y * SCALE) for x, y in points], fill=fill)


def cloud(x, y, size, grow=0.0):
    def draw(d):
        for cx, cy, r in ((-30, 6, 19), (-8, -11, 26), (20, -2, 21), (36, 9, 16)): circle(d, x + cx * size, y + cy * size, r * size + grow)
        d.rounded_rectangle([(x - 30 * size - grow) * SCALE, (y + 2 * size) * SCALE, (x + 36 * size + grow) * SCALE, (y + 25 * size + grow) * SCALE], radius=int(10 * size * SCALE), fill=255)
    return mask(draw)


def moved(m, x, y):
    out = Image.new("L", m.size)
    out.paste(m, (int(x * SCALE), int(y * SCALE)))
    return out


class Picture:
    def __init__(self): self.tone, self.alpha = Image.new("L", (SIZE * SCALE,) * 2, WHITE), Image.new("L", (SIZE * SCALE,) * 2)
    def add(self, m, tone=WHITE):
        self.tone.paste(tone, mask=m); self.alpha = ImageChops.lighter(self.alpha, m); return self
    def cut(self, m): self.alpha = ImageChops.subtract(self.alpha, m); return self
    def solid(self, m, x=6, y=-6):
        """The light comes from the upper right, so the lower left side is grey."""
        self.add(m, GREY); return self.add(ImageChops.multiply(m, moved(m, x, y)))
    def save(self, name):
        small = (SIZE, SIZE)
        tone, alpha = self.tone.resize(small, Image.LANCZOS), self.alpha.resize(small, Image.LANCZOS)
        Image.merge("RGBA", (tone, tone, tone, alpha)).save(OUT / f"{name}.png", optimize=True)


def drop(x, y, size=1.0):
    return mask(lambda d: (circle(d, x, y, 7 * size), shape(d, [(x + 5 * size, y - 19 * size), (x - 6.7 * size, y - 2 * size), (x + 6.7 * size, y + 2 * size)])))


def flake(x, y, r):
    import math
    def draw(d):
        for i in range(3):
            a = math.pi / 3 * i + math.pi / 6
            d.line([((x - math.cos(a) * r) * SCALE, (y - math.sin(a) * r) * SCALE), ((x + math.cos(a) * r) * SCALE, (y + math.sin(a) * r) * SCALE)], fill=255, width=int(4.4 * SCALE))
            for s in (-1, 1): circle(d, x + s * math.cos(a) * r, y + s * math.sin(a) * r, 2.6)
    return mask(draw)


def rays(x, y, inner, outer, count, wide):
    import math
    def draw(d):
        for i in range(count):
            a = 2 * math.pi * i / count - math.pi / 2
            side = wide / 2
            c, s = math.cos(a), math.sin(a)
            shape(d, [(x + c * inner - s * side, y + s * inner + c * side), (x + c * inner + s * side, y + s * inner - c * side), (x + c * outer + s * side * 0.55, y + s * outer - c * side * 0.55),
                      (x + c * outer - s * side * 0.55, y + s * outer + c * side * 0.55)])
    return mask(draw)


def main():
    OUT.mkdir(exist_ok=True)
    top = cloud(61, 46, 1.15)
    Picture().solid(cloud(62, 60, 1.17), 7, -7).save("clouds")
    rain = Picture().solid(top)
    for x, y in ((36, 101), (62, 111), (88, 101)): rain.solid(drop(x, y), 3, -2)
    rain.save("rain")
    bolt = [(70, 62), (42, 97), (60, 97), (50, 124), (86, 85), (67, 85), (80, 62)]
    grown = mask(lambda d: (shape(d, bolt), d.line([(x * SCALE, y * SCALE) for x, y in bolt + bolt[:2]], fill=255, width=10 * SCALE, joint="curve")))
    Picture().solid(top).cut(grown).solid(mask(lambda d: shape(d, bolt)), 4, -1).save("storm")
    snow = Picture().solid(top)
    for x, y in ((35, 99), (62, 110), (89, 99)): snow.add(flake(x, y, 11))
    snow.save("snow")
    cross = [((84, 78), (112, 106)), ((112, 78), (84, 106))]
    def line(wide): return mask(lambda d: [(d.line([(x * SCALE, y * SCALE) for x, y in row], fill=255, width=int(wide * SCALE)), [circle(d, x, y, wide / 2) for x, y in row]) for row in cross])
    Picture().solid(cloud(54, 56, 1.12), 7, -7).cut(line(24)).solid(line(12), 3, -2).save("remove")
    Picture().add(rays(64, 64, 37, 58, 8, 13)).solid(mask(lambda d: circle(d, 64, 64, 29)), 7, -7).save("sun")
    behind = Picture().add(rays(80, 46, 29, 44, 8, 10)).solid(mask(lambda d: circle(d, 80, 46, 23)), 6, -6)
    behind.cut(cloud(54, 82, 1.05, 5)).solid(cloud(54, 82, 1.05), 7, -7).save("weather")
    print("info: 7 pictures in", OUT)


if __name__ == "__main__": main()
