#!/usr/bin/env python3
"""Pack the pictures of the weapon obtain screen of Arson Vulpine.

The original scene ``Regenesisresources/scenes/Weapon_Obtains/weapon_obtain_fire.tscn`` shows X
running across a bridge under a stormy sky while the game introduces the new weapon.  The 3DS
build cannot afford the tileset of the Sigma fortress or a second copy of the X sheet, so only
what the screen really shows is packed into one small texture:

``romfs/weapon_obtain.t3x``
    The single frame of the star background (the three frames of its animation are identical),
    the strip of bridge tiles that scrolls behind X, the ground shadow and the handful of X
    frames the scene plays, repainted with the fire palette of ``color_swap.gd``.

``generated/weapon_obtain_data.h``
    Where every picture sits inside the texture and how long every X frame is shown.

Nothing inside ``Regenesisresources/`` is written to, the scene and the sheets are only read.
"""
from __future__ import annotations

import base64
import csv
import math
import re
import struct
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

import audit_godot_stage as godot
from make_desert_stage_assets import particle_resource, particle_values, sub_id
from make_fx_assets import parse_scene, resolve_texture
from make_game_ending_assets import credit_font
from make_gameplay_assets import sections
from make_sigma_boss_assets import scene_resources
from make_stage_assets import find_devkitpro, find_tex3ds
from make_x_assets import build_table

SCRIPT_DIR = Path(__file__).resolve().parent
ROOT = SCRIPT_DIR.parent
SOURCE = ROOT.parent / "Regenesisresources"
ROMFS = ROOT / "romfs"
GENERATED = ROOT / "generated"

# The strip of bridge tiles is 720 px wide, so the square 512x512 texture is tried first and
# the 1024x512 one, which holds the strip in one piece, is the fallback.
ATLAS_SIZES = ((512, 512), (1024, 512), (1024, 1024))
TILE = 16

# The animations of X the scene plays (the AnimationPlayer switches between them).
X_ANIMATIONS = ("run", "idle", "shooting")

# color_swap.gd, palette "fire": the seven flat colours of X and what they become.
FIRE_PALETTE = (
    ((0x20, 0x30, 0x80), (0x8F, 0x13, 0x00)),
    ((0x00, 0x40, 0xF0), (0xE7, 0x31, 0x00)),
    ((0x00, 0x80, 0xF8), (0xED, 0x63, 0x00)),
    ((0x18, 0x58, 0xB0), (0xFF, 0x96, 0x37)),
    ((0x50, 0xA0, 0xF0), (0xFF, 0xCE, 0xAB)),
    ((0x78, 0xD8, 0xF0), (0xFF, 0xF2, 0xEC)),
    ((0x18, 0x18, 0x18), (0x18, 0x18, 0x18)),
)
SWAMP_PALETTE = tuple((base, bytes.fromhex(colour)) for (base, _), colour in zip(
    FIRE_PALETTE, ("356200", "8bbb00", "efff63", "8e6c23", "d3ac51", "f5dca5", "181818")
))
SNOW_PALETTE = tuple((base, bytes.fromhex(colour)) for (base, _), colour in zip(
    FIRE_PALETTE, ("5080e5", "6b9dff", "e1ecff", "00dae9", "aaf7ff", "ffffff", "181818")
))
DESERT_PALETTE = tuple((base, bytes.fromhex(colour)) for (base, _), colour in zip(
    FIRE_PALETTE, ("890012", "cd0029", "ff485b", "005f93", "0082c1", "7bb4ff", "181818")
))
TRAIN_PALETTE = tuple((base, bytes.fromhex(colour)) for (base, _), colour in zip(
    FIRE_PALETTE, ("8e7e00", "c4ad2b", "fbdc3e", "7d7572", "a79f9c", "dad6d4", "181818")
))
AIR_PALETTE = tuple((base, bytes.fromhex(colour)) for (base, _), colour in zip(
    FIRE_PALETTE, ("990161", "ec76ba", "eda6e1", "00c6f7", "93e1ff", "cbf0ff", "181818")
))
WATER_PALETTE = tuple((base, bytes.fromhex(colour)) for (base, _), colour in zip(
    FIRE_PALETTE, ("00623f", "00875e", "00de94", "c1008f", "ff66cd", "ff99cb", "181818")
))
SPACE_PALETTE = tuple((base, bytes.fromhex(colour)) for (base, _), colour in zip(
    FIRE_PALETTE, ("7a01c4", "a942ff", "b47fff", "008336", "00d34b", "95ff9f", "181818")
))
# The shader compares colours in the 0..1 range with a tolerance of 0.1.
FIRE_TOLERANCE = 0.1 * 255.0

# The star background is a 400x200 sprite drawn at (-3, 18) of the 384x216 picture, so only
# this part of it is ever on the screen.
STAR_REGION = (3, 0, 387, 198)

# The bridge strip: the cells of the tile map layer, cropped to the rows the picture shows.
STRIP_TOP_CELL = 5
STRIP_ROWS = 9
STRIP_LEFT_CELL = -11
STRIP_RIGHT_CELL = 33
# The floor of the bridge is the top of cell row 9 and X stands on the row of his shadow.
STRIP_SCREEN_Y = 141 - (9 - STRIP_TOP_CELL) * TILE
STRIP_SCREEN_X = -430
# Parallax2D repeat_size of the scene and the wrap of _process in weapon_obtain_base.gd.
STRIP_REPEAT = 704
STRIP_SCROLL_SPEED = 110.0


def colour_swap(image, palette):
    """The colour_swap.gdshader of the original, on a flat palette."""
    targets = [target for target, _ in palette]
    replacements = [replacement for _, replacement in palette]
    pixels = image.load()
    for y in range(image.height):
        for x in range(image.width):
            red, green, blue, alpha = pixels[x, y]
            for target, replacement in zip(targets, replacements):
                distance = ((red - target[0]) ** 2 + (green - target[1]) ** 2 +
                            (blue - target[2]) ** 2) ** 0.5
                if distance < FIRE_TOLERANCE:
                    pixels[x, y] = (*replacement, alpha)
                    break
    return image


def read_tile_cells(scene):
    """The cells of the tile map layer: place in the map, source, place in the atlas, flip."""
    text = scene.read_text(encoding="utf-8")
    found = re.search(r'tile_map_data = PackedByteArray\("([^"]*)"\)', text)
    if not found:
        raise SystemExit(f"{scene} has no tile map layer.")
    body = base64.b64decode(found.group(1))[2:]
    if len(body) % 12:
        raise SystemExit("the tile map layer does not hold whole cells.")
    return [struct.unpack("<hhhhhh", body[i:i + 12]) for i in range(0, len(body), 12)]


def build_strip(scene):
    """The rows of the bridge the picture shows, as one strip that repeats every 704 px."""
    cells = read_tile_cells(scene)
    with Image.open(SOURCE / "assets/sprites/Map/SigmaLevel3/SigmaLevel3Tileset.png") as src:
        tileset = src.convert("RGBA")
    width = (STRIP_RIGHT_CELL - STRIP_LEFT_CELL + 1) * TILE
    strip = Image.new("RGBA", (width, STRIP_ROWS * TILE), (0, 0, 0, 0))
    for x, y, source, atlas_x, atlas_y, alternative in cells:
        if source != 0 or not STRIP_TOP_CELL <= y < STRIP_TOP_CELL + STRIP_ROWS:
            continue
        if not STRIP_LEFT_CELL <= x <= STRIP_RIGHT_CELL:
            continue
        tile = tileset.crop((atlas_x * TILE, atlas_y * TILE,
                             atlas_x * TILE + TILE, atlas_y * TILE + TILE))
        if alternative & 4096:  # the tile is mirrored, the only transform the layer uses
            tile = tile.transpose(Image.FLIP_LEFT_RIGHT)
        strip.paste(tile, ((x - STRIP_LEFT_CELL) * TILE, (y - STRIP_TOP_CELL) * TILE))
    return strip


def build_star():
    """The one frame of the star background that the screen shows."""
    with Image.open(SOURCE / "assets/sprites/Map/SigmaLevel3/starsLightningBackground.png") as src:
        sheet = src.convert("RGBA")
    return sheet.crop(STAR_REGION)


def build_shadow():
    with Image.open(SOURCE / "assets/sprites/Player/XSprites/groundShadow.png") as src:
        return src.convert("RGBA")


def build_x_frames(palette):
    """The three animations of X the scene plays, in the weapon's palette."""
    import json

    payload = json.loads((ROOT / "assets_raw/player/mmx_character_sprites.json")
                         .read_text(encoding="utf-8"))
    frames, animations = build_table(payload)
    by_name = {anim["name"]: anim for anim in animations}
    missing = [name for name in X_ANIMATIONS if name not in by_name]
    if missing:
        raise SystemExit(f"the sheet of X is missing {missing}.")
    wanted = [by_name[name] for name in X_ANIMATIONS]

    with Image.open(ROOT / "assets_raw/player/mmx_character_sprites.png") as src:
        sheet = colour_swap(src.convert("RGBA"), palette)

    out = []
    for anim in wanted:
        rows = []
        for index in range(anim["start"], anim["start"] + anim["count"]):
            frame = frames[index]
            piece = sheet.crop((frame["x"], frame["y"],
                                frame["x"] + frame["w"], frame["y"] + frame["h"]))
            rows.append({"image": piece, "duration": frame["duration"],
                         "offsetY": frame["offsetY"]})
        out.append({"name": anim["name"], "loop": anim["loop"], "frames": rows})
    return out


def build_swamp_demo():
    bat_scene = parse_scene(SOURCE / "scenes/Enemies/batton_bone.tscn")
    flying = next(anim for anim in bat_scene["animations"] if anim["name"] == "flying")
    with Image.open(resolve_texture(flying["texture"])) as source:
        sheet = source.convert("RGBA")
    bat_frames = [
        sheet.crop((f["x"], f["y"], f["x"] + f["w"], f["y"] + f["h"]))
        for f in flying["frames"]
    ]
    ticks = [round(frame["duration"] * 60 / flying["speed"]) for frame in flying["frames"]]
    with Image.open(SOURCE / "assets/sprites/Objects/DestroyablePlatform/platform.png") as source:
        platform = source.convert("RGBA")
    return [platform, *bat_frames], ticks


class Shelf:
    """A shelf packer that keeps every picture strictly inside the texture."""

    def __init__(self, width, height):
        self.width = width
        self.height = height
        self.image = Image.new("RGBA", (width, height), (0, 0, 0, 0))
        self.x = self.y = self.row_height = 0

    def add(self, piece):
        width, height = piece.size
        if self.x + width > self.width:
            self.x = 0
            self.y += self.row_height
            self.row_height = 0
        if width > self.width or self.y + height > self.height:
            raise ValueError("the weapon obtain sprites do not fit into the atlas.")
        rect = (self.x, self.y, width, height)
        self.image.paste(piece, (self.x, self.y))
        self.x += width
        self.row_height = max(self.row_height, height)
        return rect


def pack(pieces, size):
    shelf = Shelf(*size)
    order = sorted(range(len(pieces)), key=lambda i: -pieces[i].size[1])
    rects = [None] * len(pieces)
    for index in order:
        rects[index] = shelf.add(pieces[index])
    return shelf.image, rects


def build_weapon_labels(title_text, top_band, bottom_band, outline_color):
    """Render 'NEW SPECIAL WEAPON OBTAINED' and the weapon title with mega-man-x.otf."""
    font_path = str(SOURCE / "assets/fonts/mega-man-x.otf")
    font8 = ImageFont.truetype(font_path, 8)
    font16 = ImageFont.truetype(font_path, 16)

    # 1. WeaponObtained: centered in 384 px at y=29, with Gradient_tatvg stepped bands + black outline.
    obtained_mask = Image.new("RGBA", (384, 16), (0, 0, 0, 0))
    draw8_m = ImageDraw.Draw(obtained_mask)
    draw8_m.text((192, 6), "NEW SPECIAL WEAPON OBTAINED", font=font8, anchor="mm", fill=(255, 255, 255, 255))
    bbox8 = obtained_mask.getbbox()
    gy0, gy1 = bbox8[1], bbox8[3]
    gh = max(1, gy1 - gy0)
    px8 = obtained_mask.load()
    for y in range(gy0, gy1):
        t = 1.0 - (y - gy0) / gh  # 1 at top, 0 at bottom (fill_from=(0,1) -> fill_to=(0,0))
        color = (215, 215, 215) if t >= 0.591 else (255, 255, 255) if t >= 0.389 else (136, 136, 136)
        for x in range(bbox8[0], bbox8[2]):
            a = px8[x, y][3]
            if a > 0:
                px8[x, y] = (*color, a)
    obtained = Image.new("RGBA", (384, 16), (0, 0, 0, 0))
    draw8 = ImageDraw.Draw(obtained)
    draw8.text((192, 6), "NEW SPECIAL WEAPON OBTAINED", font=font8, anchor="mm",
               fill=(0, 0, 0, 255), stroke_width=1, stroke_fill=(0, 0, 0, 255))
    obtained.alpha_composite(obtained_mask)
    obtained = obtained.crop(obtained.getbbox())

    # 2. Weapon title: centered in 384 px at y=51, with ColorRect bands clipped inside glyphs.
    title_mask = Image.new("RGBA", (384, 24), (0, 0, 0, 0))
    draw16 = ImageDraw.Draw(title_mask)
    draw16.text((192, 10), title_text, font=font16, anchor="mm", fill=(230, 235, 236, 255))

    # Clip ColorRect (y=0..5) and ColorRect2 (y=10..15) inside the glyph alpha.
    banded = title_mask.copy()
    px = banded.load()
    for y in range(banded.height):
        if 0 <= y < 5:
            color = top_band
        elif 10 <= y < 15:
            color = bottom_band
        else:
            continue
        for x in range(banded.width):
            a = px[x, y][3]
            if a > 0:
                px[x, y] = (*color, a)

    title = Image.new("RGBA", (384, 24), (0, 0, 0, 0))
    draw_bg = ImageDraw.Draw(title)
    draw_bg.text((192, 10), title_text, font=font16, anchor="mm",
                 fill=outline_color, stroke_width=1, stroke_fill=outline_color)
    title.alpha_composite(banded)
    title = title.crop(title.getbbox())
    return obtained, title


WEAPON_LABEL_STYLES = {
    "snow": ("CRYO SHARD", (139, 223, 255), (110, 174, 253), (0, 32, 72, 180)),
}


def build_scene_labels(scene, *, backdrop, anchor="mt", authored_fonts=False):
    """Bake the scene's labels and clipped colour bands onto the 3DS sprite atlas."""
    exts, _, nodes = godot.parse(scene)
    resources = dict(sections(scene.read_text(encoding="utf-8")))
    if authored_fonts:
        _, font_resources = scene_resources(scene)
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        obtained = next(row["en"].strip() for row in csv.DictReader(source) if row["key"] == "newWeaponObtained")
    labels = []
    for name, text in (("WeaponObtained", obtained),
                       ("Weapon", nodes["CanvasLayer/Weapon"].props["text"].strip('"'))):
        path = f"CanvasLayer/{name}"
        props = nodes[path].props
        stops, colors, depth = (0.0,), (1.0, 1.0, 1.0, 1.0), 0
        if "material" in props:
            material_id = sub_id(props["material"])
            body = resources[f'sub_resource type="ShaderMaterial" id="{material_id}"']
            material = dict(re.findall(r"^shader_parameter/(\w+) = (.+)$", body, re.M))
            front = particle_resource(resources, "GradientTexture2D", material["front_tex"])
            gradient = particle_resource(resources, "Gradient", front["gradient"])
            stops = particle_values(gradient["offsets"])
            colors = particle_values(gradient["colors"])
            depth = round(-math.sin(float(material["angle"])) * float(material["thickness"]))
        font_size = int(props["theme_override_font_sizes/font_size"])
        spacing_top = 0
        if authored_fonts:
            font, spacing_top, _ = credit_font(props["theme_override_fonts/font"], font_size, exts, font_resources)
        else:
            font = ImageFont.truetype(str(SOURCE / "assets/fonts/mega-man-x.otf"), font_size)
        width = int(float(props["offset_right"]))
        pad = 3  # Room for the projected sides and the one-pixel shadow.
        mask = Image.new("L", (width, font_size + 2 * pad))
        draw = ImageDraw.Draw(mask)
        draw.fontmode = "1"
        water_title = scene.stem == "weapon_obtain_water" and name == "Weapon"
        y = pad + spacing_top
        if authored_fonts and name == "WeaponObtained":
            # Keep the caption on the reference's 8-pixel cells while using the scene's glyphs.
            left = (width - len(text) * font_size) // 2
            baseline = y - font.getbbox(text, mode="1", anchor="ls")[1]
            runs = [((left + index * font_size + font_size // 2, baseline), glyph, "ms")
                    for index, glyph in enumerate(text)]
        else:
            # Water anchors its glyphs at the line top, so both bands meet the face.
            runs = [((width // 2, y), text, "mt" if water_title else anchor)]
        for pos, value, alignment in runs:
            draw.text(pos, value, font=font, anchor=alignment, fill=255)

        x0, y0, x1, y1 = mask.getbbox()
        face = particle_values(props["theme_override_colors/font_color"])
        shadow = particle_values(props["theme_override_colors/font_shadow_color"])
        sx = int(props["theme_override_constants/shadow_offset_x"])
        sy = int(props["theme_override_constants/shadow_offset_y"])
        result = Image.new("RGBA", mask.size)
        bounds = (0, 0, width, mask.height)
        shadow_mask = ImageChops.offset(mask, sx, sy)
        shadow_color = tuple(round(v * 255) for v in shadow)
        shadow_after_outline = water_title or authored_fonts
        band_mask = mask
        outline_color = (14, 14, 25)
        if "material" not in props:
            outline_radius = int(props["theme_override_constants/outline_size"])
            *outline_rgb, opacity = particle_values(props["theme_override_colors/font_outline_color"])
            # Match the translucent outline against the scene's sky in the RGBA5551 atlas.
            outline_color = tuple(round(base * (1 - opacity) + channel * 255 * opacity)
                                  for base, channel in zip(backdrop, outline_rgb))
            outline = Image.new("L", mask.size)
            stroke = ImageDraw.Draw(outline)
            stroke.fontmode = "1"
            for pos, value, alignment in runs:
                stroke.text(pos, value, font=font, anchor=alignment, fill=255, stroke_width=outline_radius)
            # Clip the bars to the full Label, including its shadow and translucent outline.
            shadow_alpha = shadow_mask.point(lambda alpha: round(alpha * shadow[3]))
            outline_alpha = outline.point(lambda alpha: round(alpha * opacity))
            band_mask = ImageChops.lighter(mask, ImageChops.lighter(shadow_alpha, outline_alpha))
        else:
            if water_title:
                *outline_rgb, opacity = particle_values(props["theme_override_colors/font_outline_color"])
                # Preserve the blue hue of the translucent outline in the one-bit-alpha atlas.
                outline_color = tuple(round(base * (1 - opacity) + channel * 255 * opacity)
                                      for base, channel in zip(outline_color, outline_rgb))
            outline = mask.filter(ImageFilter.MaxFilter(3))
        if not shadow_after_outline:
            result.paste(shadow_color, bounds, shadow_mask)
        result.paste((*outline_color, 255), bounds, outline)
        for x in range(depth, 0, -1):
            result.paste((23, 24, 34, 255), bounds, ImageChops.offset(mask, x, 0))
        if shadow_after_outline:
            # Keep the themed shadow visible along the lower edge of the raised face.
            result.paste(shadow_color, bounds, shadow_mask)

        ink = Image.new("RGBA", mask.size)
        ink_draw = ImageDraw.Draw(ink)
        for y in range(y0, y1):
            t = 1.0 - (y - y0 + 0.5) / (y1 - y0)
            band = max(i for i, stop in enumerate(stops) if t >= stop)
            color = tuple(round(v * c * 255) for v, c in zip(face, colors[4 * band:4 * band + 4]))
            ink_draw.line((x0, y, x1 - 1, y), fill=color)
        result.paste(ink, mask=mask)

        # Godot clips these children to the label. Their offsets are relative
        # to the line box, including the space above the visible glyphs.
        for child in ("ColorRect", "ColorRect2"):
            band_node = nodes.get(f"{path}/{child}")
            if not band_node:
                continue
            band = band_node.props
            x, y, right, bottom = (int(float(band[f"offset_{edge}"]))
                                   for edge in ("left", "top", "right", "bottom"))
            box = (x, y + pad, right, bottom + pad)
            result.paste(tuple(round(v * 255) for v in particle_values(band["color"])), box, band_mask.crop(box))

        crop = result.getbbox()
        labels.append((result.crop(crop), (crop[0], int(float(props["offset_top"])) + crop[1] - pad)))
    return labels


def build_obtain(weapon, palette, tex3ds):
    scene = SOURCE / f"scenes/Weapon_Obtains/weapon_obtain_{weapon}.tscn"
    atlas_name = "weapon_obtain" if weapon == "fire" else f"weapon_obtain_{weapon}"
    atlas_path = ROMFS / f"{atlas_name}.t3x"
    star = build_star()
    strip = build_strip(scene)
    shadow = build_shadow()
    x_anims = build_x_frames(palette)

    pieces = [star, strip, shadow]
    for anim in x_anims:
        pieces.extend(frame["image"] for frame in anim["frames"])
    has_demo = weapon not in ("fire", "water")
    scene_labels = weapon not in WEAPON_LABEL_STYLES
    if has_demo:
        demo, bat_ticks = build_swamp_demo()
        pieces.extend(demo)
    if scene_labels:
        # Air uses the font ascender as the label anchor. This puts the glyphs
        # below the first ColorRect and aligns the second one with their middle.
        labels = build_scene_labels(scene, anchor="ma" if weapon in ("air", "water") else "mt",
                                    authored_fonts=weapon in ("fire", "swamp"), backdrop=star.getpixel((0, 0))[:3])
        pieces.extend(image for image, _ in labels)
    else:
        obtained_img, title_img = build_weapon_labels(*WEAPON_LABEL_STYLES[weapon])
        pieces.extend((obtained_img, title_img))

    for size in ATLAS_SIZES:
        try:
            canvas, rects = pack(pieces, size)
            break
        except ValueError:
            continue
    else:
        raise SystemExit("the weapon obtain sprites do not fit into any of the tried atlases.")
    assert all(x + w < size[0] and y + h < size[1] for x, y, w, h in rects)

    ROMFS.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="weapon_obtain_") as directory:
        png = Path(directory) / f"{atlas_name}.png"
        canvas.save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(atlas_path), str(png)],
                       check=True)

    star_rect, strip_rect, shadow_rect = rects[0], rects[1], rects[2]
    cursor = 3
    lines = [
        "/* Generated by tools/make_weapon_obtain_assets.py -- do not edit. */",
        "#pragma once",
        "",
    ]
    if weapon != "fire":
        lines.extend(['#include "weapon_obtain_data.h"', "", f"namespace {weapon}obtain {{", ""])
    else:
        lines.extend([
            "struct WeaponObtainRect { int x, y, w, h; };",
            "struct WeaponObtainXFrame { int x, y, w, h, durationMs, offsetY; };",
            "struct WeaponObtainXAnim { const char* name; int frameStart, frameCount; bool loop; };",
            "",
        ])
    lines.extend([
        f"constexpr int WO_ATLAS_WIDTH = {size[0]};",
        f"constexpr int WO_ATLAS_HEIGHT = {size[1]};",
        "",
        f"static const WeaponObtainRect woStarRect = {{ {star_rect[0]}, {star_rect[1]}, "
        f"{star_rect[2]}, {star_rect[3]} }};",
        f"static const WeaponObtainRect woStripRect = {{ {strip_rect[0]}, {strip_rect[1]}, "
        f"{strip_rect[2]}, {strip_rect[3]} }};",
        f"static const WeaponObtainRect woShadowRect = {{ {shadow_rect[0]}, {shadow_rect[1]}, "
        f"{shadow_rect[2]}, {shadow_rect[3]} }};",
        "",
        "/* Where the strip sits in the 384x216 picture before it scrolls, and how it repeats. */",
        f"constexpr int WO_STRIP_X = {STRIP_SCREEN_X};",
        f"constexpr int WO_STRIP_Y = {STRIP_SCREEN_Y};",
        f"constexpr int WO_STRIP_REPEAT = {STRIP_REPEAT};",
        f"constexpr float WO_STRIP_SPEED = {STRIP_SCROLL_SPEED:.1f}f;",
        "",
    ])

    frames = []
    anims = []
    for anim in x_anims:
        start = len(frames)
        for frame in anim["frames"]:
            rect = rects[cursor]
            cursor += 1
            frames.append((rect, frame["duration"], frame["offsetY"]))
        anims.append((anim["name"], start, len(frames) - start, anim["loop"]))

    lines.append(f"static const WeaponObtainXFrame woXFrames[{len(frames)}] =")
    lines.append("{")
    for rect, duration, offset_y in frames:
        lines.append("\t{ %4d, %4d, %3d, %3d, %5d, %3d }," %
                     (rect[0], rect[1], rect[2], rect[3], duration, offset_y))
    lines.append("};")
    lines.append("")
    lines.append(f"static const WeaponObtainXAnim woXAnims[{len(anims)}] =")
    lines.append("{")
    for name, start, count, loop in anims:
        lines.append('\t{ "%s", %d, %d, %s },' % (name, start, count, "true" if loop else "false"))
    lines.append("};")
    lines.append("")
    GENERATED.mkdir(parents=True, exist_ok=True)
    if has_demo:
        bat_end = len(rects) - 2
        lines.extend([
            "static const WeaponObtainRect woPlatformRect = { %d, %d, %d, %d };" % rects[cursor],
            "static const WeaponObtainRect woBatRects[] = {",
            *("\t{ %d, %d, %d, %d }," % rect for rect in rects[cursor + 1:bat_end]),
            "};",
            "struct BatStep { int ticks; };",
            "constexpr BatStep WO_BAT_STEPS[] = { " + ", ".join(f"{{ {n} }}" for n in bat_ticks) + " };",
        ])
    lines.append("static const WeaponObtainRect woObtainedRect = { %d, %d, %d, %d };" % rects[-2])
    lines.append("static const WeaponObtainRect woTitleRect = { %d, %d, %d, %d };" % rects[-1])
    if scene_labels:
        for label, (_, (x, y)) in zip(("OBTAINED", "TITLE"), labels):
            lines.extend([f"constexpr int WO_{label}_X = {x};", f"constexpr int WO_{label}_Y = {y};"])
    if weapon != "fire":
        lines.extend([
            f"}} // namespace {weapon}obtain",
            "",
        ])
    else:
        lines.append("enum WeaponObtainAnim { " +
                     ", ".join("WO_ANIM_" + name.upper() for name, *_ in anims) + " };")
        lines.append("")
    (GENERATED / f"{atlas_name}_data.h").write_text("\n".join(lines), encoding="utf-8")

    print(f"{atlas_name}: {size[0]}x{size[1]} RGBA5551, {atlas_path.stat().st_size:,} bytes on disk, "
          f"{size[0] * size[1] * 2:,} texture bytes, {len(frames)} frames of X")


def main() -> int:
    tex3ds = find_tex3ds(find_devkitpro())
    build_obtain("fire", FIRE_PALETTE, tex3ds)
    build_obtain("swamp", SWAMP_PALETTE, tex3ds)
    build_obtain("snow", SNOW_PALETTE, tex3ds)
    build_obtain("desert", DESERT_PALETTE, tex3ds)
    build_obtain("train", TRAIN_PALETTE, tex3ds)
    build_obtain("air", AIR_PALETTE, tex3ds)
    build_obtain("water", WATER_PALETTE, tex3ds)
    build_obtain("space", SPACE_PALETTE, tex3ds)
    return 0


if __name__ == "__main__":
    sys.exit(main())
