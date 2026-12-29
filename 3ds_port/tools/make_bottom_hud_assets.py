"""Export the in-game Weapons Energy panel and its anchors from pause_menu.tscn."""

import re

from PIL import Image, ImageDraw

import audit_godot_stage as godot
from make_fx_assets import parse_scene
from make_loc_assets import LANGUAGES, LATIN_LANGUAGES, bitmap_advances, bitmap_font, read_catalogue
from make_stage_assets import ROOT, find_devkitpro, find_tex3ds
from make_water_stage_assets import export_texture
from x_weapon_palette import WEAPONS, classifier, palette_mask, read_palettes

SOURCE = ROOT.parent / "Regenesisresources"
PAUSE = SOURCE / "assets/sprites/Menus/PauseMenu"
SCENE = SOURCE / "scenes/Menu/pause_menu.tscn"
LAYER = "MainPauseMenu/"
WIDTH = 256
SCREEN = (320, 240)


def read(path):
    with Image.open(path) as image:
        return image.convert("RGBA")


def crop(image, frame):
    x, y, w, h = (frame[key] for key in ("x", "y", "w", "h"))
    assert 0 <= x < x + w <= image.width and 0 <= y < y + h <= image.height
    return image.crop((x, y, x + w, y + h))


def animation(node):
    resource, = re.findall(r'SubResource\("([^"]+)"\)', node.props["sprite_frames"])
    clip = next(anim for anim in parse_scene(SCENE, resource)["animations"] if anim["name"] == "default")
    sheet = read(SOURCE / clip["texture"].removeprefix("res://"))
    return [(crop(sheet, f), max(1, round(60 * f["duration"] / clip["speed"]))) for f in clip["frames"]]


def localized_labels(art, title_center, title_top, escape_x, escape_y):
    translations = read_catalogue()
    font = bitmap_font()
    advance = bitmap_advances(font)
    ascent, _ = font.getmetrics()

    def draw_label(image, box, text, color):
        left, top, right, bottom = box
        width = sum(advance[char] for char in text)
        x = left + (right - left - width) // 2
        if x < left:
            raise ValueError(f"HUD label exceeds its slot: {text!r}")
        draw = ImageDraw.Draw(image)
        draw.fontmode = "1"
        for char in text:
            l, t, r, b = font.getbbox(char, anchor="ls")
            if x + l < left or x + r > right or t + ascent < 0 or top + ascent + b > bottom:
                raise ValueError(f"HUD glyph exceeds its slot: {char!r} in {text!r}")
            draw.text((x, top + ascent), char, font=font, fill=color, anchor="ls")
            x += advance[char]

    escape_band = (16, 0, art["EscapeUnit"].width, 8)
    english_title = title_center - art["TITLE0"].width // 2
    rows = [f"{{ {{ TITLE0, {english_title}, {title_top} }}, {{ EscapeUnit, {escape_x}, {escape_y} }} }}"]
    escape_icon = art["EscapeUnit"].copy()
    escape_icon.paste((0, 0, 0, 0), escape_band)
    art["EscapeIcon"] = escape_icon
    for index, lang in enumerate(LANGUAGES[1:], 1):
        if lang not in LATIN_LANGUAGES:
            rows.append(f"{{ {{ TITLE0, {english_title}, {title_top} }}, {{ EscapeIcon, {escape_x}, {escape_y} }} }}")
            continue
        name = lang.upper()
        title_text = translations["weaponEnergy"][index]
        title_width = sum(advance[char] for char in title_text)
        title = Image.new("RGBA", (title_width, ascent))
        draw_label(title, (0, 0, title_width, ascent), title_text, (255, 224, 120, 255))
        art[f"Title{name}"] = title

        escape = escape_icon.copy()
        draw_label(escape, escape_band, translations["escape"][index], (218, 233, 255, 255))
        art[f"Escape{name}"] = escape

        title_x = title_center - title_width // 2
        rows.append(f"{{ {{ Title{name}, {title_x}, {title_top} }}, {{ Escape{name}, {escape_x}, {escape_y} }} }}")
    return "constexpr LocalizedHud LOCALIZED_HUD[] = { " + ", ".join(rows) + " };"


def panel_background(frame, background, tile, gradient, inset, light_center):
    # Bake MainBackground, BackgroundTexture and the soft green EdgeLight into one quad.
    w, h = frame.size
    light_map = gradient.convert("L").resize((320, 320), Image.Resampling.BILINEAR)
    panel = Image.new("RGBA", frame.size)
    silhouette = frame.getchannel("A")
    for y in range(h):
        span = silhouette.crop((0, y, w, y + 1)).getbbox()
        if not span:
            continue
        for x in range(span[0], span[2]):
            sx = min(background.width - 1, max(0, x - inset[0]))
            sy = min(background.height - 1, max(0, y - inset[1]))
            detail = background.getpixel((sx, sy))
            pattern = tile.getpixel(((x - inset[0]) % tile.width, (y - inset[1]) % tile.height))
            gx, gy = x - light_center[0] + 160, y - light_center[1] + 160
            light = light_map.getpixel((gx, gy)) / 255
            panel.putpixel((x, y), (
                min(255, round(detail[0] * 0.19 + pattern[0] * 0.22 + 4 * light)),
                min(255, round(detail[1] * 0.19 + pattern[1] * 0.22 + 62 * light)),
                min(255, round(detail[2] * 0.18 + pattern[2] * 0.16 + 2 * light)), 255))
    panel.alpha_composite(frame)
    return panel


def main():
    exts, _, nodes = godot.parse(SCENE)
    art, declarations = {}, []
    targets, palettes = read_palettes(SOURCE / "scripts/Menu/pause_menu.gd")
    color_index = classifier(targets)

    def node(path):
        return nodes[LAYER + path]

    def texture(path):
        return read(SOURCE / godot.res_path(node(path).props["texture"], exts))

    frame = texture("Main")
    origin = tuple(center - size / 2 for center, size in zip(godot.world_pos(node("Main"), nodes), frame.size))
    panel_xy = tuple((size - art_size) // 2 for size, art_size in zip(SCREEN, frame.size))

    def anchor(path, image=None):
        center = godot.world_pos(node(path), nodes)
        size = image.size if image else (0, 0)
        return tuple(round(c - start - length / 2) + offset
                     for c, start, length, offset in zip(center, origin, size, panel_xy))

    def visual(key, path, image=None):
        if image is None:
            image = texture(path)
        art[key] = image
        x, y = anchor(path, image)
        return f"{{ {key}, {x}, {y} }}"

    def palette_visual(key, path):
        image = texture(path)
        x, y = anchor(path, image)
        bounds = image.getchannel("A").getbbox()
        assert bounds, f"{path} is fully transparent"
        # Crop each layer to its painted pixels while keeping the scene pivot.
        image = image.crop(bounds)
        art[key] = image
        selectors = palette_mask(image, color_index).getdata()
        names = [key]
        for weapon in WEAPONS:
            colors = palettes[weapon]
            variant = Image.new("RGBA", image.size)
            variant.putdata([(*colors[index - 1], pixel[3]) if index else pixel
                             for pixel, index in zip(image.getdata(), selectors)])
            name = key + weapon.capitalize()
            art[name] = variant
            names.append(name)
        return f"{{ {{ {', '.join(names)} }}, {x + bounds[0]}, {y + bounds[1]} }}"

    def animated(name, path):
        frames = animation(node(path))
        rows = []
        for index, (image, ticks) in enumerate(frames):
            position = visual(f"{name}{index}", path, image)
            rows.append(f"{position[:-2]}, {ticks} }}")
        declarations.append(f"constexpr AnimatedSprite {name}[] = {{ {', '.join(rows)} }};")

    # The X life icon is baked into pauseMenu.png. Isolate it before drawing the active character's icon.
    zero_life = animation(node("ZeroLifeIcon"))[0][0]
    zx, zy = anchor("ZeroLifeIcon", zero_life)
    x0, y0 = zx - panel_xy[0] - 1, zy - panel_xy[1] - 1
    life_region = (x0, y0, x0 + zero_life.width + 2, y0 + zero_life.height + 2)
    life = frame.crop(life_region)
    assert life.getbbox() and life.getbbox()[2] < life.width
    frame.paste((0, 0, 0, 0), life_region)
    background = animation(node("MainBackground"))[0][0]
    edge = read(SOURCE / godot.res_path(node("Lighting/EdgeLight").props["texture"], exts))
    tile = texture("BackgroundTexture")
    inset = tuple(v - p for v, p in zip(anchor("MainBackground", background), panel_xy))
    center = tuple(v - p for v, p in zip(anchor("Lighting/EdgeLight"), panel_xy))
    art["Panel"] = panel_background(frame, background, tile, edge, inset, center)
    art["LifeX"] = life
    declarations.append(f"constexpr Visual PANEL = {{ Panel, {panel_xy[0]}, {panel_xy[1]} }};")
    declarations.append(f"constexpr Visual LIFE_X = {{ LifeX, {zx - 1}, {zy - 1} }};")
    declarations.append(f'constexpr Visual LIFE_ZERO = {visual("LifeZero", "ZeroLifeIcon", zero_life)};')
    animated("TITLE", "WeaponsEnergyLabel")
    animated("ARROWS", "ArrowRight")
    animated("CHIP", "Chip")
    left_x, _ = anchor("ArrowLeft", art["ARROWS0"])
    declarations.append(f"constexpr int LEFT_ARROW_X = {left_x};")

    weapons = ["xBuster", *(name.capitalize() + "Weapon" for name in WEAPONS)]
    declarations.append("constexpr Visual WEAPONS[] = { " +
                        ", ".join(visual(f"Weapon{i}", path) for i, path in enumerate(weapons)) + " };")
    declarations.append(f'constexpr Visual ESCAPE = {visual("EscapeUnit", "escape")};')
    title_x, title_y = anchor("WeaponsEnergyLabel", art["TITLE0"])
    declarations.append(localized_labels(art, title_x + art["TITLE0"].width // 2, title_y,
                                         *anchor("escape", art["EscapeUnit"])))
    unit = read(PAUSE / "ammoUnit.png")
    assert unit.size == (2, 5)
    strip = Image.new("RGBA", (56, unit.height))
    for x in range(0, strip.width, unit.width):
        strip.paste(unit, (x, 0))
    art["AmmoStrip"] = strip
    positions = [anchor(path.removesuffix("Weapon").lower() + "Ammo/ammoUnit0", unit) for path in weapons[1:]]
    declarations.append("constexpr Point AMMO[] = { " +
                        ", ".join(f"{{ {x}, {y} }}" for x, y in positions) + " };")
    declarations.append(f'constexpr PaletteVisual BASE = {palette_visual("Base", "Main/Base")};')
    declarations.append(f'constexpr Visual ZERO = {visual("Zero", "Main/BaseZero")};')
    layers = [("Boots", "LEG", "AirDashTag"), ("Boots2", "LEG2", "AirJumpTag"),
              ("Chest", "CHEST", "ProtectTag"), ("Chest2", "CHEST2", "KickTag"),
              ("Buster", "BUSTER", "RapidTag"), ("Buster2", "BUSTER2", "Lvl3Tag"),
              ("Gloves", "ARM", "PunchTag"), ("Helmet", "HELMET", "ChargeTag")]
    rows = []
    for part, upgrade, tag in layers:
        rows.append(f'{{ UPGRADE_{upgrade}, {palette_visual(part, "Main/" + part)}, '
                    f'{visual(tag, "Main/" + part + "/" + tag)} }}')
    declarations.append("constexpr ArmorLayer ARMOR[] = { " + ", ".join(rows) + " };")

    art["Tank"] = texture("ETanks/etank1")
    tanks, masks = [], []
    for index in range(1, 5):
        key = f"ETanks/etank{index}"
        x, y = anchor(key, art["Tank"])
        tanks.append(f"{{ Tank, {x}, {y} }}")
        cx, cy = anchor(key)
        offsets = node(f"{key}/BlackEtank{index}").props
        left, top, right, bottom = (round(float(offsets[f"offset_{side}"]))
                                    for side in ("left", "top", "right", "bottom"))
        masks.append(f"{{ {cx + left}, {cy + top}, {right - left}, {bottom - top} }}")
    declarations += ["constexpr Visual TANKS[] = { " + ", ".join(tanks) + " };",
                     "constexpr Box TANK_MASKS[] = { " + ", ".join(masks) + " };"]
    for digit in range(10):
        art[f"Digit{digit}"] = texture(f"lifesNumber{digit}")
    chip_x, chip_y = anchor("ChipCount/Middle/0")
    life_x, life_y = anchor("lifesNumber0")
    declarations += [f"constexpr Point CHIPS_COUNT = {{ {chip_x}, {chip_y} }};",
                     f"constexpr Point LIFE_COUNT = {{ {life_x}, {life_y} }};"]

    rects = {}
    x = y = row_height = 0
    for key, image in sorted(art.items(), key=lambda entry: -entry[1].height):
        w, h = image.size
        assert 0 < w < WIDTH and h > 0
        if x + w >= WIDTH:
            x, y, row_height = 0, y + row_height, 0
        rects[key] = (x, y, w, h)
        x += w
        row_height = max(row_height, h)
    height = 1 << (y + row_height).bit_length()
    assert all(8 <= n <= 1024 and (n & (n - 1)) == 0 for n in (WIDTH, height))
    atlas = Image.new("RGBA", (WIDTH, height))
    for key, (x, y, w, h) in rects.items():
        assert 0 <= x < x + w < WIDTH and 0 <= y < y + h < height
        atlas.paste(art[key], (x, y))
    export_texture(find_tex3ds(find_devkitpro()), "bottom_hud", atlas)
    names = ", ".join(art)
    rows = "".join(f"    {{ {x}, {y}, {w}, {h} }},\n" for x, y, w, h in (rects[name] for name in art))
    (ROOT / "generated/bottom_hud_data.h").write_text(
        "// Generated by tools/make_bottom_hud_assets.py.\n#pragma once\n\n"
        f"enum Sprite {{ {names} }};\nconstexpr sigma4::BossRect RECTS[] = {{\n{rows}}};\n\n"
        + "\n".join(declarations) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
