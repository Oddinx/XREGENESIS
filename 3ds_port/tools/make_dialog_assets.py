"""Pack the dialogue box, text arrow, portrait frame and mugshots into ui_dialog.t3x."""

import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image, ImageDraw, ImageFont

from make_stage_assets import find_devkitpro, find_tex3ds

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT.parent / "Regenesisresources/assets/sprites/Dialog"
# dialog.tscn: FontVariation base_font MegamaxJones.ttf, size 8, spacing_glyph 1, spacing_top 2.
FONT = ROOT.parent / "Regenesisresources/assets/fonts/MegamaxJones.ttf"
FONT_SIZE = 8
GLYPH_SPACING = 1
GLYPH_TOP = 2
GLYPH_Y0 = 230
ATLAS = 256


def main():
    atlas = Image.new("RGBA", (ATLAS, ATLAS), (0, 0, 0, 0))
    rects = []

    def put(name, image, x, y):
        right, bottom = x + image.width, y + image.height
        assert 0 <= x < right <= ATLAS and 0 <= y < bottom <= ATLAS, name
        assert all(right <= rx or rx + w <= x or bottom <= ry or ry + h <= y
                   for _, rx, ry, w, h in rects), name
        atlas.paste(image, (x, y))
        rects.append((name, x, y, image.width, image.height))

    box = Image.open(SOURCE / "dialogBox.png").convert("RGBA")
    # RGBA5551 has a 1-bit alpha, so the translucent interior (alpha 185) is
    # removed from the texture and drawn as a blended rectangle at runtime.
    pixels = box.load()
    fill = [(x, y) for y in range(box.height) for x in range(box.width) if 0 < pixels[x, y][3] < 255]
    fx0, fx1 = min(x for x, _ in fill), max(x for x, _ in fill)
    fy0, fy1 = min(y for _, y in fill), max(y for _, y in fill)
    for x, y in fill:
        pixels[x, y] = (0, 0, 0, 0)
    fill_area = (fx1 - fx0 + 1) * (fy1 - fy0 + 1)
    # The 264 px box does not fit in 256, so it is stored as two ends and a
    # one-column middle that the renderer stretches.
    put("BOX_LEFT", box.crop((0, 0, 100, box.height)), 0, 0)
    put("BOX_RIGHT", box.crop((box.width - 100, 0, box.width, box.height)), 100, 0)
    put("BOX_MID", box.crop((132, 0, 133, box.height)), 200, 0)
    put("ARROW", Image.open(SOURCE / "textArrow.png").convert("RGBA"), 242, 0)
    put("FRAME", Image.open(SOURCE / "mugshotFrame.png").convert("RGBA"), 202, 0)

    zero = Image.open(SOURCE / "zeroMugshot.png").convert("RGBA")
    x = Image.open(SOURCE / "xMugshot.png").convert("RGBA")
    vile = Image.open(SOURCE / "vileMugshot.png").convert("RGBA")
    mugs = [(f"ZERO_{i}", zero.crop((i * 32, 0, i * 32 + 32, 32))) for i in (0, 1, 2, 4, 3)]
    mugs += [(f"X_{n}", x.crop((o, 0, o + 32, 32))) for n, o in (("IDLE", 0), ("TALK", 96), ("CLOSED", 128), ("CLOSED_TALK", 160))]
    mugs.append(("VILE", vile.crop((0, 0, 32, 32))))
    arson = Image.open(SOURCE / "arsonVulpineMugshot.png").convert("RGBA")
    mugs += [("ARSON_IDLE", arson.crop((0, 0, 32, 32))), ("ARSON_TALK", arson.crop((32, 0, 64, 32)))]
    with Image.open(SOURCE / "cainMugshot.png") as src:
        cain = src.convert("RGBA")
    mugs += [("CAIN_IDLE", cain.crop((0, 0, 32, 32))), ("CAIN_TALK", cain.crop((32, 0, 64, 32)))]
    with Image.open(SOURCE / "bogSnapperMugshot.png") as src:
        bog = src.convert("RGBA")
    mugs += [("BOG_IDLE", bog.crop((32, 0, 64, 32))), ("BOG_TALK", bog.crop((0, 0, 32, 32)))]
    with Image.open(SOURCE / "tundrionMugshot.png") as src:
        tundrion = src.convert("RGBA")
    mugs += [("TUNDRION_IDLE", tundrion.crop((32, 0, 64, 32))), ("TUNDRION_TALK", tundrion.crop((0, 0, 32, 32)))]
    with Image.open(SOURCE / "subterraScorpionMugshot.png") as src:
        subterra = src.convert("RGBA")
    mugs += [("SUBTERRA_IDLE", subterra.crop((32, 0, 64, 32))), ("SUBTERRA_TALK", subterra.crop((0, 0, 32, 32)))]
    with Image.open(SOURCE / "railRaccoonMugshot.png") as src:
        rail = src.convert("RGBA")
    mugs += [(f"RAIL_{i}", rail.crop((i * 32, 0, (i + 1) * 32, 32))) for i in range(4)]
    with Image.open(SOURCE / "skybladeMugshot.png") as src:
        skyblade = src.convert("RGBA")
    mugs += [(f"SKYBLADE_{i}", skyblade.crop((i * 32, 0, (i + 1) * 32, 32))) for i in range(4)]
    with Image.open(SOURCE / "hydrolotlMugshot.png") as src:
        hydro = src.convert("RGBA")
    mugs += [(f"HYDRO_{i}", hydro.crop((i * 32, 0, (i + 1) * 32, 32))) for i in range(4)]
    with Image.open(SOURCE / "stellarPrimeMugshot.png") as src:
        stellar = src.convert("RGBA")
    mugs += [(f"STELLAR_{i}", stellar.crop((i * 32, 0, (i + 1) * 32, 32))) for i in range(4)]
    assert 70 + ((len(mugs) + 7) // 8) * 32 <= GLYPH_Y0
    for i, (name, image) in enumerate(mugs):
        put(name, image, (i % 8) * 32, 70 + (i // 8) * 32)

    font = ImageFont.truetype(str(FONT), FONT_SIZE)
    ascent = font.getmetrics()[0]
    glyphs = []
    gx, gy, row_h = 0, GLYPH_Y0, 0
    for code in range(32, 127):
        ch = chr(code)
        advance = int(round(font.getlength(ch))) + GLYPH_SPACING
        left, top, right, bottom = font.getbbox(ch, anchor="ls")
        w, h = max(right - left, 0), max(bottom - top, 0)
        if w and h:
            if gx + w > ATLAS:
                gx, gy = 0, gy + row_h + 1
                row_h = 0
            mask = Image.new("1", (w, h), 0)
            ImageDraw.Draw(mask).text((-left, -top), ch, font=font, fill=1, anchor="ls")
            tile = Image.new("RGBA", (w, h), (255, 255, 255, 0))
            tile.putalpha(mask.convert("L"))
            atlas.paste(tile, (gx, gy))
            glyphs.append((gx, gy, w, h, left, top + ascent + GLYPH_TOP, advance))
            gx += w + 1
            row_h = max(row_h, h)
        else:
            glyphs.append((0, 0, 0, 0, 0, 0, advance))
    if gy + row_h > ATLAS:
        raise SystemExit("Font glyphs do not fit in the dialogue atlas")
    glyph_rows = "\n".join(f"    {{ {a}, {b}, {c}, {d}, {e}, {f}, {g} }}," for a, b, c, d, e, f, g in glyphs)

    output = ROOT / "romfs/ui_dialog.t3x"
    header = ROOT / "generated/dialog_data.h"
    output.parent.mkdir(exist_ok=True)
    header.parent.mkdir(exist_ok=True)
    names = "\n".join(f"    DLG_RECT_{n}," for n, *_ in rects)
    table = "\n".join(f"    {{ {x}, {y}, {w}, {h} }}," for _, x, y, w, h in rects)
    header.write_text(f"""// Generated by tools/make_dialog_assets.py.
#pragma once

constexpr int DIALOG_ATLAS_SIZE = {ATLAS};
constexpr int DIALOG_BOX_W = {box.width};
constexpr int DIALOG_BOX_H = {box.height};
constexpr int DIALOG_FILL_X = {fx0};
constexpr int DIALOG_FILL_Y = {fy0};
constexpr int DIALOG_FILL_W = {fx1 - fx0 + 1};
constexpr int DIALOG_FILL_H = {fy1 - fy0 + 1};

enum DialogRectId
{{
{names}
    DLG_RECT_COUNT
}};

struct DialogRect {{ int x, y, w, h; }};

// ASCII 32..126 from MegamaxJones.ttf at 8 px. offsetY is from the top of the line.
constexpr int DIALOG_FONT_FIRST = 32;
constexpr int DIALOG_FONT_LAST = 126;
struct DialogGlyph {{ int x, y, w, h, offsetX, offsetY, advance; }};
constexpr DialogGlyph DIALOG_GLYPHS[] =
{{
{glyph_rows}
}};

constexpr DialogRect DIALOG_RECTS[] =
{{
{table}
}};
""", encoding="utf-8")

    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        image = Path(temp) / "ui_dialog.png"
        atlas.save(image)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(image)], check=True)
    print(f"Dialog atlas: {ATLAS}x{ATLAS} RGBA5551, {output.stat().st_size:,} bytes on disk, "
          f"{ATLAS * ATLAS * 2:,} bytes in VRAM, {len(rects)} rects")


if __name__ == "__main__":
    main()
