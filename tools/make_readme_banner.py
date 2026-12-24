"""Make the README banner: the KanOS name animation over three framed screens.

    python tools\\make_readme_banner.py

Writes assets/screenshots/banner.webp from the screenshots there (tools/ui_preview.py makes those).
Needs Pillow (pip install pillow).
"""
import math

from PIL import Image, ImageChops, ImageDraw, ImageFont

from make_boot_animation import ROOT, ease

SHOTS = ROOT / "assets" / "screenshots"
WIDTH, HEIGHT = 1680, 1080
HEAD = 370
LINE_Y = 270
FPS = 25
SECONDS = 2.6
PANEL, EDGE, RED = (10, 10, 12), (48, 48, 54), (255, 0, 0)
SCREENS = (("home", 150, 450, 390), ("now-playing", 600, 390, 480), ("lock", 1140, 450, 390))
FONT = ImageFont.truetype(str(ROOT / "assets" / "fonts" / "Inter-Bold.ttf"), 170)


def rounded(size, radius):
    mask = Image.new("L", (size[0] * 4, size[1] * 4))
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, mask.width - 1, mask.height - 1], radius * 4, fill=255)
    return mask.resize(size, Image.LANCZOS)


def panel():
    image = Image.new("RGB", (WIDTH, HEIGHT), EDGE)
    image.paste(PANEL, (3, 3), rounded((WIDTH - 6, HEIGHT - 6), 37))
    for name, x, y, width in SCREENS:
        size = width, width * 4 // 3
        shot = Image.open(SHOTS / f"{name}.png").convert("RGB").resize(size, Image.LANCZOS)
        image.paste(EDGE, (x - 4, y - 4), rounded((size[0] + 8, size[1] + 8), 28))
        image.paste(shot, (x, y), rounded(size, 24))
    return image


def head(time, base):
    """Equalizer bars rise across the panel and settle into a line; the name comes up from behind it."""
    image = base.copy()
    draw = ImageDraw.Draw(image)
    bars, pitch = 69, 20
    for bar in range(bars):
        distance = abs(bar - bars // 2) / (bars // 2)
        appear = ease((time - 0.3 * distance) / 0.15)
        if appear == 0:
            continue
        level = ease((time - 0.2 - 0.2 * distance) / 0.35) * (1 - ease((time - 1.1 - 0.2 * distance) / 0.35))
        wave = 0.55 + 0.3 * math.sin(time * 9 + bar * 0.9) + 0.15 * math.sin(time * 15 - bar * 1.7)
        half = 3 + 85 * level * wave * (1 - 0.75 * distance ** 2)
        wide = 8 + (pitch - 8) * ease((time - 1.35) / 0.25)
        x = WIDTH / 2 + (bar - bars // 2) * pitch
        color = tuple(round(back + (red - back) * appear) for back, red in zip(PANEL, RED))
        draw.rounded_rectangle([x - wide / 2, LINE_Y - half, x + wide / 2, LINE_Y + half],
                               radius=min(4, half) if wide < pitch else 0, fill=color)
    name = Image.new("L", image.size)
    x = (WIDTH - FONT.getlength("KanOS")) / 2
    for index, letter in enumerate("KanOS"):
        rise = ease((time - 1.35 - 0.07 * index) / 0.4)
        glyph = Image.new("L", image.size)
        ImageDraw.Draw(glyph).text((x, 228 + 160 * (1 - rise)), letter, font=FONT,
                                   fill=round(255 * rise), anchor="ls")
        name = ImageChops.lighter(name, glyph)
        x += FONT.getlength(letter)
    ImageDraw.Draw(name).rectangle([0, LINE_Y - 6, WIDTH, HEAD], fill=0)
    image.paste((255, 255, 255), mask=name)
    return image


def main():
    base = panel()
    corners = rounded((WIDTH, HEIGHT), 40)
    top = base.crop((0, 0, WIDTH, HEAD))
    frames = []
    for index in range(round(SECONDS * FPS)):
        frame = base.copy()
        frame.paste(head(index / FPS, top), (0, 0))
        frame.putalpha(corners)
        frames.append(frame)
    target = SHOTS / "banner.webp"
    frames[0].save(target, save_all=True, append_images=frames[1:], duration=1000 // FPS, loop=1,
                   quality=88, method=4)
    print(f"{target}: {len(frames)} frames, {target.stat().st_size / 1e6:.2f} MB")


if __name__ == "__main__":
    main()
