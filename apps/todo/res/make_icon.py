"""Draws res/app.ico for To-do in BatteryHub's style: three list rows, the first two ticked, on the same dark slate tile
with a pale border as the other Krispy apps. Needs Python 3 and Pillow. Each size is drawn 8x larger and scaled down
for smooth edges; Pillow stores every size as PNG (a small exe).
"""
import os
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
SIZES = [16, 20, 24, 32, 40, 48, 64, 256]
SUPER = 8
PLATE, BORDER, WHITE = (36, 45, 60, 255), (143, 157, 180, 255), (255, 255, 255, 255)
DIM, GREEN = (255, 255, 255, 150), (102, 187, 106, 255)


def plate(n):
    """BatteryHub's tile (apps/batteryhub/res/make_icon.py): dark slate, rounded, a pale border."""
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    m = round(n * 0.032)
    ImageDraw.Draw(img).rounded_rectangle((m, m, n - m - 1, n - m - 1), radius=round(n * 0.21), fill=PLATE,
                                          outline=BORDER, width=max(1, round(n * 0.045)))
    return img


def draw(size):
    n = size * SUPER
    img = plate(n)
    layer = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(layer)
    u = n / 32.0
    for i, y in enumerate((9.0, 16.0, 23.0)):
        done = i < 2
        box = [6.0 * u, (y - 2.8) * u, 11.6 * u, (y + 2.8) * u]
        if done:
            d.rounded_rectangle(box, radius=1.6 * u, fill=GREEN)
            d.line([(7.4 * u, y * u), (8.6 * u, (y + 1.3) * u), (10.4 * u, (y - 1.4) * u)], fill=WHITE,
                   width=round(1.3 * u), joint="curve")
        else:
            d.rounded_rectangle(box, radius=1.6 * u, outline=WHITE, width=round(1.3 * u))
        d.rounded_rectangle([14.0 * u, (y - 1.1) * u, 26.0 * u, (y + 1.1) * u], radius=1.1 * u, fill=DIM if done else WHITE)
    img.alpha_composite(layer)
    return img.resize((size, size), Image.LANCZOS)


def main():
    frames = [draw(s) for s in SIZES]
    frames[-1].save(os.path.join(HERE, "app.ico"), format="ICO", sizes=[(s, s) for s in SIZES], append_images=frames[:-1])
    print("wrote app.ico")


if __name__ == "__main__":
    main()
