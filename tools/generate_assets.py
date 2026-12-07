#!/usr/bin/env python3
"""Generate the project's original, palette-limited Conquest pixel art PNGs."""
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets" / "sprites"
OUTLINE = (24, 32, 37, 255)
STONE_DARK = (57, 67, 73, 255)
STONE = (103, 113, 119, 255)
STONE_LIGHT = (153, 162, 162, 255)
STONE_HI = (195, 198, 187, 255)
TEAM_DARK = (113, 53, 55, 255)
TEAM = (211, 91, 83, 255)
TEAM_LIGHT = (241, 139, 112, 255)
GOLD_DARK = (119, 80, 38, 255)
GOLD = (192, 145, 65, 255)
TORCH = (248, 201, 103, 255)
GRASS_DARK = (22, 59, 36, 255)
GRASS = (39, 91, 48, 255)
GRASS_LIGHT = (70, 133, 62, 255)
DIRT_DARK = (78, 56, 39, 255)
DIRT = (133, 95, 55, 255)
DIRT_LIGHT = (177, 133, 75, 255)
BG = (6, 18, 22, 255)


def canvas(size):
    return Image.new("RGBA", size, (0, 0, 0, 0))


def save(img, name):
    img.save(OUT / name, optimize=True)


def P(W, H, fx, fy):
    return (round(fx * (W - 1)), round(fy * (H - 1)))


def poly(d, W, H, pts, fill, outline=OUTLINE):
    d.polygon([P(W, H, x, y) for x, y in pts], fill=fill, outline=outline)


def block(d, x0, y0, x1, y1, bricks=False):
    """Stone wall segment: outline, lit left edge, shaded right edge, optional brick courses."""
    d.rectangle((x0, y0, x1, y1), fill=STONE, outline=STONE_DARK)  # lighter than OUTLINE so walls read against the dark ground
    if x1 - x0 >= 3 and y1 - y0 >= 3:
        d.line((x0 + 1, y0 + 1, x0 + 1, y1 - 1), fill=STONE_LIGHT)
        d.line((x1 - 1, y0 + 1, x1 - 1, y1 - 1), fill=STONE_DARK)
        d.line((x0 + 1, y0 + 1, x1 - 1, y0 + 1), fill=STONE_HI)
    if bricks:
        for n, yy in enumerate(range(y0 + 4, y1, 3)):
            d.line((x0 + 2, yy, x1 - 2, yy), fill=STONE_DARK)
            for xx in range(x0 + 3 + (n % 2) * 2, x1 - 1, 4):
                d.point((xx, yy + 1), fill=STONE_DARK)


def roof(d, x0, x1, yb, rh):
    mid = (x0 + x1) // 2
    d.polygon(((x0, yb), (mid, yb - rh), (x1, yb)), fill=TEAM_DARK, outline=OUTLINE)
    d.polygon(((x0 + 1, yb - 1), (mid, yb - rh + 2), (mid, yb - 1)), fill=TEAM)
    if rh >= 5:
        d.line((x0 + 2, yb - 2, mid - 1, yb - rh + 3), fill=TEAM_LIGHT)
    if rh >= 9:  # shingle courses
        for r in range(yb - 3, yb - rh + 3, -3):
            half = (x1 - x0) * (r - (yb - rh)) // (2 * rh)
            d.line((mid - half + 2, r, mid + half - 2, r), fill=TEAM_DARK)
    return mid, yb - rh


def flag(d, x, y, h):
    d.line((x, y - h, x, y), fill=STONE_HI)
    d.rectangle((x + 1, y - h, x + 3, y - h + 1), fill=TEAM, outline=None)
    d.point((x + 1, y - h), fill=TEAM_LIGHT)


def castle(W):
    """Three-tower castle: tall central keep, two flanking towers, curtain wall and gate."""
    H = round(W * 0.86)
    im = canvas((W, H)); d = ImageDraw.Draw(im)
    mid_size, big = W >= 16, W >= 22
    tw = max(3, round(W * 0.22))
    kw = max(4, round(W * 0.30)); kw += (W - kw) % 2
    kx0 = (W - kw) // 2; kx1 = kx0 + kw - 1
    rh_k = max(3, round((kw + 2) * 0.85)); fh = 3 if mid_size else 0
    kt = fh + rh_k
    st = kt + round((H - 1 - kt) * 0.32)
    rh_s = max(3, round((tw + 2) * 0.8))
    lx0, lx1, rx0, rx1 = 1, tw, W - 1 - tw, W - 2
    wt = st + round((H - 1 - st) * 0.38)
    block(d, lx1, wt, rx0, H - 1, big)
    for x in range(lx1 + 2, rx0 - 1, 2):
        d.point((x, wt - 1), fill=STONE_LIGHT)
    block(d, lx0, st, lx1, H - 1, big); block(d, rx0, st, rx1, H - 1, big)
    block(d, kx0, kt, kx1, H - 1, big)
    # Roofs and standards (team coloured).
    mid, apex = roof(d, kx0 - 1, kx1 + 1, kt, rh_k)
    if fh: flag(d, mid, apex, fh)
    for x0, x1 in ((lx0 - 1, lx1 + 1), (rx0 - 1, rx1 + 1)):
        m, a = roof(d, x0, x1, st, rh_s)
        if big and a >= 3: flag(d, m, a, 2)
    # Arrow slits and torches.
    if mid_size:
        d.line((mid, kt + 2, mid, kt + 3), fill=OUTLINE)
        for x in ((lx0 + lx1) // 2, (rx0 + rx1) // 2): d.line((x, st + 2, x, st + 3), fill=OUTLINE)
    if big and W < 34:
        d.line((kx0 + 1, kt + 6, kx0 + 1, kt + 7), fill=OUTLINE); d.line((kx1 - 1, kt + 6, kx1 - 1, kt + 7), fill=OUTLINE)
    if W >= 34:  # framed, lit windows on every tower; banner on the keep
        def win(cx, y):
            d.rectangle((cx - 1, y, cx, y + 3), fill=GOLD_DARK, outline=OUTLINE); d.point((cx - 1, y + 1), fill=TORCH)
        win(mid, kt + 4); win((lx0 + lx1) // 2, st + 4); win((rx0 + rx1) // 2, st + 4)
        win(mid, kt + 12)
        d.rectangle((mid - 2, kt + 18, mid + 1, kt + 24), fill=TEAM, outline=OUTLINE)
        d.line((mid - 1, kt + 19, mid - 1, kt + 23), fill=TEAM_LIGHT)
        d.polygon(((mid - 2, kt + 25), (mid + 1, kt + 25), (mid - 0, kt + 27)), fill=TEAM, outline=OUTLINE)
    # Gateway with portcullis.
    gw = max(2, round(W * 0.15)); gx0 = (W - gw) // 2
    gh = max(3, round((H - 1 - wt) * 0.85))
    d.rectangle((gx0 - 1, H - gh - 1, gx0 + gw, H - 1), fill=STONE_DARK, outline=OUTLINE)
    d.rectangle((gx0, H - gh, gx0 + gw - 1, H - 1), fill=OUTLINE)
    if gw >= 3: d.line((gx0 + gw // 2, H - gh + 1, gx0 + gw // 2, H - 2), fill=GOLD_DARK)
    d.point((gx0, H - gh), fill=STONE_DARK); d.point((gx0 + gw - 1, H - gh), fill=STONE_DARK)
    if big:
        d.point((gx0 - 3, H - gh), fill=TORCH); d.point((gx0 + gw + 2, H - gh), fill=TORCH)
        d.point((gx0 - 3, H - gh + 1), fill=GOLD); d.point((gx0 + gw + 2, H - gh + 1), fill=GOLD)
    return im


def knight(H):
    """Armoured knight with plumed helm, team cape, shield and raised sword."""
    W = round(H * 0.8)
    im = canvas((W, H)); d = ImageDraw.Draw(im)
    poly(d, W, H, ((0.28, 0.30), (0.72, 0.30), (0.86, 0.90), (0.14, 0.90)), TEAM_DARK)
    for x0, x1 in ((0.30, 0.46), (0.54, 0.70)):
        d.rectangle((*P(W, H, x0, 0.74), *P(W, H, x1, 1.0)), fill=STONE, outline=OUTLINE)
    d.rectangle((*P(W, H, 0.28, 0.36), *P(W, H, 0.72, 0.78)), fill=STONE_LIGHT, outline=OUTLINE)
    d.line((*P(W, H, 0.34, 0.42), *P(W, H, 0.34, 0.72)), fill=STONE_HI)
    d.line((*P(W, H, 0.28, 0.62), *P(W, H, 0.72, 0.62)), fill=GOLD_DARK)
    d.rectangle((*P(W, H, 0.32, 0.10), *P(W, H, 0.68, 0.38)), fill=STONE_HI, outline=OUTLINE)
    d.rectangle((*P(W, H, 0.40, 0.20), *P(W, H, 0.62, 0.27)), fill=OUTLINE)
    poly(d, W, H, ((0.36, 0.12), (0.56, 0.0), (0.70, 0.14)), TEAM)
    poly(d, W, H, ((0.0, 0.38), (0.26, 0.34), (0.28, 0.62), (0.14, 0.80), (0.0, 0.62)), TEAM)
    d.point(P(W, H, 0.14, 0.52), fill=GOLD)
    d.line((*P(W, H, 0.74, 0.52), *P(W, H, 1.0, 0.04)), fill=STONE_HI, width=2 if H >= 22 else 1)
    d.line((*P(W, H, 0.66, 0.50), *P(W, H, 0.94, 0.50)), fill=GOLD)
    return im


def mine(W):
    """Rocky hillside with a timber-framed mine door, ore flecks and a pickaxe."""
    H = round(W * 0.85)
    im = canvas((W, H)); d = ImageDraw.Draw(im)
    poly(d, W, H, ((0, 1.0), (0.05, 0.55), (0.24, 0.18), (0.42, 0.30), (0.64, 0.02), (0.92, 0.44), (1.0, 1.0)), STONE_DARK)
    poly(d, W, H, ((0.08, 0.96), (0.12, 0.56), (0.25, 0.26), (0.40, 0.36), (0.64, 0.10), (0.74, 0.50), (0.60, 0.96)), STONE, STONE)
    d.line((*P(W, H, 0.26, 0.28), *P(W, H, 0.14, 0.52)), fill=STONE_HI)
    d.line((*P(W, H, 0.64, 0.10), *P(W, H, 0.52, 0.34)), fill=STONE_HI)
    d.rectangle((*P(W, H, 0.26, 0.42), *P(W, H, 0.74, 1.0)), fill=DIRT_DARK, outline=OUTLINE)
    d.rectangle((*P(W, H, 0.36, 0.54), *P(W, H, 0.64, 1.0)), fill=OUTLINE)
    d.line((*P(W, H, 0.28, 0.46), *P(W, H, 0.72, 0.46)), fill=DIRT_LIGHT)
    d.line((*P(W, H, 0.30, 0.50), *P(W, H, 0.30, 0.96)), fill=DIRT)
    d.line((*P(W, H, 0.70, 0.50), *P(W, H, 0.70, 0.96)), fill=DIRT)
    for fx, fy, c in ((0.10, 0.80, GOLD), (0.88, 0.78, STONE_LIGHT), (0.82, 0.62, GOLD)):
        d.point(P(W, H, fx, fy), fill=c)
    if W >= 16:
        d.line((*P(W, H, 0.80, 0.14), *P(W, H, 0.95, 0.40)), fill=DIRT_LIGHT)
        d.line((*P(W, H, 0.72, 0.18), *P(W, H, 0.92, 0.08)), fill=STONE_HI)
    return im


def tree(W, v=0):
    H = round(W * 1.45)
    im = canvas((W, H)); d = ImageDraw.Draw(im)
    cx = W // 2; trunk_h = max(2, round(H * 0.18)); crown_h = H - trunk_h
    tiers = 2 if W < 9 else 3
    tw = max(1, round(W * 0.2))
    d.rectangle((cx - tw // 2, H - trunk_h, cx - tw // 2 + tw - 1, H - 1), fill=DIRT_DARK)
    th = round(crown_h * (0.62 if tiers == 2 else 0.5))
    for i in range(tiers):
        apex = round(i * (crown_h - th) / (tiers - 1)); base = apex + th - 1
        half = round((W / 2 - 0.5) * (0.6 + 0.4 * i / (tiers - 1))) + (1 if (v + i) % 3 == 0 and W > 8 else 0)
        half = min(half, cx)
        d.polygon(((cx - half, base), (cx, apex), (cx + half, base)), fill=GRASS_DARK, outline=OUTLINE)
        if half >= 2:
            d.polygon(((cx - half + 1, base - 1), (cx, apex + 1), (cx, base - 1)), fill=GRASS)
            if half >= 3: d.point((cx - half // 2, base - 2), fill=GRASS_LIGHT)
    return im


def mountain(W, v=0):
    H = max(4, round(W * 0.62))
    im = canvas((W, H)); d = ImageDraw.Draw(im)
    peak = 0.55 + 0.08 * (v - 1)
    poly(d, W, H, ((0, 1.0), (0.2, 0.5 + 0.06 * v), (0.33, 0.66), (peak, 0.0), (0.82, 0.42), (1.0, 1.0)), STONE_DARK)
    poly(d, W, H, ((0.08, 0.96), (0.22, 0.58 + 0.06 * v), (0.34, 0.72), (peak, 0.12), (peak, 0.96)), STONE, STONE)
    if W >= 10:
        poly(d, W, H, ((peak, 0.0), (peak - 0.14, 0.30), (peak - 0.05, 0.25), (peak + 0.03, 0.33), (peak + 0.13, 0.27)), STONE_HI, STONE_HI)
        d.line((*P(W, H, 0.12, 0.92), *P(W, H, 0.36, 0.92)), fill=STONE_LIGHT)
    return im


def grass(W, v=0):
    H = max(3, round(W * 0.5))
    im = canvas((W, H)); d = ImageDraw.Draw(im)
    for n, x in enumerate(range(1, W - 1, 2)):
        top = (n + v) % 2
        d.line((x, H - 1, x, top), fill=GRASS_LIGHT if n % 2 else GRASS)
    d.line((0, H - 1, W - 1, H - 1), fill=GRASS_DARK)
    return im


def rock(W):
    H = max(3, round(W * 0.65))
    im = canvas((W, H)); d = ImageDraw.Draw(im)
    poly(d, W, H, ((0, 1.0), (0.15, 0.3), (0.55, 0.0), (0.9, 0.35), (1.0, 1.0)), STONE_DARK)
    d.point(P(W, H, 0.35, 0.3), fill=STONE_HI)
    d.point(P(W, H, 0.6, 0.4), fill=STONE_LIGHT)
    return im


KINDS = {
    "castle": (castle, [8, 10, 14, 18, 22, 26, 30, 34, 38, 46, 56, 64], 1),
    "knight": (lambda w: knight(w), [8, 12, 16, 20, 24, 30, 36], 1),
    "mine": (mine, [5, 7, 10, 13, 16, 20, 24, 32, 40], 1),
    "pine": (tree, [4, 6, 8, 10, 12, 14, 18, 22, 26], 3),
    "mountain": (mountain, [6, 10, 14, 18, 24, 32, 42], 3),
    "grass": (grass, [4, 6, 8, 12], 3),
    "rock": (lambda w, v=0: rock(w), [4, 6, 8], 1),
}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    for old in OUT.glob("*.png"): old.unlink()
    for kind, (fn, sizes, variants) in KINDS.items():
        for size in sizes:
            for v in range(variants):
                # Sprite files are named <kind>-<variant>-<width>.png; knight sizes are heights.
                im = fn(size, v) if variants > 1 else fn(size)
                save(im, f"{kind}-{v}-{im.width}.png")


if __name__ == "__main__": main()
