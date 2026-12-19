"""Export Rail Raccoon's encounter art and check its Godot animation and collision data."""

import csv
import json
import math
import re
import struct

from PIL import Image

import audit_godot_stage as godot
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_snow_boss_assets import TallAtlas, write_atlas
from make_stage_assets import find_devkitpro, find_tex3ds
from make_swamp_stage_assets import cpp_float
from make_train_stage_assets import WORLD_DX

SCENE_DIR = "scenes/Enemies/Train_Boss/"
BODY = SCENE_DIR + "train_boss.tscn"
SHOT = SCENE_DIR + "train_boss_shot.tscn"
WALL = SCENE_DIR + "train_boss_wall.tscn"
FLASH = "scenes/FX/boss_shot_flash.tscn"
WARNING = "scenes/Menu/warning_label.tscn"
DEATH_FX = "scenes/FX/boss_death_fx.tscn"
DEATH_FX_KEY = ("SpriteFrames_8bngk", "default")
ART = SOURCE / "assets/sprites/Enemies/train_boss"
TICK_UNITS = 10_000

BODY_CLIPS = {
    "buildWall": "BUILD_WALL", "dying": "DYING", "dyingSaber": "DYING_SABER", "hurt": "HURT",
    "idle": "IDLE", "inAirJump": "IN_AIR", "intro": "INTRO", "land": "LAND",
    "shootHigh": "SHOOT_HIGH", "shootLow": "SHOOT_LOW", "shootScrap": "SHOOT_SCRAP",
    "startJump": "START_JUMP",
}
ANIMATIONS = {
    BODY: {("SpriteFrames_60tvu", name): clip for name, clip in BODY_CLIPS.items()} |
          {("SpriteFrames_mreqm", "default"): "MOUTH"},
    SHOT: {"default": "STRAIGHT"},
    FLASH: {"default": "FLASH"},
    WARNING: {"default": "WARNING"},
}


def scene_blocks(scene):
    return dict(sections((SOURCE / scene).read_text(encoding="utf-8")))


def sprite_animation_specs(scene):
    result = {}
    for name, body in scene_blocks(scene).items():
        if not name.startswith('sub_resource type="SpriteFrames"'):
            continue
        resource = re.search(r'id="([^"]+)"', name)[1]
        for frames, loop, clip, fps in re.findall(
            r'"frames": \[(.*?)\],\s*"loop": (\d+),\s*"name": &"([^"]+)",\s*"speed": ([\d.]+)', body, re.S
        ):
            durations = [float(d) for d in re.findall(r'"duration": ([\d.]+)', frames)]
            assert durations and len(durations) == frames.count('"texture":')
            result[resource, clip] = int(loop), float(fps), durations
        assert body.count('"name":') == sum(key[0] == resource for key in result), name
    return result


def palette_swap(image):
    # train_boss_shot.gd sets these uniforms for a high shot.
    palette = [("e6cd00", "b338ab"), ("d09300", "9449ae"),
               ("713d00", "413263"), ("b35a00", "6b408a")]
    rgb = [(bytes.fromhex(source), tuple(bytes.fromhex(target))) for source, target in palette]
    tile = image.copy()
    tile.putdata([
        (*next((target for source, target in rgb
                if sum((p[i] - source[i]) ** 2 for i in range(3)) < (0.1 * 255) ** 2), p[:3]), p[3])
        for p in image.getdata()
    ])
    return tile


def add_image(atlas, path, crop=None):
    with Image.open(path) as source:
        image = source.convert("RGBA")
        return atlas.add(image.crop(crop) if crop else image)


def audit_clips(atlas):
    frames, clips = pack_animations(atlas, ANIMATIONS, trim=True, ticks_per_second=60 * TICK_UNITS)
    packed = {name: (start, count, loop) for name, start, count, loop in clips}
    for scene, names in ANIMATIONS.items():
        specs = sprite_animation_specs(scene)
        for key, (loop, fps, durations) in specs.items():
            if scene == BODY and key == DEATH_FX_KEY:
                continue
            name = names[key if key in names else key[1]]
            start, count, loaded_loop = packed[name]
            assert (count, loaded_loop) == (len(durations), loop), name
            assert [step[1] for step in frames[start:start + count]] == [
                max(1, round(duration * 60 * TICK_UNITS / fps)) for duration in durations
            ], name
            print(f"  {name}: {count} frames, {fps:g} fps, loop={loop}")

    start, count, loop = packed["STRAIGHT"]
    clips.append(("STRAIGHT_HIGH", len(frames), count, loop))
    for rect, ticks, x, y in frames[start:start + count]:
        frames.append((atlas.add(palette_swap(atlas.images[rect])), ticks, x, y))
    return frames, clips


def node(scene, path):
    return godot.parse(SOURCE / scene)[2][path]


def drawing_transform(node_data):
    props = node_data.props
    scale, scale_y = godot.vec(node_data, "scale", (1.0, 1.0))
    assert scale == scale_y and props.get("flip_v", "false") == "false"
    assert float(props.get("rotation", 0)) == 0
    assert props.get("centered", "true") == "true"
    x, y = godot.vec(node_data, "position")
    ox, oy = godot.vec(node_data, "offset")
    return x, y, ox, oy, scale, props.get("flip_h", "false") == "true"


def shared_death_data():
    # Keep the authored timing and pivots for verification. boss_death renders
    # the radial effect, so these large textures need no space in the atlas.
    art = TallAtlas()
    frames, clips = pack_animations(art, {BODY: {DEATH_FX_KEY: "DEATH_FX"}}, trim=True,
                                    ticks_per_second=60 * TICK_UNITS)
    loop, fps, durations = sprite_animation_specs(BODY)[DEATH_FX_KEY]
    assert clips == [("DEATH_FX", 0, len(durations), loop)]
    assert [step[1] for step in frames] == [round(d * 60 * TICK_UNITS / fps) for d in durations]
    assert len(art.images) == 6
    pose = drawing_transform(node(DEATH_FX, "."))
    assert "offset" not in node(BODY, "BossDeathFx").props
    keys = []
    for name, body in scene_blocks(BODY).items():
        if not name.startswith('sub_resource type="Animation" '):
            continue
        assert 'path = NodePath("AnimatedSprite2D:self_modulate")' in body
        length = float(re.search(r'^length = ([\d.]+)', body, re.M)[1])
        assert not re.search(r'^loop_mode = [12]', body, re.M)
        times = list(map(float, re.search(r'"times": PackedFloat32Array\(([^)]+)\)', body)[1].split(", ")))
        colors = [tuple(map(float, c.split(", "))) for c in re.findall(r'Color\(([^)]+)\)', body)]
        assert len(times) == len(colors)
        keys += [tuple(cpp_float(v) for v in (length, time, *color)) for time, color in zip(times, colors)]
    assert len(keys) == 5
    print(f"  BossDeathFx: {len(frames)} frames, {fps:g} fps, loop={loop}; TurnToBlack default and RESET")
    rows = [(rect, ticks, x, y, *(art.images[rect].size if rect >= 0 else (0, 0)))
            for rect, ticks, x, y in frames]
    values = ", ".join(map(cpp_float, pose[:-1]))
    return f"""// Reference clips rendered by the shared boss death sequence.
constexpr TrainBossPose trainDeathFxPose = {{ {values}, {str(pose[-1]).lower()} }};
constexpr TrainBossAnim trainDeathFxAnim = {{ 0, {len(frames)}, {loop} }};
struct TrainDeathFxStep {{ int sourceFrame, ticks, centerX2, centerY2, width, height; }};
constexpr TrainDeathFxStep trainDeathFxSteps[] = {{
{table_rows(rows)}
}};
struct TrainDeathTintKey {{ float length, time, r, g, b, a; }};
constexpr TrainDeathTintKey trainDeathTintKeys[] = {{
{table_rows(keys)}
}};"""


def wall_tracks():
    blocks = scene_blocks(WALL)
    _, _, nodes = godot.parse(SOURCE / WALL)
    player = nodes["AnimationPlayer"].props
    library = re.search(r'SubResource\("([^"]+)"\)', player["libraries/"])[1]
    body = blocks[f'sub_resource type="AnimationLibrary" id="{library}"']
    resources = dict(re.findall(r'&"([^"]+)": SubResource\("([^"]+)"\)', body))
    assert set(resources) == {"Default", "RESET"} and player["autoplay"] == '&"Default"'
    speed = float(player["speed_scale"])

    def sample(track, seconds):
        assert 'interp = 1' in track[0]
        times = list(map(float, re.search(r'"times": PackedFloat32Array\(([^)]+)\)', track[1])[1].split(", ")))
        values = [tuple(map(float, v.split(", "))) for v in re.findall(r'Vector2\(([^)]+)\)', track[1])]
        assert len(times) == len(values) in (1, 2) and times[0] == 0
        if len(times) == 1:
            return values[0]
        t = min(1., seconds / times[1])
        return tuple(a + (b - a) * t for a, b in zip(*values))

    rows = []
    for name in ("Default", "RESET"):
        clip = blocks[f'sub_resource type="Animation" id="{resources[name]}"']
        assert not re.search(r'^loop_mode = [12]', clip, re.M)
        length = float(re.search(r'^length = ([\d.]+)', clip, re.M)[1])
        tracks = dict((path, (settings, keys)) for path, settings, keys in re.findall(
            r'path = NodePath\("([^"]+)"\)\n(.*?)tracks/\d+/keys = \{(.*?)\n\}', clip, re.S))
        ordered = [tracks[name] for name in ("CollisionShape2D:position", "Damage/CollisionShape2D:position",
                                             "ColorRect:position", "ColorRect:size")]
        emitter = tracks["GPUParticles2D:emitting"][1]
        assert all(tracks[f"GPUParticles2D{i}:emitting"][1] == emitter for i in ("2", "3"))
        stop = re.search(r'"times": PackedFloat32Array\(0, ([\d.]+)\)', emitter)
        for tick in range(math.ceil(length / speed * 60) + 1 if name == "Default" else 1):
            t = tick * speed / 60
            coords = tuple(coord for track in ordered for coord in sample(track, t))
            rows.append((*map(cpp_float, coords), str(not stop or t < float(stop[1])).lower()))
        print(f"  Wall {name}: {length:g}s at {speed:g}x, loop=0")
    return rows


def floor_row(x0, x1, start_y):
    data = (ROOT / "romfs/train_stage.bin").read_bytes()
    assert data[:4] == b"XSTG"
    width, height, origin_x, origin_y = struct.unpack_from("<HHhh", data, 8)
    collision, _, shapes = struct.unpack_from("<III", data, 36)

    def floor(x):
        tx, px = divmod(x, 16)
        for y in range(start_y, (origin_y + height) * 16):
            ty, py = divmod(y, 16)
            assert 0 <= tx - origin_x < width and 0 <= ty - origin_y < height
            shape = data[collision + (ty - origin_y) * width + tx - origin_x]
            mask, = struct.unpack_from("<H", data, shapes + 2 + 32 * shape + 2 * px)
            if mask & (1 << py):
                return y
        raise ValueError(f"No arena floor at x={x}")

    rows = {floor(x) for x in range(math.floor(x0), math.ceil(x1))}
    assert len(rows) == 1, f"Non-flat boss landing: {rows}"
    return rows.pop()


def dialogue_rows():
    path = SOURCE / "scripts/Cutscenes/Dialogs/Train_Level/boss.tres"
    blocks = dict(sections(path.read_text(encoding="utf-8")))
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        translations = {row[0]: row[1] for row in csv.reader(source) if len(row) > 1}
    rows = []
    for key in re.findall(r'SubResource\("([^"]+)"\)', blocks["resource"]):
        body = blocks[f'sub_resource type="Resource" id="{key}"']
        speaker = re.search(r'^speaker = "([^"]+)"', body, re.M)[1]
        line = re.search(r'^text = "([^"]+)"', body, re.M)[1]
        rows.append(({"railraccoon": "DLG_RAIL_RACCOON", "x": "DLG_X"}[speaker], json.dumps(translations[line])))
    return table_rows(rows)


def encounter_data():
    level = (SOURCE / "scripts/Levels/train_level.gd").read_text(encoding="utf-8")
    boss = (SOURCE / "scripts/Enemies/Train_Boss/train_boss.gd").read_text(encoding="utf-8")
    x, y = map(int, re.search(r'Enemies.spawn_boss\(Vector2\((-?\d+), (-?\d+)\), "trainboss"', level).groups())
    left = float(re.search(r'if player.position.x > ([-\d.]+) and not running_into_boss_place', level)[1])
    warning = float(re.search(r'and player.position.x >= ([-\d.]+) and not boss_scene_ended', level)[1])
    exit_x = float(re.search(r'elif GameManager.train_level_complete and player.position.x >= ([-\d.]+)', level)[1])
    body = node(BODY, "CollisionShape2D")
    body_x, body_y = godot.vec(body, "position")
    shape = re.search(r'SubResource\("([^"]+)"\)', body.props["shape"])[1]
    shape_data = scene_blocks(BODY)[f'sub_resource type="RectangleShape2D" id="{shape}"']
    size = re.search(r'^size = Vector2\(([^)]+)\)', shape_data, re.M)
    body_w, body_h = map(float, size[1].split(", "))
    footprint = x + WORLD_DX + body_x
    start_y = math.floor(y + body_y + body_h / 2)
    landed = floor_row(footprint - body_w / 2, footprint + body_w / 2, start_y)
    print(f"  Spawn ({x}, {y}) + dx={WORLD_DX}: floor y={landed}, body origin rests at {landed - (body_y + body_h / 2):g}")
    assert y < landed and landed == 34
    flip_positions = list(map(float, re.findall(r'animated_sprite_2d.position.x = ([-\d.]+)', boss)))
    assert len(flip_positions) == 2
    fields = {
        "SPAWN_X": x + WORLD_DX, "SPAWN_Y": y, "FLOOR_Y": landed, "RUN_IN_X": left + WORLD_DX,
        "WARNING_X": warning + WORLD_DX, "EXIT_X": exit_x + WORLD_DX,
        "BODY_X": body_x, "BODY_FEET": body_y + body_h / 2, "BODY_HALF_W": body_w / 2,
        "BODY_HEIGHT": body_h, "FACING_RIGHT_X": flip_positions[0], "FACING_LEFT_X": flip_positions[1],
    }
    return "\n".join(f"constexpr float TRB_{name} = {cpp_float(value)};" for name, value in fields.items())


def main():
    tex3ds = find_tex3ds(find_devkitpro())
    for scene in (*ANIMATIONS, WALL):
        assert not any("margin =" in body for name, body in scene_blocks(scene).items()
                       if name.startswith('sub_resource type="AtlasTexture"')), scene
    atlas = TallAtlas()
    frames, clips = audit_clips(atlas)
    bars = SOURCE / "assets/sprites/Menus/HealthBars"
    statics = [("BAR", bars / "emptyBossBar.png", None),
               ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
               ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
               ("SCRAP", ART / "scrapShotSprite.png", None), ("WALL", ART / "scrapWall.png", None),
               ("ARM_LEFT", ART / "trainArm2.png", None), ("ARM_RIGHT", ART / "trainArm.png", None)]
    statics += [(f"PART_{i}", ART / f"brokenPart{i}.png", None) for i in range(1, 9)]
    ids = "\n".join(f"constexpr int TRB_{name}_RECT = {add_image(atlas, path, crop)};" for name, path, crop in statics)
    transforms = {
        "BODY": (BODY, "AnimatedSprite2D"), "MOUTH": (BODY, "AnimatedSprite2D/Mouth"),
        "STRAIGHT": (SHOT, "AnimatedSprite2D"), "SCRAP": (SHOT, "Sprite2D"),
        "WALL": (WALL, "ColorRect/Sprite2D"), "FLASH": (FLASH, "."),
    }
    transform_rows = []
    for name, (scene, path) in transforms.items():
        *values, flip = drawing_transform(node(scene, path))
        pose = ", ".join(map(cpp_float, values))
        transform_rows.append(f"constexpr TrainBossPose TRB_{name}_POSE = {{ {pose}, {str(bool(flip)).lower()} }};")
    track_rows = wall_tracks()
    geometry = encounter_data()
    death = shared_death_data()
    write_atlas(atlas, tex3ds, "boss_train")
    names = "\n".join(f"\tTRB_{name}," for name, *_ in clips)
    poses = "\n".join(transform_rows)
    header = f"""// Generated by tools/make_train_boss_assets.py.
#pragma once

#include "../source/dialog.h"

enum TrainBossClip
{{
{names}
}};

struct TrainBossRect {{ int x, y, w, h; }};
struct TrainBossStep {{ int rect, ticks, centerX2, centerY2; }};
struct TrainBossAnim {{ int start, count, loop; }};
struct TrainBossPose {{ float x, y, offsetX, offsetY, scale; bool flip; }};
struct TrainWallStep {{ float bodyX, bodyY, hurtX, hurtY, clipX, clipY, clipW, clipH; bool particles; }};
constexpr int TRB_TICK_UNITS = {TICK_UNITS};
{ids}
{poses}
{geometry}
{death}

constexpr TrainBossRect trainBossRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr TrainBossStep trainBossSteps[] = {{
{table_rows(frames)}
}};
constexpr TrainBossAnim trainBossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};
// Default samples followed by the RESET pose.
constexpr TrainWallStep trainWallSteps[] = {{
{table_rows(track_rows)}
}};
constexpr DialogLine trainBossDialog[] = {{
{dialogue_rows()}
}};
"""
    (ROOT / "generated/train_boss_data.h").write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
