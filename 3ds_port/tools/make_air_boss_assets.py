"""Export Skyblade's encounter sprites and audit their Godot data."""

import csv
import json
import math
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
from make_train_boss_assets import add_image, drawing_transform, scene_blocks, sprite_animation_specs

DIRECTORY = "scenes/Enemies/Air_Boss/"
BODY = DIRECTORY + "air_boss.tscn"
SPRITES = {
    "BODY": (BODY, "AnimatedSprite2D", {
        "dying": "DYING", "dyingSaber": "DYING_SABER", "endSpinning": "END_SPIN",
        "falling": "FALLING", "flying": "FLYING", "highSwing": "HIGH_SWING", "idle": "IDLE",
        "inAirJump": "IN_AIR_JUMP", "intro": "INTRO", "landing": "LANDING", "lowSwing": "LOW_SWING",
        "spinning": "SPIN", "startJump": "START_JUMP", "startSpinning": "START_SPIN",
    }),
    "MOUTH": (BODY, "AnimatedSprite2D/Mouth", {"default": "MOUTH"}),
    "FLASH_HIGH": (DIRECTORY + "air_boss_flash_shot1.tscn", ".", {"default": "FLASH_HIGH"}),
    "FLASH_LOW": (DIRECTORY + "air_boss_flash_shot2.tscn", ".", {"default": "FLASH_LOW"}),
    "SWORD": (DIRECTORY + "sword_attack.tscn", "AnimatedSprite2D", {"default": "SWORD", "old": "SWORD_OLD"}),
    "IMPACT": (DIRECTORY + "sword_attack2.tscn", "AnimatedSprite2D", {"default": "IMPACT"}),
    "WIND": (DIRECTORY + "sword_attack_wind.tscn", "AnimatedSprite2D", {"default": "WIND"}),
}
TICK_UNITS = 10_000


def animations(atlas):
    wanted = {}
    poses = []
    for symbol, (scene, path, names) in SPRITES.items():
        sprite = godot.parse(SOURCE / scene)[2][path]
        resource = re.fullmatch(r'SubResource\("([^"]+)"\)', sprite.props["sprite_frames"])[1]
        wanted.setdefault(scene, {}).update({(resource, name): clip for name, clip in names.items()})
        x, y, ox, oy, scale, flip = drawing_transform(sprite)
        alpha = sprite.props.get("modulate", "Color(1, 1, 1, 1)")
        r, g, b, a = map(float, re.fullmatch(r'Color\(([^)]+)\)', alpha)[1].split(", "))
        assert (r, g, b) == (1, 1, 1)
        values = ", ".join(cpp_float(v) for v in (x, y, ox, oy, scale, a))
        poses.append(f"constexpr AirBossPose AB_{symbol}_POSE = {{ {values}, {str(flip).lower()} }};")

    frames, clips = pack_animations(atlas, wanted, trim=True, ticks_per_second=60 * TICK_UNITS)
    packed = {name: (start, count, loop) for name, start, count, loop in clips}
    for scene, names in wanted.items():
        assert not any("margin =" in body for key, body in scene_blocks(scene).items()
                       if key.startswith('sub_resource type="AtlasTexture"')), scene
        specs = sprite_animation_specs(scene)
        assert specs.keys() == names.keys(), (scene, specs.keys() ^ names.keys())
        for key, (loop, fps, durations) in specs.items():
            name = names[key]
            start, count, packed_loop = packed[name]
            assert (count, packed_loop) == (len(durations), loop), name
            assert [step[1] for step in frames[start:start + count]] == [
                max(1, round(d * 60 * TICK_UNITS / fps)) for d in durations
            ], name
            print(f"  {name}: {count} frames, {fps:g} fps, loop={loop}")
    return frames, clips, "\n".join(poses)


def shape(scene, path):
    _, _, nodes = godot.parse(SOURCE / scene)
    shape_node = nodes[path]
    x, y = godot.world_pos(shape_node, nodes)
    shape_id = re.fullmatch(r'SubResource\("([^"]+)"\)', shape_node.props["shape"])[1]
    for key, body in scene_blocks(scene).items():
        if not key.endswith(f'id="{shape_id}"'):
            continue
        if 'type="RectangleShape2D"' in key:
            w, h = map(float, re.search(r'^size = Vector2\(([^)]+)\)', body, re.M)[1].split(", "))
        else:
            assert 'type="CapsuleShape2D"' in key
            radius = re.search(r'^radius = ([\d.]+)', body, re.M)
            w = 2 * (float(radius[1]) if radius else 10.0)  # CapsuleShape2D default.
            h = float(re.search(r'^height = ([\d.]+)', body, re.M)[1])
        return x, y, w / 2, h / 2
    raise ValueError(f"Unresolved collision in {scene}: {path}")


def verify_floor(x0, x1, start_y):
    data = (ROOT / "romfs/air_stage.bin").read_bytes()
    assert data[:4] == b"XSTG"
    width, height, origin_x, origin_y = struct.unpack_from("<HHhh", data, 8)
    collision, _, shapes = struct.unpack_from("<III", data, 36)

    def first_solid(x):
        tx, px = divmod(x, 16)
        for y in range(start_y, (origin_y + height) * 16):
            ty, py = divmod(y, 16)
            assert 0 <= tx - origin_x < width and 0 <= ty - origin_y < height
            index = data[collision + (ty - origin_y) * width + tx - origin_x]
            mask, = struct.unpack_from("<H", data, shapes + 2 + 32 * index + 2 * px)
            if mask & (1 << py):
                return y
        raise ValueError(f"No arena floor at x={x}")

    rows = {first_solid(x) for x in range(math.floor(x0), math.ceil(x1))}
    assert rows == {242}, f"Unexpected Air landing floor: {rows}"
    return rows.pop()


def encounter_geometry():
    level = (SOURCE / "scripts/Levels/air_level.gd").read_text(encoding="utf-8")
    boss = (SOURCE / "scripts/Enemies/Air_Boss/air_boss.gd").read_text(encoding="utf-8")
    x, y = map(float, re.search(r'Enemies.spawn_boss\(Vector2\(([-\d]+), ([-\d]+)\), "airboss"', level).groups())
    run, warning = map(float, re.search(r'player.position.x > ([\d.]+) and player.position.x < ([\d.]+)', level).groups())
    exit_x = float(re.search(r'air_level_complete and player.position.x >= ([\d.]+)', level)[1])
    bx, by, half_w, half_h = shape(BODY, "CollisionShape2D")
    floor = verify_floor(x + bx - half_w, x + bx + half_w, math.floor(y + by + half_h))
    print(f"  Spawn ({x:g}, {y:g}): floor y={floor}, body rests at y={floor - by - half_h:g}")
    facing_x = list(map(float, re.findall(r'animated_sprite_2d.position.x = ([-\d.]+)', boss)))
    assert len(facing_x) == 2
    fields = {
        "SPAWN_X": x, "SPAWN_Y": y, "FLOOR_Y": floor, "RUN_IN_X": run, "WARNING_X": warning,
        "EXIT_X": exit_x, "FACING_RIGHT_X": facing_x[0], "FACING_LEFT_X": facing_x[1],
    }
    geometry = [
        ("BODY", BODY, "CollisionShape2D"),
        ("HURT", BODY, "Damage/CollisionShape2D"),
        ("FLYING_HURT", BODY, "Damage/CollisionShape2DFlying"),
        ("GUARD", BODY, "ProtectedArea/ProtectedCollision"),
        ("SWORD_HURT", SPRITES["SWORD"][0], "AnimatedSprite2D/Damage/CollisionShape2D"),
        ("IMPACT_HURT", SPRITES["IMPACT"][0], "Damage/CollisionShape2D"),
        ("WIND_HURT", SPRITES["WIND"][0], "Damage/CollisionShape2D"),
    ]
    rows = [f"constexpr float AB_{name} = {cpp_float(value)};" for name, value in fields.items()]
    for name, scene, path in geometry:
        values = ", ".join(map(cpp_float, shape(scene, path)))
        rows.append(f"constexpr AirBossBox AB_{name} = {{ {values} }};")
    return "\n".join(rows)


def beam_tracks():
    rows = []
    names = []
    for key, body in scene_blocks(BODY).items():
        if not key.startswith('sub_resource type="Animation" '):
            continue
        paths = re.findall(r'NodePath\("([^"]+)"\)', body)
        names.append(re.search(r'^resource_name = "([^"]+)"', body, re.M)[1]
                     if "resource_name" in body else "RESET")
        if names[-1] not in ("flyingBeam", "landingBeam"):
            continue
        assert paths == [f"{names[-1]}:{track}" for track in ("visible", "color", "size", "position")]
        times = re.findall(r'"times": PackedFloat32Array\(([^)]+)\)', body)
        visibility, color, size, pos = re.findall(r'"values": \[([^\]]+)\]', body)
        assert visibility == "false, true, false" and "loop_mode" not in body
        color_keys = [round(float(c.split(", ")[-1]) * 255) for c in re.findall(r'Color\(([^)]+)\)', color)]
        assert [round(float(t) * 60) for t in times[0].split(", ")] == [0, 2, 22]
        assert [round(float(t) * 60) for t in times[1].split(", ")] == [2, 8, 12, 22]
        assert all([round(float(t) * 60) for t in track.split(", ")] == [2, 22] for track in times[2:])
        axis = int(names[-1] == "flyingBeam")
        start_size, end_size = (float(v.split(", ")[axis]) for v in re.findall(r'Vector2\(([^)]+)\)', size))
        start_pos, end_pos = (float(v.split(", ")[axis]) for v in re.findall(r'Vector2\(([^)]+)\)', pos))
        rows.append(f"constexpr AirBossBeam AB_{'FLY' if axis else 'LAND'}_BEAM = "
                    f"{{ {start_pos:g}, {end_pos:g}, {start_size:g}, {end_size:g}, {{ {', '.join(map(str, color_keys))} }} }};")
    assert names == ["RESET", "default", "RESET", "flyingBeam", "landingBeam"], names
    print("  Animated tracks: landingBeam, flyingBeam and RESET; TurnToBlack/default and RESET (shared defeat)")
    return "\n".join(rows)


def dialogue():
    path = SOURCE / "scripts/Cutscenes/Dialogs/Air_Level/boss.tres"
    blocks = dict(sections(path.read_text(encoding="utf-8")))
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        english = {row[0]: row[1] for row in csv.reader(source) if len(row) > 1}
    rows = []
    for key in re.findall(r'SubResource\("([^"]+)"\)', blocks["resource"]):
        body = blocks[f'sub_resource type="Resource" id="{key}"']
        speaker = re.search(r'^speaker = "([^"]+)"', body, re.M)[1]
        line = re.search(r'^text = "([^"]+)"', body, re.M)[1]
        rows.append(({"skyblade": "DLG_SKYBLADE", "x": "DLG_X"}[speaker], json.dumps(english[line])))
    return table_rows(rows)


def write_atlas(atlas):
    # Reserve a transparent edge even if a sprite reaches the packer's last row or column.
    limit = 1024
    atlas.layout(bounds=(limit - 1, limit - 1))
    right = max(x + w for x, y, w, h in atlas.rects)
    bottom = max(y + h for x, y, w, h in atlas.rects)
    width, height = (max(8, 1 << edge.bit_length()) for edge in (right, bottom))
    assert width <= limit and height <= limit
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    output = ROOT / "romfs/boss_air.t3x"
    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        png = Path(temp) / "boss_air.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"boss_air: {width}x{height}, {width * height * 2 // 1024} KiB, {output.stat().st_size} bytes on disk")


def main():
    atlas = BossAtlas(width=1024, height=1024)
    frames, clips, poses = animations(atlas)
    art = SOURCE / "assets/sprites"
    bars = art / "Menus/HealthBars"
    swords = art / "Enemies/air_boss"
    statics = [
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
        ("SWORD_LEFT", swords / "sword.png", None),
        ("SWORD_RIGHT", swords / "sword2.png", None),
    ]
    ids = "\n".join(f"constexpr int AB_{name}_RECT = {add_image(atlas, path, crop)};"
                    for name, path, crop in statics)
    names = "\n".join(f"    AB_{name}," for name, *_ in clips)
    geometry = encounter_geometry()
    beams = beam_tracks()
    write_atlas(atlas)
    header = f"""// Generated by tools/make_air_boss_assets.py.
#pragma once

#include "../source/dialog.h"

enum AirBossClip
{{
{names}
}};

struct AirBossRect {{ int x, y, w, h; }};
struct AirBossStep {{ int rect, ticks, centerX2, centerY2; }};
struct AirBossAnim {{ int start, count, loop; }};
struct AirBossPose {{ float x, y, offsetX, offsetY, scale, alpha; bool flip; }};
struct AirBossBox {{ float x, y, halfW, halfH; }};
struct AirBossBeam {{ float startPos, endPos, startSize, endSize; unsigned char alpha[4]; }};
constexpr int AB_TICK_UNITS = {TICK_UNITS};
{ids}
{poses}
{geometry}
{beams}

constexpr AirBossRect airBossRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr AirBossStep airBossSteps[] = {{
{table_rows(frames)}
}};
constexpr AirBossAnim airBossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};
constexpr DialogLine airBossDialog[] = {{
{dialogue()}
}};
"""
    (ROOT / "generated/air_boss_data.h").write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
