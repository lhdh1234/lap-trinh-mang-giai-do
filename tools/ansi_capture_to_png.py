#!/usr/bin/env python3
"""Render a tmux ANSI pane capture as a PNG preview."""
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


SGR = re.compile(r"\x1b\[([0-9;]*)m")
CELL_W, CELL_H = 12, 22
BG = (6, 18, 22)


def _app_palette():
    """Slots 16.. are redefined by the game (graphics.c rgb[] table); mirror that in previews."""
    src = (Path(__file__).resolve().parents[1] / "src/ui/graphics.c").read_text(encoding="utf-8")
    body = src[src.index("rgb[PIX_COLOR_COUNT][3]={") :].split("};")[0]
    return {16 + i: tuple(map(int, m)) for i, m in enumerate(re.findall(r"\{(\d+),(\d+),(\d+)\}", body))}


APP_PALETTE = _app_palette()


def palette(index):
    if index in APP_PALETTE:
        return APP_PALETTE[index]
    basic = [
        (0, 0, 0), (205, 0, 0), (0, 205, 0), (205, 205, 0),
        (0, 0, 238), (205, 0, 205), (0, 205, 205), (229, 229, 229),
        (127, 127, 127), (255, 0, 0), (0, 255, 0), (255, 255, 0),
        (92, 92, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255),
    ]
    if index < 16:
        return basic[index]
    if index < 232:
        n = index - 16
        return tuple(55 + v * 40 if v else 0 for v in (n // 36, (n // 6) % 6, n % 6))
    value = 8 + (index - 232) * 10
    return value, value, value


def apply_sgr(params, fg, bg):
    values = [int(value) if value else 0 for value in params.split(";")]
    i = 0
    while i < len(values):
        code = values[i]
        if code == 0:
            fg, bg = 7, None
        elif 30 <= code <= 37:
            fg = code - 30
        elif 90 <= code <= 97:
            fg = code - 90 + 8
        elif code == 39:
            fg = 7
        elif 40 <= code <= 47:
            bg = code - 40
        elif 100 <= code <= 107:
            bg = code - 100 + 8
        elif code == 49:
            bg = None
        elif code in (38, 48) and i + 2 < len(values) and values[i + 1] == 5:
            if code == 38:
                fg = values[i + 2]
            else:
                bg = values[i + 2]
            i += 2
        i += 1
    return fg, bg


def main():
    source = Path(sys.argv[1]).read_text(encoding="utf-8")
    rows = source.splitlines()
    font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 17)
    width = max((len(SGR.sub("", row)) for row in rows), default=0)
    image = Image.new("RGB", (width * CELL_W, len(rows) * CELL_H), BG)
    draw = ImageDraw.Draw(image)
    for row_index, row in enumerate(rows):
        fg, bg = 7, None
        column = 0
        cursor = 0
        for match in SGR.finditer(row):
            text = row[cursor:match.start()]
            for char in text:
                x, y = column * CELL_W, row_index * CELL_H
                background = BG if bg is None else palette(bg)
                foreground = palette(fg)
                if char == "▀":
                    draw.rectangle((x, y, x + CELL_W - 1, y + CELL_H // 2), fill=foreground)
                    draw.rectangle((x, y + CELL_H // 2, x + CELL_W - 1, y + CELL_H - 1), fill=background)
                elif char == "▄":
                    draw.rectangle((x, y, x + CELL_W - 1, y + CELL_H // 2), fill=background)
                    draw.rectangle((x, y + CELL_H // 2, x + CELL_W - 1, y + CELL_H - 1), fill=foreground)
                elif char not in (" ", "\t"):
                    draw.rectangle((x, y, x + CELL_W - 1, y + CELL_H - 1), fill=background)
                    draw.text((x, y - 1), char, font=font, fill=foreground)
                elif bg is not None:
                    draw.rectangle((x, y, x + CELL_W - 1, y + CELL_H - 1), fill=background)
                column += 1
            fg, bg = apply_sgr(match.group(1), fg, bg)
            cursor = match.end()
        for char in row[cursor:]:
            if char not in (" ", "\t"):
                draw.text((column * CELL_W, row_index * CELL_H - 1), char, font=font, fill=palette(fg))
            column += 1
    output = Path(sys.argv[2])
    output.parent.mkdir(parents=True, exist_ok=True)
    image.save(output)
    print(output)


if __name__ == "__main__":
    main()
