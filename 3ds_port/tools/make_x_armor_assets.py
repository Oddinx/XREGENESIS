"""Pack the armor layers synchronized by Godot's player_sprite.gd."""
import json
import re

from PIL import Image

import audit_godot_stage as godot
from ambient_palette import bake_display_curve
from extract_player_sprites import parse_sprite_frames_section, split_sections
from make_fire_boss_assets import BossAtlas
from make_x_assets import (ATLAS_SIZE as BODY_SIZE, BUILD_DIR, GENERATED_DIR, ROOT, ROMFS_DIR, SHEET_JSON, SHEET_PNG, TEX3DS_FORMAT_RGBA5551,
                           build_table, find_devkitpro, find_tex3ds, load_atlas_margins,
                           pack_texture, read_texture_header)
from x_weapon_palette import classifier, palette_mask, read_palettes, write_palette_header

SOURCE = ROOT.parent / "Regenesisresources"
ATLAS_SIZE = 512
UPGRADES = {
    "BusterUpgrade": "UPGRADE_BUSTER",
    "BusterUpgrade2": "UPGRADE_BUSTER2",
    "ChestUpgrade": "UPGRADE_CHEST",
    "ChestUpgrade2": "UPGRADE_CHEST2",
    "HelmetUpgrade": "UPGRADE_HELMET",
    "LegUpgrade": "UPGRADE_LEG",
    "LegUpgrade2": "UPGRADE_LEG2",
    "ArmUpgrade": "UPGRADE_ARM",
    "RibbonUpgrade": "UPGRADE_HADOUKEN",
}


def import_layer(atlas, layer, source, frames, animations, base_margins, masks, index):
    sheet = source.with_suffix(".png")
    imported, = (SOURCE / ".godot/imported").glob(f"{source.name}-*.tscn")
    _, _, nodes = godot.parse(imported)
    sprite = nodes["."]
    sprite.props.update(layer.props)
    assert sprite.props.get("centered", "true") == "true", layer.name
    assert sprite.props.get("show_behind_parent", "false") == "false", layer.name
    assert int(sprite.props.get("z_index", "0")) == 0, layer.name
    assert godot.vec(sprite, "position") == godot.vec(sprite, "offset") == (0, 0), layer.name
    assert godot.vec(sprite, "scale", (1, 1)) == (1, 1) and float(sprite.props.get("rotation", 0)) == 0, layer.name

    layout, clips = {}, {}
    for section in split_sections(imported.read_text(encoding="utf-8")):
        header = section["header"]
        if 'type="AtlasTexture"' in header:
            key = re.search(r'id="([^"]+)"', header)[1]
            body = "\n".join(section["lines"])
            layout[key] = tuple(map(int, re.search(r"region = Rect2\(([^)]+)\)", body)[1].split(",")))
        elif 'type="SpriteFrames"' in header:
            clips = {clip["name"]: clip["frames"] for clip in parse_sprite_frames_section(section)}

    margins = load_atlas_margins(imported)
    with Image.open(sheet) as image:
        rgba = image.convert("RGBA")
    # Crop each unique cel once. Store both display curves used by the body.
    pictures = {}
    for rect in dict.fromkeys(layout.values()):
        x, y, w, h = rect
        assert 0 <= x < x + w <= rgba.width and 0 <= y < y + h <= rgba.height, (layer.name, rect)
        cel = rgba.crop((x, y, x + w, y + h))
        bounds = cel.getchannel("A").getbbox()
        if not bounds:
            continue
        left, top, *_ = bounds
        cel = cel.crop(bounds)
        normal = atlas.add(cel) + 1
        water = atlas.add(bake_display_curve(cel)) + 1
        mask = palette_mask(cel, index)
        for rect_id, colors in ((normal, mask), (water, mask.point(lambda value: value + 7 if value else 0))):
            previous = masks.setdefault(rect_id, colors)
            assert previous.tobytes() == colors.tobytes() or not previous.getbbox() and not colors.getbbox(), layer.name
        ax, ay, aw, ah = margins[rect]
        pictures[rect] = (normal, water, 2 * (ax + left) - w - aw, 2 * (ay + top) - h - ah)

    result = []
    for anim in animations:
        clip = clips[anim["name"]]
        assert len(clip) == anim["count"], (layer.name, anim["name"])
        for index, entry in enumerate(clip):
            picture = pictures.get(layout[entry["texture"]]) if entry["texture"] is not None else None
            if not picture:
                result.append((0, 0, 0, 0))
                continue
            base = frames[anim["start"] + index]
            bx, by, bw, bh = base_margins[(base["x"], base["y"], base["w"], base["h"])]
            normal, water, x2, y2 = picture
            # AtlasTexture margins restore the untrimmed canvas around the centered pivot.
            result.append((normal, water, x2 + base["w"] + bw - 2 * bx, y2 + base["h"] + bh - 2 * by))
    return result


def main():
    frames, animations = build_table(json.loads(SHEET_JSON.read_text(encoding="utf-8")))
    exts, nodes, _ = godot.parse(SOURCE / "scenes/Player/player.tscn")
    layers = [node for node in nodes if node.parent == "PlayerSprite" and node.name in UPGRADES]
    assert {layer.name for layer in layers} == set(UPGRADES)
    atlas = BossAtlas(ATLAS_SIZE, ATLAS_SIZE)
    base_margins = load_atlas_margins()
    targets, palettes = read_palettes(SOURCE / "scripts/Player/color_swap.gd")
    index = classifier(targets)
    masks = {}
    cels = [import_layer(atlas, layer, SOURCE / godot.res_path(layer.instance, exts),
                         frames, animations, base_margins, masks, index) for layer in layers]
    atlas.layout(bounds=(ATLAS_SIZE - 1, ATLAS_SIZE - 1))
    assert all(0 <= x < x + w < ATLAS_SIZE and 0 <= y < y + h < ATLAS_SIZE for x, y, w, h in atlas.rects)
    assert len(atlas.rects) < 65536
    png = BUILD_DIR / "x_armor.png"
    atlas.image.save(png)
    output = ROMFS_DIR / "x_armor.t3x"
    pack_texture(png, find_tex3ds(find_devkitpro()), output)
    assert read_texture_header(output) == (ATLAS_SIZE, ATLAS_SIZE, TEX3DS_FORMAT_RGBA5551, 1)
    body_mask = Image.new("L", (BODY_SIZE, BODY_SIZE))
    with Image.open(SHEET_PNG) as body:
        body_mask.paste(palette_mask(body.convert("RGBA"), index), (0, 0))
    armor_mask = Image.new("L", (ATLAS_SIZE, ATLAS_SIZE))
    for rect_id, mask in masks.items():
        x, y, *_ = atlas.rects[rect_id - 1]
        armor_mask.paste(mask, (x, y))
    shadow_sheet = SOURCE / "assets/sprites/Player/XSprites/Imports/MMX Character Sprites Shadow.png"
    write_palette_header(GENERATED_DIR / "x_weapon_palette.h", body_mask, armor_mask, palettes, shadow_sheet)

    rows = ["// Generated by tools/make_x_armor_assets.py. Do not edit.",
            "#pragma once", '#include "x_anims.h"', "",
            f"constexpr int X_ARMOR_ATLAS_SIZE = {ATLAS_SIZE};",
            "struct XArmorLayer { u32 upgrade; };",
            "struct XArmorRect { u16 x, y, w, h; };",
            "struct XArmorCel { u16 rect, waterRect; s16 dx2, dy2; };", "",
            "// player.tscn draws these children over X in scene order.",
            "constexpr XArmorLayer xArmorLayers[] = {"]
    rows.extend(f"    {{ {UPGRADES[layer.name]} }}," for layer in layers)
    rows.extend(("};", "", "constexpr XArmorRect xArmorRects[] = {", "    {}, // Transparent cel."))
    rows.extend("    { %d, %d, %d, %d }," % rect for rect in atlas.rects)
    rows.extend(("};", "", f"constexpr XArmorCel xArmorCels[][{len(layers)}] = {{"))
    rows.extend("    { " + ", ".join("{ %d, %d, %d, %d }" % cel for cel in frame) + " },"
                for frame in zip(*cels, strict=True))
    rows.extend(("};", 'static_assert(sizeof(xArmorCels) / sizeof(*xArmorCels) == X_FRAME_COUNT, "X armor frame count");', ""))
    (GENERATED_DIR / "x_armor_data.h").write_text("\n".join(rows), encoding="utf-8")
    print(f"x_armor: {ATLAS_SIZE}x{ATLAS_SIZE} RGBA5551, {output.stat().st_size:,} B, {ATLAS_SIZE**2 * 2 // 1024} KiB RAM")


if __name__ == "__main__":
    main()
