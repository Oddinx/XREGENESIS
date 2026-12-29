"""Pack the Intro Stage mid boss (the truck-bed mech) and export its metadata."""

import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

import audit_godot_stage as godot
from ambient_palette import bake_ambient, bake_luminance_curve
from make_beeblader_assets import numbers, rect
from make_gameplay_assets import (
    ATLAS_SIZE, ROOT, SOURCE, Atlas, sections, table_rows,
)
from make_stage_assets import find_devkitpro, find_tex3ds
from sprite_lighting import bake_sprite_frames, scene_light

SPRITES = SOURCE / "assets/sprites/Enemies/intro_boss"


def grab(text, pattern, what):
    match = re.search(pattern, text, re.M)
    if not match:
        raise ValueError(f"Could not find {what}")
    return float(match[1])


def encounter_metadata():
    level = (SOURCE / "scripts/Levels/intro_level.gd").read_text(encoding="utf-8")
    boss = (SOURCE / "scripts/Enemies/intro_boss.gd").read_text(encoding="utf-8")
    shot = (SOURCE / "scripts/FX/big_enemy_shot.gd").read_text(encoding="utf-8")
    big = (SOURCE / "scripts/FX/intro_boss_shot.gd").read_text(encoding="utf-8")
    scene = sections((SOURCE / "scenes/Levels/intro_level.tscn").read_text(encoding="utf-8"))

    first = level.split("func _first_boss_scene():", 1)[1].split("\nfunc ", 1)[0]
    cond = re.search(r"\(player\.position\.y > (-?[\d.]+) or player\.position\.x >= ([\d.]+)\) "
                     r"and player\.position\.x > ([\d.]+)", first)
    if not cond:
        raise ValueError("Could not find the boss trigger")
    spawn = re.search(r"instance\.spawnPos = Vector2\((-?\d+), (-?\d+)\)",
                      level.split("func spawn_boss", 1)[1])

    zone_node = next(body for name, body in scene if name.startswith('node name="CameraZoneNode3" '))
    zx, zy = numbers(zone_node, "position")

    def zone_rect(field):
        x, y, w, h = numbers(zone_node, field)
        return rect(zx + x, zy + y, w, h)

    consts = {
        "TRIGGER_Y": float(cond[1]), "TRIGGER_FAR_X": float(cond[2]), "TRIGGER_X": float(cond[3]),
        "SPAWN_X": float(spawn[1]), "SPAWN_Y": float(spawn[2]),
        "SPEED": grab(boss, r"^const SPEED = ([\d.]+)", "speed"),
        "LERP": grab(boss, r"^const LERP = ([\d.]+)", "lerp"),
        "GRAVITY": grab(boss, r"^const GRAVITY = ([\d.]+)", "gravity"),
        "MAX_FALL": grab(boss, r"^const MAX_GRAVITY_SPEED = ([\d.]+)", "fall speed"),
        "ORB_HP": grab(boss, r"^var enemy_health = (\d+)", "orb hp"),
        "GUN_HP": grab(boss, r"^var gun_health = (\d+)", "gun hp"),
        "BODY_DAMAGE": grab(boss, r"damage\.enemy_collision_damage = (\d+)", "body damage"),
        "SHOT_DAMAGE": grab(shot, r"damage\.enemy_collision_damage = (\d+)", "shot damage"),
        "SHOT_SPEED": grab(shot, r"^const SPEED = ([\d.]+)", "shot speed"),
        "BIG_DAMAGE": grab(big, r"damage\.enemy_collision_damage = (\d+)", "big shot damage"),
        "BIG_SPEED": grab(big, r"^const SPEED = ([\d.]+)", "big shot speed"),
        "BIG_GRAVITY": grab(big, r"^const GRAVITY = ([\d.]+)", "big shot gravity"),
        "BIG_MAX_FALL": grab(big, r"^const MAX_GRAVITY_SPEED = ([\d.]+)", "big shot fall"),
        "LEMON_DAMAGE": grab(boss, r"^var standard_shot_damage = (\d+)", "lemon damage"),
        "CHARGED1_DAMAGE": grab(boss, r"^var charged_lvl1_shot_damage = (\d+)", "charged 1 damage"),
        "CHARGED2_DAMAGE": grab(boss, r"^var charged_lvl2_shot_damage = (\d+)", "charged 2 damage"),
    }
    lines = [f"constexpr float IB_{k} = {v:.6f}f;" for k, v in consts.items()]
    lines.append(f"constexpr CameraZone IB_ARENA_ZONE = {{ {zone_rect('activation_rect')}, "
                 f"{zone_rect('limit_rect')} }};")
    boss_scene = sections((SOURCE / "scenes/Enemies/intro_boss.tscn").read_text(encoding="utf-8"))
    body_rects = []
    for name in ("CollisionShape2D", "CollisionShape2D2"):
        body = next(props for heading, props in boss_scene
                    if heading.startswith(f'node name="{name}" ') and 'parent="."' in heading)
        x, y = numbers(body, "position")
        shape_id = re.search(r'shape = SubResource\("([^"]+)"\)', body)[1]
        shape = next(props for heading, props in boss_scene
                     if heading == f'sub_resource type="RectangleShape2D" id="{shape_id}"')
        w, h = numbers(shape, "size")
        body_rects.append(rect(x - w * 0.5, y - h * 0.5, w, h))
    lines.append("constexpr WorldRect IB_BODY_SOLIDS[] = { " + ", ".join(body_rects) + " };")
    return "\n".join(lines)


def load(name):
    with Image.open(SPRITES / f"{name}.png") as src:
        return src.convert("RGBA")


def cells(sheet, w, h, positions):
    return [sheet.crop((x, y, x + w, y + h)) for x, y in positions]


def main():
    atlas = Atlas()
    frames, animations = [], []

    _, _, level_nodes = godot.parse(SOURCE / "scenes/Levels/intro_level.tscn")
    ambient = float(level_nodes["AmbientLight"].props["energy"])
    textures, _, boss_nodes = godot.parse(SOURCE / "scenes/Enemies/intro_boss.tscn")
    local_lights = [scene_light(SOURCE, textures, boss_nodes, name) for name in (
        "FaceLight", "FaceLight2", "FaceLight3", "BodyLight1", "BodyLight2", "FullBodyLight", "OrbLight",
    )]

    specs = []
    trimmed = {}

    def trim(image):
        key = (image.size, image.tobytes())
        if key not in trimmed:
            w, h = image.size
            bounds = image.getchannel("A").getbbox()
            if bounds is None:
                trimmed[key] = (image, 0, 0)
            else:
                left, top, right, bottom = bounds
                trimmed[key] = (image.crop(bounds), left + right - w, top + bottom - h)
        return trimmed[key]

    def clip(name, images, ticks, loop, sprite=None):
        if not isinstance(ticks, list):
            ticks = [ticks] * len(images)
        if sprite is not None:
            lit = bake_sprite_frames(images, boss_nodes, sprite, local_lights, ambient_energy=ambient)
            images = [bake_luminance_curve(image) for image in lit]
        specs.append((name, [trim(image) for image in images], ticks, loop, sprite is not None))

    clip("IB_BODY", [load("bossBody")], 600, False, "MainSprite")
    clip("IB_BIGGUN", cells(load("IntroBossBigGun"), 22, 37, [(0, 0), (22, 0), (0, 37), (0, 0)]),
         6, False, "BigGunSprite")
    clip("IB_ORB", cells(load("IntroBossOrb"), 28, 28, [(0, 0), (28, 0), (0, 28), (0, 28), (28, 0)]),
         4, True, "Orb")
    wheels = cells(load("IntroBossWheels"), 109, 30, [(x, y) for y in (0, 30) for x in (0, 109, 218)])
    clip("IB_WHEELS_FWD", wheels, 3, True, "Wheels")
    clip("IB_WHEELS_BWD", wheels[::-1], 3, True, "Wheels")
    gun = load("IntroBossGun")
    clip("IB_GUN", cells(gun, 63, 30, [(0, 0), (63, 0), (0, 30), (0, 0)]), 6, False, "Gun")
    clip("IB_GUN_DEAD", cells(gun, 63, 30, [(63, 30)]), 600, False, "Gun")
    clip("IB_FACE", cells(load("IntroBossHead"), 56, 109, [(0, 0), (56, 0), (0, 109), (56, 0)]),
         [34, 9, 9, 9], True, "Face")
    clip("IB_SPARKS", cells(load("damageSparksYellow"), 64, 64, [(i * 64, 0) for i in range(6)]), 4, True)
    clip("IB_SHOT", cells(load("introBossShot"), 31, 25,
                          [(31, 0), (0, 0), (31, 0), (0, 25), (31, 0), (31, 25)]), [3, 3, 3, 3, 3, 1], True)
    clip("IB_BIGSHOT", cells(load("bossBigGunShot"), 48, 48, [(i * 48, 0) for i in range(4)]), 7, True)

    debris_images = {}
    for key, name in (("GUN", "brokenPartGun"), ("ORB", "brokenPartOrb"), ("WHEELS1", "brokenPartWheels1"),
                      ("WHEELS2", "brokenPartWheels2"), ("FACE1", "brokenPartFace1"),
                      ("FACE2", "brokenPartFace2"), ("PART1", "brokenPartGunPart1"),
                      ("PART2", "brokenPartGunPart2"), ("PART3", "brokenPartGunPart3"),
                      ("PART4", "brokenPartGunPart4")):
        debris_images[key] = load(name)

    # Tall sprites first keeps the shelf packer inside 512x512.
    pending = [entry[0] for spec in specs for entry in spec[1]] + list(debris_images.values())
    for image in sorted(pending, key=lambda im: -im.height):
        try:
            atlas.add(image)
        except ValueError:
            print('FAIL', image.size, atlas.x, atlas.y, atlas.row_height); raise
    lit_rects = set()
    for name, entries, ticks, loop, lit in specs:
        start = len(frames)
        for (image, cx, cy), tick in zip(entries, ticks):
            index = atlas.add(image)
            frames.append((index, tick, cx, cy))
            if lit:
                lit_rects.add(index)
        animations.append((name, start, len(entries), int(loop)))
    debris = {key: atlas.add(image) for key, image in debris_images.items()}

    bars = SOURCE / "assets/sprites/Menus/HealthBars"
    with Image.open(bars / "emptyBossBar.png") as src:
        bar_rect = atlas.add(src.convert("RGBA"))
    with Image.open(bars / "oneHealthAnimated.png") as src:
        pip_rect = atlas.add(src.convert("RGBA").crop((0, 0, 8, 3)))

    # The four truck variants go into the free corner under the HP bar.
    truck_start = len(frames)
    for i, name in enumerate(("truck", "truck2", "truck3", "truck4")):
        with Image.open(SOURCE / "assets/sprites/Objects/Truck" / f"{name}.png") as src:
            image = src.convert("RGBA")
        x, y = 320 + (i % 2) * 96, 430 + (i // 2) * 40
        if any(rx < x + 96 and x < rx + rw and ry < y + 40 and y < ry + rh for rx, ry, rw, rh in atlas.rects):
            raise ValueError("Truck sprites overlap the atlas")
        atlas.image.paste(image, (x, y))
        atlas.rects.append((x, y, 96, 40))
        frames.append((len(atlas.rects) - 1, 600, 0, 0))
    animations.append(("IB_TRUCK", truck_start, 4, 0))

    # Preserve the per-sprite lighting and keep the HUD independent of it.
    raw = lit_rects | {bar_rect, pip_rect}

    output = ROOT / "romfs/boss_intro.t3x"
    header = ROOT / "generated/boss_intro_data.h"
    output.parent.mkdir(exist_ok=True)
    header.parent.mkdir(exist_ok=True)

    names = "\n".join(f"    {name}," for name, *_ in animations)
    debris_lines = "\n".join(f"constexpr int IB_DEBRIS_{k} = {v};" for k, v in debris.items())
    header.write_text(f"""// Generated by tools/make_intro_boss_assets.py.
#pragma once

#include "../source/camera.h"

{encounter_metadata()}

constexpr int IB_ATLAS_SIZE = {ATLAS_SIZE};
constexpr int IB_BAR_RECT = {bar_rect};
constexpr int IB_PIP_RECT = {pip_rect};
{debris_lines}
enum IntroBossAnim {{
{names}
}};
struct IntroBossRect {{ int x, y, w, h; }};
struct IntroBossFrame {{ int rect, ticks, centerX2, centerY2; }};
struct IntroBossClip {{ int start, count; bool loop; }};

static constexpr IntroBossRect introBossRects[] = {{
{table_rows(atlas.rects)}
}};
static constexpr IntroBossFrame introBossFrames[] = {{
{table_rows(frames)}
}};
static constexpr IntroBossClip introBossClips[] = {{
{table_rows(row[1:] for row in animations)}
}};
""", encoding="utf-8")

    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        image = Path(temp) / "boss_intro.png"
        baked = bake_ambient(atlas.image.copy())
        for index in raw:
            x, y, w, h = atlas.rects[index]
            baked.paste(atlas.image.crop((x, y, x + w, y + h)), (x, y))
        baked.save(image)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(image)], check=True)

    used = max(y + h for _, y, _, h in atlas.rects)
    right = max(x + w for x, _, w, _ in atlas.rects)
    print(f"Intro boss atlas: {ATLAS_SIZE}x{ATLAS_SIZE} RGBA5551, {output.stat().st_size:,} bytes on disk, "
          f"{ATLAS_SIZE * ATLAS_SIZE * 2:,} bytes in VRAM, {len(atlas.rects)} rects, "
          f"used {right}x{used}")


if __name__ == "__main__":
    main()
