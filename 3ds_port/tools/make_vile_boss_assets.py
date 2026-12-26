"""Export Sigma 1 Vile Ride Armor boss and Vile flee-sprite art, dialogs, and verified arena anchors."""

import csv
import json
import re
import struct
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

import audit_godot_stage as godot
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image, scene_blocks, sprite_animation_specs

BODY = "scenes/Enemies/vile_ride_armour.tscn"
SHOT = "scenes/FX/vile_enemy_shot.tscn"
SMOKE = "scenes/FX/vile_armour_smoke.tscn"
LEVEL = "scenes/Levels/sigma1_level.tscn"
TICK_UNITS = 10_000

SPRITES = {
    BODY: {
        "AnimatedSprite2D": {
            "dash": "DASH",
            "dashPunch": "DASH_PUNCH",
            "dying": "DYING",
            "endDash": "END_DASH",
            "holdX": "HOLD_X",
            "idle": "IDLE",
            "jump": "JUMP",
            "land": "LAND",
            "punch": "PUNCH",
            "walk": "WALK",
        },
        "Sparks": {"default": "SPARKS"},
    },
    SHOT: {"AnimatedSprite2D": {"default": "SHOT"}},
    SMOKE: {"AnimatedSprite2D": {"default": "VENT_SMOKE"}},
}

VILE_FLEE_CLIPS = {
    "idle": "VILE_FLEE_IDLE",
    "startDash": "VILE_FLEE_START_DASH",
    "dashing": "VILE_FLEE_DASHING",
}


def cpp_values(values):
    return ", ".join(map(cpp_float, values))


def sprite_pose(node_data):
    props = node_data.props
    scale, scale_y = godot.vec(node_data, "scale", (1.0, 1.0))
    assert scale == scale_y
    assert props.get("flip_v", "false") == "false"
    assert float(props.get("rotation", 0)) == 0
    assert props.get("centered", "true") == "true"
    x, y = godot.vec(node_data, "position")
    ox, oy = godot.vec(node_data, "offset")
    return x, y, ox, oy, scale, props.get("flip_h", "false") == "true"


def export_animations(atlas):
    wanted = {}
    poses = []
    for scene, sprites in SPRITES.items():
        _, _, nodes = godot.parse(SOURCE / scene)
        specs = sprite_animation_specs(scene)
        wanted[scene] = {}
        for path, names in sprites.items():
            sprite = nodes[path]
            resource = re.fullmatch(r'SubResource\("([^"]+)"\)', sprite.props["sprite_frames"])[1]
            assert {name for key, name in specs if key == resource} == names.keys(), (scene, path)
            wanted[scene].update({(resource, name): f"VB_{clip}" for name, clip in names.items()})
            *transform, flip = sprite_pose(sprite)
            values = f"{cpp_values(transform)}, {str(flip).lower()}"
            poses += [f"constexpr VileBossPose VB_{clip}_POSE = {{ {values} }};" for clip in names.values()]

    # Include VileSprite (flee animation) from sigma1_level.tscn.
    _, _, level_nodes = godot.parse(SOURCE / LEVEL)
    vile_sprite = level_nodes["FX/VileSprite"]
    vile_res = re.fullmatch(r'SubResource\("([^"]+)"\)', vile_sprite.props["sprite_frames"])[1]
    level_specs = sprite_animation_specs(LEVEL)
    assert {name for key, name in level_specs if key == vile_res} == VILE_FLEE_CLIPS.keys()
    wanted[LEVEL] = {(vile_res, name): f"VB_{clip}" for name, clip in VILE_FLEE_CLIPS.items()}
    *vile_transform, vile_flip = sprite_pose(vile_sprite)
    poses.append(f"constexpr VileBossPose VB_VILE_FLEE_POSE = {{ {cpp_values(vile_transform)}, {str(vile_flip).lower()} }};")

    frames, clips = pack_animations(atlas, wanted, trim=True, ticks_per_second=60 * TICK_UNITS)
    exported = {name: (frames[start:start + count], loop) for name, start, count, loop in clips}
    for scene, names in wanted.items():
        specs = sprite_animation_specs(scene)
        for key, name in names.items():
            loop, fps, durations = specs[key]
            steps, actual_loop = exported[name]
            assert actual_loop == loop, (scene, name, actual_loop, loop)
            assert [tick for _, tick, _, _ in steps] == [
                max(1, round(duration * 60 * TICK_UNITS / fps)) for duration in durations
            ], (scene, name)
            print(f"  {name}: {len(steps)} frames, {fps:g} fps, loop={loop}")
    return frames, clips, "\n".join(poses)


def arena_probe():
    data = (ROOT / "romfs/sigma1_stage.bin").read_bytes()
    assert data[:4] == b"XSTG"
    width, height, origin_x, origin_y = struct.unpack_from("<HHhh", data, 8)
    collision, _, shapes = struct.unpack_from("<III", data, 36)

    def solid(x, y):
        tx, px = divmod(int(x), 16)
        ty, py = divmod(int(y), 16)
        if not (0 <= tx - origin_x < width and 0 <= ty - origin_y < height):
            return False
        index = data[collision + (ty - origin_y) * width + tx - origin_x]
        mask, = struct.unpack_from("<H", data, shapes + 2 + 32 * index + 2 * px)
        return bool(mask & (1 << py))

    return solid


def export_geometry():
    level = (SOURCE / "scripts/Levels/sigma1_level.gd").read_text(encoding="utf-8")
    spawn = re.search(r'Enemies\.spawn_boss\(Vector2\((-?\d+), (-?\d+)\), "vileridearmorboss"', level)
    sx, sy = map(int, spawn.groups())
    assert (sx, sy) == (2135, -2124), (sx, sy)

    solid = arena_probe()
    floor_rows = {next(row for row in range(sy - 16, sy + 64) if solid(col, row)) for col in range(1670, 2170, 4)}
    assert len(floor_rows) == 1, floor_rows
    floor_y = floor_rows.pop()
    ceil_y = next(row for row in range(sy, sy - 320, -1) if solid(1850, row))

    _, _, level_nodes = godot.parse(SOURCE / LEVEL)
    vile_x, vile_y = godot.vec(level_nodes["FX/VileSprite"], "position")
    dialog_delay = round(60 * float(level_nodes["startDialogTimer"].props["wait_time"]))

    print(f"  Vile arena: spawn=({sx}, {sy}), floor_y={floor_y}, ceil_y={ceil_y}, "
          f"vile_sprite=({vile_x}, {vile_y}), dialog_delay={dialog_delay}")
    return f"""constexpr float VB_SPAWN_X = {cpp_float(sx)};
constexpr float VB_SPAWN_Y = {cpp_float(sy)};
constexpr float VB_FLOOR_Y = {cpp_float(floor_y)};
constexpr float VB_CEILING_Y = {cpp_float(ceil_y)};
constexpr float VB_ARENA_LEFT = 1663.750000f;  // Door2 right face
constexpr float VB_ARENA_RIGHT = 2016.250000f; // TallDoor left face
constexpr float VB_VILE_FLEE_X = {cpp_float(vile_x)};
constexpr float VB_VILE_FLEE_Y = {cpp_float(vile_y)};
constexpr float VB_VILE_FLEE_END_X = 2192.000000f;
constexpr int VB_DIALOG_DELAY_TICKS = {dialog_delay};"""


def export_dialog(rel_path):
    blocks = dict(sections((SOURCE / rel_path).read_text(encoding="utf-8")))
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        english = {row[0]: row[1] for row in csv.reader(source) if len(row) > 1}
    lines = []
    for key in re.findall(r'SubResource\("([^"]+)"\)', blocks["resource"]):
        block = blocks[f'sub_resource type="Resource" id="{key}"']
        speaker = re.search(r'^speaker = "([^"]+)"', block, re.M)[1]
        text_key = re.search(r'^text = "([^"]+)"', block, re.M)[1]
        lines.append(({"vile": "DLG_VILE", "x": "DLG_X"}[speaker], json.dumps(english[text_key])))
    return table_rows(lines)


def write_atlas(atlas):
    for width, height in ((256, 256), (256, 512), (512, 256), (512, 512), (1024, 512)):
        try:
            atlas.layout(bounds=(width - 1, height - 1))
            break
        except ValueError:
            continue
    else:
        raise ValueError("Vile boss sprites exceed 1024x512")
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    output = ROOT / "romfs/boss_vile_sigma1.t3x"
    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        png = Path(temp) / "boss_vile_sigma1.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"boss_vile_sigma1: {width}x{height} RGBA5551, {width * height * 2 // 1024} KiB RAM, "
          f"{output.stat().st_size} bytes on disk, {len(atlas.rects)} rects")


def main():
    atlas = BossAtlas(1024, 512)
    frames, clips, poses = export_animations(atlas)
    geometry = export_geometry()
    bars = SOURCE / "assets/sprites/Menus/HealthBars"
    art = [
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
    ]
    ids = "\n".join(f"constexpr int VB_{name}_RECT = {add_image(atlas, path, crop)};" for name, path, crop in art)
    names = "\n".join(f"    {name}," for name, *_ in clips)
    write_atlas(atlas)
    header = f"""// Generated by tools/make_vile_boss_assets.py.
#pragma once

#include "../source/dialog.h"

enum VileBossClip
{{
{names}
}};

struct VileBossRect {{ int x, y, w, h; }};
struct VileBossStep {{ int rect, ticks, centerX2, centerY2; }};
struct VileBossAnim {{ int start, count, loop; }};
struct VileBossPose {{ float x, y, offsetX, offsetY, scale; bool flip; }};
constexpr int VB_TICK_UNITS = {TICK_UNITS};
{ids}
{poses}
{geometry}

constexpr VileBossRect vileBossRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr VileBossStep vileBossSteps[] = {{
{table_rows(frames)}
}};
constexpr VileBossAnim vileBossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};
constexpr DialogLine sigma1VilePrefightDialog[] = {{
{export_dialog("scripts/Cutscenes/Dialogs/Sigma1_Level/sigma1_vile_prefight.tres")}
}};
constexpr DialogLine sigma1VilePostfightDialog[] = {{
{export_dialog("scripts/Cutscenes/Dialogs/Sigma1_Level/sigma1_vile_postfight.tres")}
}};
"""
    (ROOT / "generated/vile_boss_data.h").write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
