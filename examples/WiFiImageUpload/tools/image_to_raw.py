#!/usr/bin/env python3
"""Convert an image to the raw 1-bit frame used by WiFiImageUpload.ino.

Output: 5624 bytes, 19 bytes per row (152 px), MSB first,
1 = black, 0 = white, top-left pixel first.

Example:
    python3 image_to_raw.py photo.jpg -o frame.bin --fit contain --threshold 140
    curl --data-binary @frame.bin http://192.168.1.42/upload
"""

import argparse
import sys

try:
    from PIL import Image
except ImportError:
    sys.exit("Pillow is required: python3 -m pip install pillow")

WIDTH, HEIGHT = 152, 296
ROW_BYTES = (WIDTH + 7) // 8


def prepare_image(src, fit):
    sw, sh = src.size
    if fit == "stretch":
        return src.resize((WIDTH, HEIGHT), Image.LANCZOS)

    scale = min(WIDTH / sw, HEIGHT / sh) if fit == "contain" else max(WIDTH / sw, HEIGHT / sh)
    new_w = max(1, round(sw * scale))
    new_h = max(1, round(sh * scale))
    resized = src.resize((new_w, new_h), Image.LANCZOS)
    canvas = Image.new("RGB", (WIDTH, HEIGHT), "white")
    canvas.paste(resized, ((WIDTH - new_w) // 2, (HEIGHT - new_h) // 2))
    return canvas


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", help="image file readable by Pillow")
    parser.add_argument("-o", "--output", default="-",
                        help="output file (default: stdout)")
    parser.add_argument("--fit", choices=("contain", "cover", "stretch"),
                        default="contain", help="how to fit the image (default: contain)")
    parser.add_argument("--threshold", type=int, default=128,
                        help="luminance below this value becomes black (1..254, default: 128)")
    parser.add_argument("--invert", action="store_true",
                        help="swap black and white")
    args = parser.parse_args()

    if not 0 <= args.threshold <= 255:
        parser.error("--threshold must be between 0 and 255")

    with Image.open(args.input) as raw:
        image = prepare_image(raw.convert("RGB"), args.fit)

    gray = image.convert("L")
    pixels = gray.load()
    frame = bytearray(ROW_BYTES * HEIGHT)
    for y in range(HEIGHT):
        for x in range(WIDTH):
            black = pixels[x, y] < args.threshold
            if args.invert:
                black = not black
            if black:
                frame[y * ROW_BYTES + (x >> 3)] |= 0x80 >> (x & 7)

    if args.output == "-":
        sys.stdout.buffer.write(frame)
    else:
        with open(args.output, "wb") as out:
            out.write(frame)


if __name__ == "__main__":
    main()
