"""Export Stellar Prime's encounter art and verify all animations and arena anchors."""

import csv
import json
import math
import re
import struct
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

import audit_godot_stage as godot
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image, scene_blocks, sprite_animation_specs

DIRECTORY = "scenes/Enemies/Space_Boss/"
BODY = DIRECTORY + "space_boss.tscn"
DEATH_FX = "scenes/FX/boss_death_fx.tscn"
SHOT = DIRECTORY + "space_boss_shot.tscn"
SHOT_FLASH = DIRECTORY + "space_boss_shot_flash.tscn"
BALL = DIRECTORY + "space_boss_shot_ball.tscn"
BALL_AIR = DIRECTORY + "space_boss_shot_ball_in_air.tscn"
ELECT = DIRECTORY + "space_boss_electricity.tscn"
SPAWN_ELECT = DIRECTORY + "space_boss_spawn_elect.tscn"
LEVEL = "scenes/Levels/space_level.tscn"
TICK_UNITS = 10_000

SPRITES = {
    BODY: {
        "AnimatedSprite2D": {
            "dying": "DYING", "dyingInAir": "DYING_IN_AIR",
            "dyingInAirSaber": "DYING_IN_AIR_SABER", "dyingSaber": "DYING_SABER",
            "fall": "FALL", "hurt": "HURT", "idle": "IDLE",
            "inAirAttack": "IN_AIR_ATTACK", "intro": "INTRO", "jump": "JUMP",
            "kick": "KICK", "land": "LAND",
            "shootMultiDown": "SHOOT_MULTI_DOWN", "shootMultiUp": "SHOOT_MULTI_UP",
            "shootSingle": "SHOOT_SINGLE", "spawnElect": "SPAWN_ELECT",
            "startJump": "START_JUMP",
        },
        "AnimatedSprite2D/Mouth": {"default": "MOUTH"},
        "AnimatedSprite2D/ShieldFront": {"default": "SHIELD_FRONT"},
        "AnimatedSprite2D/ShieldBack": {"default": "SHIELD_BACK"},
        "BossDeathFx": {"default": "DEATH_FX"},
    },
    SHOT: {"AnimatedSprite2D": {"default": "SHOT", "hit": "SHOT_HIT"}},
    SHOT_FLASH: {".": {"default": "SHOT_FLASH"}},
    BALL: {"AnimatedSprite2D": {"default": "BALL", "hit": "BALL_HIT"}},
    ELECT: {
        "AnimatedSprite2D": {"default": "ELECT_IDLE", "turnOn": "ELECT_TURN_ON"},
        "AnimatedSprite2D/electricity": {"blank": "BEAM_BLANK", "default": "BEAM_IDLE", "turnOn": "BEAM_TURN_ON"},
    },
    SPAWN_ELECT: {".": {"default": "SPAWN_ELECT_FX"}},
}


def cpp_values(values):
    return ", ".join(map(cpp_float, values))


def sprite_pose(node_data, allow_rotation=False, allow_flip_v=False):
    props = node_data.props
    scale, scale_y = godot.vec(node_data, "scale", (1.0, 1.0))
    assert scale == scale_y
    if not allow_flip_v:
        assert props.get("flip_v", "false") == "false"
    if not allow_rotation:
        assert float(props.get("rotation", 0)) == 0
    assert props.get("centered", "true") == "true"
    x, y = godot.vec(node_data, "position")
    ox, oy = godot.vec(node_data, "offset")
    return x, y, ox, oy, scale, props.get("flip_h", "false") == "true"


def animations(atlas):
    wanted, death = {}, {}
    poses = []
    for scene, sprites in SPRITES.items():
        _, _, nodes = godot.parse(SOURCE / scene)
        specs = sprite_animation_specs(scene)
        wanted[scene] = {}
        for path, names in sprites.items():
            sprite = nodes[path]
            resource = re.fullmatch(r'SubResource\("([^"]+)"\)', sprite.props["sprite_frames"])[1]
            assert {name for key, name in specs if key == resource} == names.keys(), (scene, path)
            clips = {(resource, name): clip for name, clip in names.items()}
            if path == "BossDeathFx":
                death.update(clips)
                sprite = godot.parse(SOURCE / DEATH_FX)[2]["."]
            else:
                wanted[scene].update(clips)
            *transform, flip = sprite_pose(sprite, allow_rotation=(scene == SPAWN_ELECT))
            values = f"{cpp_values(transform)}, {str(flip).lower()}"
            poses += [f"constexpr SpaceBossPose SB_{clip}_POSE = {{ {values} }};" for clip in names.values()]
        assert specs.keys() == wanted[scene].keys() | (death.keys() if scene == BODY else set()), scene
        assert not any("margin =" in block for key, block in scene_blocks(scene).items()
                       if key.startswith('sub_resource type="AtlasTexture"')), scene

    # Verify space_boss_shot_ball_in_air.tscn uses the exact same ball animations and transforms.
    ball_specs = list(sprite_animation_specs(BALL).values())
    air_ball_specs = list(sprite_animation_specs(BALL_AIR).values())
    assert ball_specs == air_ball_specs, "In-air ball animations diverged from ground ball"

    # Verify electricity2 shares electricity's SpriteFrames and is vertically flipped at (0, 35).
    _, _, elect_nodes = godot.parse(SOURCE / ELECT)
    beam1 = elect_nodes["AnimatedSprite2D/electricity"]
    beam2 = elect_nodes["AnimatedSprite2D/electricity2"]
    assert beam1.props["sprite_frames"] == beam2.props["sprite_frames"]
    assert beam2.props.get("flip_v") == "true"
    *beam2_transform, beam2_flip = sprite_pose(beam2, allow_flip_v=True)
    poses.append(f"constexpr SpaceBossPose SB_BEAM2_POSE = {{ {cpp_values(beam2_transform)}, {str(beam2_flip).lower()} }};")

    frames, clips = pack_animations(atlas, wanted, trim=True, ticks_per_second=60 * TICK_UNITS)
    # Audit BossDeathFx separately; shared boss_death supplies the runtime radial effect.
    death_atlas = BossAtlas(1024, 1024)
    death_frames, death_clips = pack_animations(death_atlas, {BODY: death}, trim=True,
                                                ticks_per_second=60 * TICK_UNITS)
    for scene, names in wanted.items():
        specs = sprite_animation_specs(scene)
        exported = {name: (frames[start:start + count], loop) for name, start, count, loop in clips}
        if scene == BODY:
            name, _, _, loop = death_clips[0]
            exported[name] = death_frames, loop
            names = names | death
        for key, name in names.items():
            loop, fps, durations = specs[key]
            steps, actual_loop = exported[name]
            assert actual_loop == loop, (scene, name, actual_loop, loop)
            assert [tick for _, tick, _, _ in steps] == [
                max(1, round(duration * 60 * TICK_UNITS / fps)) for duration in durations
            ], (scene, name)
            print(f"  {name}: {len(steps)} frames, {fps:g} fps, loop={loop}")
    return frames, clips, "\n".join(poses)


def shape(scene, path):
    _, _, nodes = godot.parse(SOURCE / scene)
    node = nodes[path]
    shape_id = re.fullmatch(r'SubResource\("([^"]+)"\)', node.props["shape"])[1]
    key, body = next((key, body) for key, body in scene_blocks(scene).items()
                     if key.endswith(f'id="{shape_id}"'))
    radius = float(re.search(r'^radius = ([\d.]+)', body, re.M)[1])
    height = re.search(r'^height = ([\d.]+)', body, re.M)
    half_h = (float(height[1]) if height else 20.0) / 2 if "CapsuleShape2D" in key else radius
    sx, sy = godot.vec(node, "scale", (1, 1))
    hw, hh = radius * sx, half_h * sy
    rot = abs(float(node.props.get("rotation", 0.0)))
    if abs(rot - math.pi / 2) < 0.02:
        hw, hh = hh, hw
    return *godot.world_pos(node, nodes), hw, hh


def arena_probe():
    data = (ROOT / "romfs/space_stage.bin").read_bytes()
    assert data[:4] == b"XSTG"
    width, height, origin_x, origin_y = struct.unpack_from("<HHhh", data, 8)
    collision, _, shapes = struct.unpack_from("<III", data, 36)

    def solid(x, y):
        tx, px = divmod(x, 16)
        ty, py = divmod(y, 16)
        assert 0 <= tx - origin_x < width and 0 <= ty - origin_y < height
        index = data[collision + (ty - origin_y) * width + tx - origin_x]
        mask, = struct.unpack_from("<H", data, shapes + 2 + 32 * index + 2 * px)
        return bool(mask & (1 << py))

    return solid


def geometry(atlas, frames, clips):
    level = (SOURCE / "scripts/Levels/space_level.gd").read_text(encoding="utf-8")
    spawn = re.search(r'Enemies\.spawn_boss\(Vector2\((-?\d+), (-?\d+)\), "spaceboss"', level)
    x, y = map(int, spawn.groups())
    assert (x, y) == (5890, -2210), (x, y)

    boss_scene = level.split("func _boss_scene():", 1)[1].split("\nfunc ", 1)[0]
    run_in_x = float(re.search(r'player\.position\.x > ([\d.]+)', boss_scene)[1])
    exit_x = float(re.search(r'GameManager\.space_level_complete and player\.position\.x >= ([\d.]+)', boss_scene)[1])
    warning_x = float(re.search(r'not GameManager\.space_level_complete and player\.position\.x >= ([\d.]+)', boss_scene)[1])
    assert (run_in_x, warning_x, exit_x) == (5585.0, 5715.0, 5730.0), (run_in_x, warning_x, exit_x)

    body_cx, body_cy, body_hw, body_hh = shape(BODY, "CollisionShape2D")
    assert abs(body_cy + body_hh) < 1e-4, f"Body bottom should sit at y=0: {body_cy + body_hh}"

    solid = arena_probe()
    floor_rows = {
        next(row for row in range(y, y + 160) if solid(col, row))
        for col in range(5610, 5940)
    }
    assert len(floor_rows) == 1, floor_rows
    floor_y = floor_rows.pop()
    ceil_rows = {
        next(row for row in range(y, y - 160, -1) if solid(col, row))
        for col in range(5610, 5940)
    }
    assert len(ceil_rows) == 1, ceil_rows
    ceil_y = ceil_rows.pop()
    right_wall = next(col for col in range(x, x + 200) if solid(col, y))
    # The boss door solid in space_progression.h ends at x = 5599.75 (tile wall at 5599).
    left_wall = next(col for col in range(x, 5500, -1) if solid(col, y)) + 1

    sprite = godot.parse(SOURCE / BODY)[2]["AnimatedSprite2D"]
    _, sy, _, oy, scale, _ = sprite_pose(sprite)
    for name, start, count, _ in clips:
        if name in ("IDLE", "LAND"):
            feet = {sy + scale * (oy + (cy + atlas.images[rect].height) / 2)
                    for rect, _, _, cy in frames[start:start + count]}
            assert feet == {-0.5}, (name, feet)

    print(f"  Spawn ({x}, {y}), floor y={floor_y} (delta={floor_y - y}px), "
          f"ceiling y={ceil_y}, walls [{left_wall}..{right_wall}], feet=-0.5px")
    scalars = {
        "SPAWN_X": x, "SPAWN_Y": y,
        "RUN_IN_X": run_in_x, "WARNING_X": warning_x, "EXIT_X": exit_x,
        "FLOOR_Y": floor_y, "CEILING_Y": ceil_y,
        "WALL_LEFT": left_wall, "WALL_RIGHT": right_wall,
    }
    output = [f"constexpr float SB_{name} = {cpp_float(value)};" for name, value in scalars.items()]
    for name, scene, path in (
        ("BODY", BODY, "CollisionShape2D"),
        ("HURT_BOX", BODY, "Damage/CollisionShape2D"),
        ("SHOT_HURT", SHOT, "Damage/CollisionShape2D"),
        ("BALL_HURT", BALL, "Damage/CollisionShape2D"),
        ("ELECT_HURT", ELECT, "Damage/CollisionShape2D"),
        ("BEAM_HURT", ELECT, "Damage2/Electricity"),
    ):
        output.append(f"constexpr SpaceBossBox SB_{name} = {{ {cpp_values(shape(scene, path))} }};")
    return "\n".join(output)


def dialogue():
    blocks = dict(sections((SOURCE / "scripts/Cutscenes/Dialogs/Space_Level/boss.tres").read_text(encoding="utf-8")))
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        english = {row[0]: row[1] for row in csv.reader(source) if len(row) > 1}
    lines = []
    for key in re.findall(r'SubResource\("([^"]+)"\)', blocks["resource"]):
        block = blocks[f'sub_resource type="Resource" id="{key}"']
        speaker = re.search(r'^speaker = "([^"]+)"', block, re.M)[1]
        line = re.search(r'^text = "([^"]+)"', block, re.M)[1]
        lines.append(({"stellar": "DLG_STELLAR", "x": "DLG_X"}[speaker], json.dumps(english[line])))
    return table_rows(lines)


def dialogue_timing():
    _, _, level = godot.parse(SOURCE / LEVEL)
    _, _, warning = godot.parse(SOURCE / "scenes/Menu/warning_label.tscn")
    warning_delay = float(warning["startDialogTimer"].props["wait_time"])
    stage_delay = float(level["WarningLabel"].props.get("dialog_delay", 0.0))
    delay = round(60 * (warning_delay + stage_delay))

    scene = "scenes/Menu/dialog.tscn"
    opening, = (block for name, block in scene_blocks(scene).items()
                if name.startswith('sub_resource type="Animation" ') and 'resource_name = "open"' in block)
    line_tick = round(60 * float(re.search(r'^length = ([\d.]+)', opening, re.M)[1]))
    tracks = {}
    for block in re.split(r'^tracks/\d+/type = "[^"]+"\n', opening, flags=re.M)[1:]:
        path = re.search(r'NodePath\("([^"]+)"\)', block)[1]
        times = re.search(r'"times": PackedFloat32Array\(([^)]+)\)', block)[1]
        tracks[path] = [round(float(t) * 60) for t in times.split(", ")], block
    (begin, end), movement = tracks["DialogScene/DialogBox:position"]
    assert tracks["DialogScene/DialogBox:scale"][0] == [begin, end]
    assert tracks["DialogScene/DialogBox:visible"][0] == [begin]
    assert 0 <= begin < end <= line_tick
    start, finish = (tuple(map(float, v.split(", "))) for v in re.findall(r'Vector2\(([^)]+)\)', movement))

    exts, _, nodes = godot.parse(SOURCE / scene)
    box = nodes["DialogScene/DialogBox"]
    assert box.props.get("centered", "true") == "true"
    texture = godot.EXT_ID_RE.fullmatch(box.props["texture"])[1]
    with Image.open(SOURCE / exts[texture][1].removeprefix("res://")) as image:
        pivot = tuple(offset - size / 2 for offset, size in zip(godot.vec(box, "offset"), image.size))
    offset = cpp_values(a - b - p for a, b, p in zip(start, finish, pivot))
    print(f"  Dialogue: {delay} ticks after spawn, opening {begin}-{end}, first line at {line_tick}")
    return f"""constexpr int SB_DIALOG_DELAY_TICKS = {delay};
constexpr DialogOpening SB_DIALOG_OPENING = {{ {begin}, {end}, {line_tick}, {offset} }};"""


def write_atlas(atlas):
    for width, height in ((256, 256), (256, 512), (512, 256), (512, 512), (1024, 512), (1024, 1024)):
        try:
            atlas.layout(bounds=(width - 1, height - 1))
            break
        except ValueError:
            continue
    else:
        raise ValueError("Stellar Prime's sprites exceed 1024x1024")
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    output = ROOT / "romfs/boss_space.t3x"
    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        png = Path(temp) / "boss_space.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"boss_space: {width}x{height}, {width * height * 2 // 1024} KiB, {output.stat().st_size} bytes on disk")


def main():
    atlas = BossAtlas(1024, 1024)
    frames, clips, poses = animations(atlas)
    arena = geometry(atlas, frames, clips)
    timing = dialogue_timing()
    sprites = SOURCE / "assets/sprites"
    bars = sprites / "Menus/HealthBars"
    art = [
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
        *((f"BROKEN{i}", sprites / f"Enemies/space_boss/brokenPart{i}.png", None) for i in range(1, 4)),
    ]
    ids = "\n".join(f"constexpr int SB_{name}_RECT = {add_image(atlas, path, crop)};" for name, path, crop in art)
    names = "\n".join(f"    SB_{name}," for name, *_ in clips)
    write_atlas(atlas)
    header = f"""// Generated by tools/make_space_boss_assets.py.
#pragma once

#include "../source/dialog.h"

enum SpaceBossClip
{{
{names}
}};

struct SpaceBossRect {{ int x, y, w, h; }};
struct SpaceBossStep {{ int rect, ticks, centerX2, centerY2; }};
struct SpaceBossAnim {{ int start, count, loop; }};
struct SpaceBossPose {{ float x, y, offsetX, offsetY, scale; bool flip; }};
struct SpaceBossBox {{ float x, y, halfW, halfH; }};
constexpr int SB_TICK_UNITS = {TICK_UNITS};
{ids}
{poses}
{arena}
{timing}

constexpr SpaceBossRect spaceBossRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr SpaceBossStep spaceBossSteps[] = {{
{table_rows(frames)}
}};
constexpr SpaceBossAnim spaceBossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};
constexpr DialogLine spaceBossDialog[] = {{
{dialogue()}
}};
"""
    (ROOT / "generated/space_boss_data.h").write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
