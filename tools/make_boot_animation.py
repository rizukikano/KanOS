"""Make the start-up animation file kanofw.ani for the SD card.

    python tools\\make_boot_animation.py                 the KanOS animation
    python tools\\make_boot_animation.py my.gif          your own GIF, animated WebP, PNG or photo

Writes out/sdcard/kanofw.ani (--output changes that). Pictures are scaled to fit the 240 x 320 screen
and centred on black; anything past 10 seconds is cut. Needs Pillow (pip install pillow).

File layout, little-endian (src/ui/boot_animation.h):
  0    "KANI", u16 strips per frame (1-10), u16 milliseconds per frame, zeros up to 512
  512  frames: strips of 240 x 32 pixels, RGB565, top to bottom
"""
import argparse
import math
import struct
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont, ImageSequence

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "out" / "sdcard" / "kanofw.ani"
WIDTH, HEIGHT, STRIP_ROWS = 240, 320, 32
MAX_MS = 10000
STILL_MS = 1500


def rgb565(image):
    red, green, blue = (channel.tobytes() for channel in image.split())
    pixels = bytearray(2 * len(red))
    pixels[0::2] = [(g & 0x1C) << 3 | b >> 3 for g, b in zip(green, blue)]
    pixels[1::2] = [r & 0xF8 | g >> 5 for r, g in zip(red, green)]
    return bytes(pixels)


def pack(frames, fps):
    """The file for a list of equally sized RGB images, 240 wide and a multiple of 32 high."""
    header = struct.pack("<4sHH", b"KANI", frames[0].height // STRIP_ROWS, 1000 // fps)
    return header.ljust(512, b"\0") + b"".join(map(rgb565, frames))


def load(path, fps):
    source = Image.open(path)
    scale = min(WIDTH / source.width, HEIGHT / source.height)
    size = max(1, round(source.width * scale)), max(1, round(source.height * scale))
    height = math.ceil(size[1] / STRIP_ROWS) * STRIP_ROWS
    pictures, ends, end = [], [], 0
    for picture in ImageSequence.Iterator(source):
        end += picture.info.get("duration") or 100
        picture = picture.convert("RGBA").resize(size, Image.LANCZOS)
        frame = Image.new("RGB", (WIDTH, height))
        frame.paste(picture, ((WIDTH - size[0]) // 2, (height - size[1]) // 2), picture)
        pictures.append(frame)
        ends.append(end)
        if end >= MAX_MS:
            break
    if len(pictures) == 1:
        ends = [STILL_MS]
    frames, index = [], 0
    for time in range(0, min(ends[-1], MAX_MS), 1000 // fps):
        while ends[index] <= time:
            index += 1
        frames.append(pictures[index])
    return frames


def ease(value):
    value = min(1.0, max(0.0, value))
    return value * value * (3 - 2 * value)


def kanos_frame(time, letters):
    """Equalizer bars rise, settle into a line, and the name comes up from behind it."""
    scale, height, line_y = 4, 160, 104
    bars, pitch, accent = 23, 6, (255, 0, 0)
    image = Image.new("RGB", (WIDTH * scale, height * scale))
    draw = ImageDraw.Draw(image)
    for bar in range(bars):
        distance = abs(bar - bars // 2) / (bars // 2)
        appear = ease((time - 0.25 * distance) / 0.15)
        if appear == 0:
            continue
        level = ease((time - 0.2 - 0.15 * distance) / 0.35) * (1 - ease((time - 1.1 - 0.2 * distance) / 0.35))
        wave = 0.55 + 0.3 * math.sin(time * 9 + bar * 0.9) + 0.15 * math.sin(time * 15 - bar * 1.7)
        half = 1 + 44 * level * wave * (1 - 0.75 * distance ** 2)
        wide = 3 + (pitch - 3) * ease((time - 1.35) / 0.25)
        x = WIDTH / 2 + (bar - bars // 2) * pitch
        glow = min(1.0, half / 40) * 0.75
        color = tuple(round((channel + (255 - channel) * glow) * appear) for channel in accent)
        draw.rounded_rectangle([(x - wide / 2) * scale, (line_y - half) * scale,
                                (x + wide / 2) * scale - 1, (line_y + half) * scale - 1],
                               radius=min(1.5, half) * scale if wide < pitch else 0, fill=color)
    name = Image.new("L", image.size)
    for index, (letter, x) in enumerate(letters):
        rise = ease((time - 1.35 - 0.07 * index) / 0.4)
        if rise > 0:
            glyph = Image.new("L", image.size)
            ImageDraw.Draw(glyph).text((x * scale, (92 + 40 * (1 - rise)) * scale), letter,
                                       font=FONT, fill=round(255 * rise), anchor="ls")
            name = ImageChops.lighter(name, glyph)
    pen = ImageDraw.Draw(name)
    pen.rectangle([0, (line_y - 3) * scale, name.width, name.height], fill=0)
    image.paste((255, 255, 255), mask=name)
    return image.resize((WIDTH, height), Image.LANCZOS)


def kanos(fps):
    gap = 1
    widths = [FONT.getlength(letter) / 4 for letter in "KanOS"]
    x = (WIDTH - sum(widths) - gap * 4) / 2
    letters = []
    for letter, width in zip("KanOS", widths):
        letters.append((letter, x))
        x += width + gap
    return [kanos_frame(index / fps, letters) for index in range(round(2.4 * fps))]


FONT = None


def main():
    global FONT
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", nargs="?", type=Path)
    parser.add_argument("--fps", type=int, default=20, choices=range(1, 31), metavar="1-30")
    parser.add_argument("--output", type=Path, default=OUTPUT)
    args = parser.parse_args()
    if args.source:
        frames = load(args.source, args.fps)
    else:
        FONT = ImageFont.truetype(str(ROOT / "assets" / "fonts" / "Inter-Bold.ttf"), 42 * 4)
        frames = kanos(args.fps)
    data = pack(frames, args.fps)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    print(f"{args.output}: {len(frames)} frames, {len(frames) / args.fps:.1f} s, "
          f"{len(data) / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
