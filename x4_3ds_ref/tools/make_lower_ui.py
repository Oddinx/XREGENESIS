"""Generate the placeholder lower panel atlas for the 3DS frontend.

The shared core draws the lower panel with a DS style 4bpp indexed tile
buffer and a sixteen entry palette. The palette and the icon sheets come
from the game data (``ui/lower-ui.dat`` on the DSi build), which is not
available yet, so this tool writes a stand-in with the same layout:

    32 bytes   sixteen RGB555 colours, little endian, bit 15 clear
    20736 bytes  two sheets of eighteen 24x24 8bpp icons

The placeholder keeps the panel readable: the palette carries the exact
colours the core asks for through its nearest colour search, and the icons
are simple shapes so the weapon and upgrade rows are not empty. The core
rejects a file whose size does not match, so the layout has to stay exactly
as described above.

The output is committed, so a normal build never needs Python. Run this
tool again only when the placeholder artwork has to change::

    python native/3ds/tools/make_lower_ui.py
"""
from pathlib import Path

import sys

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "romfs_src" / "ui" / "lower-ui.dat"

# RGB555 colours. Index 0 is the transparent colour and is never drawn.
PALETTE = (
    (0, 0, 0),      # 0 transparent
    (2, 2, 4),      # 1 shadow
    (6, 8, 12),     # 2 card background
    (10, 10, 12),   # 3 dim
    (16, 16, 18),   # 4
    (24, 24, 26),   # 5
    (31, 31, 31),   # 6 ink
    (31, 26, 0),    # 7 gold
    (31, 4, 4),     # 8 red
    (20, 8, 8),     # 9
    (4, 31, 6),     # 10 green
    (2, 20, 4),     # 11
    (0, 27, 31),    # 12 cyan
    (0, 16, 20),    # 13
    (31, 16, 0),    # 14 orange
    (12, 12, 16),   # 15
)

ICON_SIZE = 24
ICON_COUNT = 18
SHEET_COUNT = 2


from PIL import Image, ImageDraw

# Palette indices used by the art.
SH, CARD, DIM, GRY, LGT, WHT, GLD, RED, DRD, GRN, DGR, CYN, DCY, ORG, BLU = 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15


def canvas():
    im = Image.new("P", (ICON_SIZE, ICON_SIZE), 0)
    return im, ImageDraw.Draw(im)


def poly(d, pts, fill, outline=SH):
    d.polygon(pts, fill=fill, outline=outline)


def art(sheet, index):
    im, d = canvas()
    if index >= 9:
        upgrade(d, index - 9)
    elif sheet == 0:
        x_weapon(d, index)
    else:
        z_skill(d, index)
    return im


def x_weapon(d, i):
    if i == 0:  # X-Buster: arm cannon
        d.rectangle((3, 8, 15, 17), fill=BLU, outline=SH)
        d.rectangle((15, 10, 21, 15), fill=GRY, outline=SH)
        d.rectangle((19, 11, 22, 14), fill=CYN)
        d.rectangle((5, 10, 12, 12), fill=CYN)
        d.rectangle((5, 14, 9, 16), fill=DCY)
    elif i == 1:  # Lightning Web: web with a bolt
        for p in ((2, 2), (21, 2), (2, 21), (21, 21), (11, 1), (11, 22), (1, 11), (22, 11)):
            d.line((11, 11, *p), fill=LGT)
        for r in (4, 8):
            d.polygon([(11, 11 - r), (11 + r, 11), (11, 11 + r), (11 - r, 11)], outline=GLD)
        poly(d, [(13, 3), (8, 12), (12, 12), (9, 20), (17, 9), (13, 9)], GLD, ORG)
    elif i == 2:  # Frost Tower: stacked ice spikes
        for k, w in enumerate((9, 7, 5)):
            top = 3 + k * 6
            poly(d, [(12, top), (12 + w // 2 + 2, top + 8), (12 - w // 2 - 2, top + 8)], CYN if k % 2 == 0 else LGT, DCY)
        d.rectangle((6, 20, 17, 22), fill=DCY, outline=SH)
    elif i == 3:  # Soul Body: ghost twins
        for ox, c in ((0, DCY), (5, CYN)):
            d.ellipse((4 + ox, 3, 14 + ox, 12), fill=c, outline=SH)
            poly(d, [(4 + ox, 8), (14 + ox, 8), (14 + ox, 20), (11 + ox, 17), (9 + ox, 20), (7 + ox, 17), (4 + ox, 20)], c)
        d.rectangle((13, 7, 14, 9), fill=SH)
        d.rectangle((17, 7, 18, 9), fill=SH)
    elif i == 4:  # Rising Fire: flame
        poly(d, [(12, 1), (19, 11), (18, 19), (12, 22), (6, 19), (5, 11), (9, 14), (10, 6)], RED, DRD)
        poly(d, [(12, 8), (16, 14), (15, 19), (12, 21), (9, 19), (8, 14)], ORG, RED)
        poly(d, [(12, 14), (14, 18), (12, 21), (10, 18)], GLD, ORG)
    elif i == 5:  # Ground Hunter: missile over the ground
        poly(d, [(3, 9), (17, 9), (21, 12), (17, 15), (3, 15)], GRN, DGR)
        d.rectangle((3, 6, 7, 18), fill=DGR, outline=SH)
        d.rectangle((9, 10, 13, 14), fill=LGT)
        d.polygon([(17, 9), (21, 12), (17, 15)], fill=RED, outline=SH)
        d.line((1, 21, 22, 21), fill=GRY)
    elif i == 6:  # Aiming Laser: crosshair
        d.ellipse((4, 4, 19, 19), outline=RED)
        d.ellipse((8, 8, 15, 15), outline=ORG)
        d.line((11, 0, 11, 22), fill=RED)
        d.line((0, 11, 22, 11), fill=RED)
        d.rectangle((10, 10, 12, 12), fill=WHT)
    elif i == 7:  # Double Cyclone: twin whirls
        for ox in (0, 9):
            d.arc((1 + ox, 3, 11 + ox, 13), 180, 90, fill=CYN)
            d.arc((3 + ox, 5, 9 + ox, 11), 0, 270, fill=WHT)
            d.arc((0 + ox, 10, 12 + ox, 22), 20, 250, fill=DCY)
            d.line((6 + ox, 8, 6 + ox, 8), fill=WHT)
    else:  # Twin Slasher: crossed blades
        poly(d, [(2, 3), (5, 2), (21, 18), (18, 21)], WHT, GRY)
        poly(d, [(21, 3), (18, 2), (2, 18), (5, 21)], LGT, GRY)
        d.rectangle((9, 9, 14, 14), fill=GLD, outline=SH)


def z_skill(d, i):
    if i == 0:  # Z-Saber
        poly(d, [(4, 20), (17, 3), (20, 5), (7, 22)], GRN, DGR)
        d.line((6, 18, 17, 5), fill=WHT)
        d.rectangle((2, 18, 8, 22), fill=RED, outline=SH)
    elif i == 1:  # Raijingeki: lightning
        poly(d, [(14, 1), (5, 13), (11, 13), (8, 22), (19, 9), (13, 9), (17, 1)], GLD, ORG)
    elif i == 2:  # Hyouretsuzan: ice crystal
        for a in ((11, 1, 11, 22), (2, 6, 20, 16), (2, 16, 20, 6)):
            d.line(a, fill=CYN, width=2)
        d.ellipse((8, 8, 14, 14), fill=WHT, outline=DCY)
    elif i == 3:  # Kuuenbu: spin arcs
        d.arc((2, 2, 21, 21), 20, 200, fill=ORG, width=3)
        d.arc((6, 6, 17, 17), 200, 380, fill=GLD, width=3)
        d.polygon([(19, 4), (22, 11), (15, 9)], fill=RED)
    elif i == 4:  # Ryuenjin: rising dragon flame
        poly(d, [(11, 1), (18, 8), (16, 14), (20, 21), (8, 21), (5, 12), (9, 9)], RED, DRD)
        poly(d, [(11, 8), (14, 14), (12, 20), (9, 14)], GLD, ORG)
    elif i == 5:  # Hienkyaku: dash arrows
        for dy in (4, 11, 18):
            d.line((2, dy, 15, dy), fill=LGT, width=2)
        poly(d, [(14, 3), (22, 11), (14, 19)], CYN, DCY)
    elif i == 6:  # Rakuhouha: burst
        for a in ((11, 0, 11, 22), (0, 11, 22, 11), (2, 2, 20, 20), (2, 20, 20, 2)):
            d.line(a, fill=GLD, width=2)
        d.ellipse((6, 6, 16, 16), fill=WHT, outline=ORG)
    elif i == 7:  # Tenkuuha: upward wave
        d.arc((1, 8, 21, 28), 200, 340, fill=CYN, width=3)
        d.arc((4, 2, 18, 16), 200, 340, fill=LGT, width=2)
        poly(d, [(11, 0), (16, 6), (6, 6)], WHT, DCY)
    else:  # Shippuuga: wind slashes
        for k, (x0, y0) in enumerate(((2, 4), (6, 11), (2, 18))):
            d.arc((x0, y0 - 4, x0 + 16, y0 + 6), 200, 20, fill=LGT if k != 1 else CYN, width=2)
        poly(d, [(18, 8), (22, 12), (17, 14)], WHT, GRY)


def upgrade(d, k):
    if k == 0:  # head
        d.pieslice((3, 3, 20, 20), 180, 360, fill=BLU, outline=SH)
        d.rectangle((3, 11, 20, 18), fill=BLU, outline=SH)
        d.rectangle((6, 12, 17, 15), fill=CYN)
        d.polygon([(11, 1), (14, 6), (9, 6)], fill=GLD, outline=SH)
    elif k == 1:  # body
        poly(d, [(3, 4), (20, 4), (21, 12), (16, 20), (7, 20), (2, 12)], BLU, SH)
        d.rectangle((9, 8, 14, 13), fill=CYN, outline=DCY)
    elif k == 2:  # arms
        d.rectangle((3, 9, 15, 18), fill=BLU, outline=SH)
        d.rectangle((15, 10, 21, 16), fill=GRY, outline=SH)
        d.rectangle((19, 11, 22, 15), fill=CYN)
    elif k == 3:  # legs
        d.rectangle((4, 2, 10, 14), fill=BLU, outline=SH)
        d.rectangle((13, 2, 19, 14), fill=BLU, outline=SH)
        d.rectangle((2, 14, 10, 21), fill=CYN, outline=SH)
        d.rectangle((13, 14, 21, 21), fill=CYN, outline=SH)
    elif k == 4:  # heart
        d.ellipse((2, 3, 12, 13), fill=RED, outline=DRD)
        d.ellipse((11, 3, 21, 13), fill=RED, outline=DRD)
        poly(d, [(3, 11), (20, 11), (11, 21)], RED, DRD)
        d.rectangle((5, 5, 7, 7), fill=WHT)
    else:  # tanks: life, life, weapon, EX
        colors = (GRN, GRN, ORG, GLD)
        letters = ("E", "E", "W", "X")
        i = k - 5
        d.rounded_rectangle((5, 3, 18, 21), radius=3, fill=colors[i], outline=SH)
        d.rectangle((8, 1, 15, 4), fill=GRY, outline=SH)
        d.rectangle((8, 8, 15, 17), fill=WHT, outline=SH)
        d.text((9, 8), letters[i], fill=SH)


def icon_pixels(index, sheet):
    im = art(sheet, index)
    px = im.load()
    return [[px[x, y] for x in range(ICON_SIZE)] for y in range(ICON_SIZE)]


def pack_icon(pixels):
    """Pack the 24x24 palette indices into the 576 byte sheet.

    The core keeps one sheet per character in a two by eighteen array of
    576 bytes and reads it as one palette index per pixel, so the icons
    are stored eight bits per pixel and not packed into nibbles.
    """
    data = bytearray()
    for y in range(ICON_SIZE):
        for x in range(ICON_SIZE):
            data.append(pixels[y][x] & 0xF)
    return bytes(data)


ASSETS = ROOT / "assets"
OLD = [(r * 255 // 31, g * 255 // 31, b * 255 // 31) for r, g, b in PALETTE]
FIXED = [0, 1, 2, 3, 6, 7, 8, 10, 12]
# (sheet, slot) -> (png, column x pairs, row index)
X_LEFT = ((8, 27), (8, 27), (8, 27), (8, 27), (8, 27))
X_ROWS_L = ((13, 21), (28, 43), (47, 63), (71, 78), (85, 101))
X_ROWS_R = ((9, 24), (28, 43), (47, 63), (66, 81), (86, 100))
# names in file order -> core slot
X_SLOT = {"buster": 0, "lweb": 1, "soul": 3, "hunter": 5, "cyclone": 7,
          "frost": 2, "fire": 4, "laser": 6, "slash": 8}
Z_SLOT = {"rakuho": 6, "raijin": 1, "ryuen": 4, "hyoure": 2,
          "kuuen": 3, "hien": 5, "tenkuu": 7, "shippu": 8}
X_L = ["buster", "lweb", "soul", "hunter", "cyclone"]
X_R = ["nova", "frost", "fire", "laser", "slash"]
Z_L = ["rakuho", "raijin", "ryuen", "hyoure"]
Z_R = ["kuuen", "hien", "tenkuu", "shippu"]

def key(rgb):
    """Make the near-black background transparent by flood fill from the edges."""
    w, h = rgb.size
    px = rgb.load()
    alpha = [[255] * w for _ in range(h)]
    stack = [(x, y) for x in range(w) for y in (0, h - 1)] + [(x, y) for y in range(h) for x in (0, w - 1)]
    dark = lambda x, y: sum(px[x, y]) < 60
    seen = set()
    while stack:
        x, y = stack.pop()
        if (x, y) in seen or not (0 <= x < w and 0 <= y < h) or not dark(x, y):
            continue
        seen.add((x, y))
        alpha[y][x] = 0
        stack += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    out = Image.new("RGBA", (w, h))
    o = out.load()
    for y in range(h):
        for x in range(w):
            o[x, y] = px[x, y] + (alpha[y][x],)
    return out

def lum(im):
    px = im.convert("RGB").load()
    return sum(sum(px[x, y]) for x in range(im.width) for y in range(im.height))

def cut(img, xr, yr, nx):
    """Cut the two sprites of one row and return (bright, dark, bright_is_left)."""
    sprites = []
    for x0, x1 in nx:
        pass
    return sprites

def slice_sheet(path, rows, xpairs, names, slots, report):
    img = Image.open(path).convert("RGB")
    out = {}
    for n, (y0, y1) in enumerate(rows):
        pair = []
        for x0, x1 in xpairs[n]:
            # bbox of the sprite for centring
            cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
            crop = img.crop((cx - 8, cy - 8, cx + 8, cy + 8))
            pair.append(crop)
        a, b = lum(pair[0]), lum(pair[1])
        side = "left" if a >= b else "right"
        bright = pair[0] if a >= b else pair[1]
        report.append(f"{path.name} {names[n]}: bright(enabled)={side}, dark(disabled)={'right' if side == 'left' else 'left'}")
        if names[n] in slots:
            canvas = Image.new("RGBA", (ICON_SIZE, ICON_SIZE), (0, 0, 0, 0))
            canvas.alpha_composite(key(bright), (4, 4))
            out[slots[names[n]]] = canvas
    return out

def png_icons(report):
    xp_l = ((10, 23), (29, 42))
    xl = [((10, 23), (29, 42))] + [((8, 24), (27, 43))] * 4
    xr = [((78, 94), (97, 113)), ((81, 91), (100, 110)), ((78, 93), (97, 112)), ((78, 93), (97, 112)), ((80, 92), (99, 111))]
    x = slice_sheet(ASSETS / "XIcons.png", X_ROWS_L, xl, X_L, X_SLOT, report)
    x.update(slice_sheet(ASSETS / "XIcons.png", X_ROWS_R, xr, X_R, X_SLOT, report))
    zx = [((8, 23), (34, 49)), ((8, 24), (34, 50)), ((9, 24), (34, 50)), ((11, 20), (34, 49))]
    z_rows = ((8, 22), (27, 41), (45, 61), (64, 80))
    img = Image.open(ASSETS / "ZeroIcons.png").convert("RGB")
    z = {}
    for n, (y0, y1) in enumerate(z_rows):
        for col, names in ((0, Z_L), (1, Z_R)):
            x0, x1 = zx[n][col]
            cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
            canvas = Image.new("RGBA", (ICON_SIZE, ICON_SIZE), (0, 0, 0, 0))
            canvas.alpha_composite(key(img.crop((cx - 8, cy - 8, cx + 8, cy + 8))), (4, 4))
            z[Z_SLOT[names[n]]] = canvas
            report.append(f"ZeroIcons.png {names[n]}: single sprite (no enabled/disabled pair); locked state is dimmed by the core")
    return x, z

def to_rgba(index_img):
    im = Image.new("RGBA", (ICON_SIZE, ICON_SIZE), (0, 0, 0, 0))
    px = index_img.load()
    o = im.load()
    for y in range(ICON_SIZE):
        for x in range(ICON_SIZE):
            v = px[x, y]
            if v:
                o[x, y] = OLD[v] + (255,)
    return im

def build():
    report = []
    xs, zs = png_icons(report)
    icons = {}
    for sheet in range(SHEET_COUNT):
        for index in range(ICON_COUNT):
            src = (xs if sheet == 0 else zs).get(index)
            icons[(sheet, index)] = src if src is not None else to_rgba(art(sheet, index))
    pool = Image.new("RGB", (ICON_SIZE * 6, ICON_SIZE * 6 * 6), (0, 0, 0))
    n = 0
    pixels = []
    for im in icons.values():
        px = im.load()
        for y in range(ICON_SIZE):
            for x in range(ICON_SIZE):
                if px[x, y][3] and sum(px[x, y][:3]) > 30:
                    pixels.append(px[x, y][:3])
    mosaic = Image.new("RGB", (len(pixels), 1))
    mosaic.putdata(pixels)
    q = mosaic.quantize(colors=7, method=Image.Quantize.MEDIANCUT)
    pal = q.getpalette()[:21]
    extra = [tuple(c // 8 for c in pal[i * 3:i * 3 + 3]) for i in range(7)]
    new = list(PALETTE)
    free = [i for i in range(16) if i not in FIXED]
    for slot, c in zip(free, extra):
        new[slot] = c
    def nearest(rgb):
        best, bd = 1, 1 << 30
        for i in range(1, 16):
            c = new[i]
            d = sum((a - b * 31 // 255) ** 2 for a, b in zip(c, rgb))
            if d < bd:
                best, bd = i, d
        return best
    return icons, new, nearest, report

def main():
    icons, pal, nearest, report = build()
    payload = bytearray()
    for red, green, blue in pal:
        color = (red & 31) | ((green & 31) << 5) | ((blue & 31) << 10)
        payload += color.to_bytes(2, "little")
    for sheet in range(SHEET_COUNT):
        for index in range(ICON_COUNT):
            im = icons[(sheet, index)]
            px = im.load()
            pix = [[nearest(px[x, y][:3]) if px[x, y][3] >= 128 else 0 for x in range(ICON_SIZE)] for y in range(ICON_SIZE)]
            payload += pack_icon(pix)
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT.write_bytes(bytes(payload))
    print(chr(10).join(report))
    print(f"wrote {OUTPUT} ({len(payload)} bytes)")
    return 0

if __name__ == "__main__":
    sys.exit(main())
