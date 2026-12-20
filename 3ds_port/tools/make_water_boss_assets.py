"""Export Hydrolotl's encounter and verify the original world-space anchors."""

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
from make_train_boss_assets import add_image, drawing_transform, scene_blocks, sprite_animation_specs

DIRECTORY = "scenes/Enemies/Water_Boss/"
BODY = DIRECTORY + "water_boss.tscn"
DEATH_FX = "scenes/FX/boss_death_fx.tscn"
SHOT = DIRECTORY + "water_boss_shot.tscn"
STANDING_SHOT = DIRECTORY + "water_boss_standing_shot.tscn"
ROCKS = "scenes/FX/stomp_rocks.tscn"
LEVEL = "scenes/Levels/water_level.tscn"
TICK_UNITS = 10_000
SPRITES = {
    BODY: {
        "AnimatedSprite2D": {
            "dash": "DASH", "dying": "DYING", "dyingSaber": "DYING_SABER",
            "endDash": "END_DASH", "hover": "HOVER", "hoverAttack": "HOVER_ATTACK",
            "idle": "IDLE", "intro": "INTRO", "preDash": "PRE_DASH", "slam": "SLAM",
            "standingShot": "STANDING_SHOT", "startSlam": "START_SLAM", "stomp": "STOMP",
        },
        "AnimatedSprite2D/slamFX": {"default": "SLAM_FX"},
        "AnimatedSprite2D/Mouth": {"default": "MOUTH"},
        "BossDeathFx": {"default": "DEATH_FX"},
    },
    DIRECTORY + "big_bubbles.tscn": {"AnimatedSprite2D": {"default": "BUBBLE"}},
    SHOT: {"AnimatedSprite2D": {"default": "SHOT", "hitWall": "SHOT_HIT"}},
    DIRECTORY + "water_boss_shot_flash.tscn": {".": {"default": "SLAM_FLASH"}},
    STANDING_SHOT: {"AnimatedSprite2D": {"default": "BOLT", "hit": "BOLT_HIT"}},
    "scenes/FX/boss_shot_flash.tscn": {".": {"default": "SHOT_FLASH"}},
}


def cpp_values(values):
    return ", ".join(map(cpp_float, values))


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
                # The instance retains the offset from its base scene.
                sprite = godot.parse(SOURCE / DEATH_FX)[2]["."]
            else:
                wanted[scene].update(clips)
            *transform, flip = drawing_transform(sprite)
            values = f"{cpp_values(transform)}, {str(flip).lower()}"
            poses += [f"constexpr WaterBossPose WB_{clip}_POSE = {{ {values} }};" for clip in names.values()]
        assert specs.keys() == wanted[scene].keys() | (death.keys() if scene == BODY else set()), scene
        assert not any("margin =" in block for key, block in scene_blocks(scene).items()
                       if key.startswith('sub_resource type="AtlasTexture"')), scene

    frames, clips = pack_animations(atlas, wanted, trim=True, ticks_per_second=60 * TICK_UNITS)
    # Audit the oversized radial cels separately. boss_death supplies the in-game effect.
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
            assert actual_loop == loop
            assert [tick for _, tick, _, _ in steps] == [
                max(1, round(duration * 60 * TICK_UNITS / fps)) for duration in durations
            ], (scene, name)
            print(f"  {name}: {len(steps)} frames, {fps:g} fps, loop={loop}")
    return frames, clips, "\n".join(poses)


def slam_particles(atlas, frames, clips):
    exts, _, nodes = godot.parse(SOURCE / LEVEL)
    resources = scene_blocks(LEVEL)

    def properties(resource_type, reference):
        key = re.fullmatch(r'SubResource\("([^"]+)"\)', reference)[1]
        block = resources[f'sub_resource type="{resource_type}" id="{key}"']
        return dict(line.split(" = ", 1) for line in block.splitlines() if " = " in line)

    textures = []
    emitters = []
    for name in ("SlamParticlesFloor", "SlamParticlesWall", "SlamParticlesWall2"):
        node = nodes[f"Landscape/{name}"]
        textures.append(properties("AnimatedTexture", node.props["texture"]))
        material = properties("ParticleProcessMaterial", node.props["process_material"])
        assert material["emission_shape"] == "3", name
        half_w, half_h, _ = map(float, re.fullmatch(r'Vector3\(([^)]+)\)', material["emission_box_extents"])[1].split(", "))
        gravity_x, gravity_y, _ = map(float, re.fullmatch(r'Vector3\(([^)]+)\)', material["gravity"])[1].split(", "))
        assert gravity_x == 0.0, name
        lifetime = float(node.props.get("lifetime", 1.0))
        amount = int(node.props.get("amount", 8))
        emitters.append((*godot.world_pos(node, nodes), half_w, half_h, gravity_y, lifetime, amount))

    texture = textures[0]
    assert all(other == texture for other in textures), "The slam emitters need one shared animation"
    assert texture.get("one_shot", "false") == "false"
    rate = float(texture["speed_scale"])
    start = len(frames)
    for i in range(int(texture["frames"])):
        asset = re.fullmatch(r'ExtResource\("([^"]+)"\)', texture[f"frame_{i}/texture"])[1]
        duration = float(texture.get(f"frame_{i}/duration", 1.0))
        rect = add_image(atlas, SOURCE / exts[asset][1].removeprefix("res://"))
        frames.append((rect, round(60 * TICK_UNITS * duration / rate), 0, 0))
    clips.append(("SLAM_PARTICLE", start, len(frames) - start, 1))

    seconds = float(nodes["bossSlamTimer"].props["wait_time"])
    total_ticks = round(60 * (seconds + max(e[-2] for e in emitters)))
    rows = table_rows((*map(cpp_float, e[:-1]), e[-1]) for e in emitters)
    print(f"  SLAM_PARTICLE: {len(frames) - start} cels at {rate:g} fps, three emitters for {seconds:g}s")
    return f"""struct WaterBossSlamEmitter {{ float x, y, halfW, halfH, gravity, lifetime; int amount; }};
constexpr float WB_SLAM_EMISSION_SECONDS = {cpp_float(seconds)};
constexpr int WB_SLAM_PARTICLE_TOTAL_TICKS = {total_ticks};
constexpr WaterBossSlamEmitter waterBossSlamEmitters[] = {{
{rows}
}};"""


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
    return *godot.world_pos(node, nodes), radius * sx, half_h * sy


def arena_floor():
    data = (ROOT / "romfs/water_stage.bin").read_bytes()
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

    def first_row(x, y, half_width):
        rows = {next(row for row in range(math.floor(y), math.floor(y) + 32) if solid(col, row))
                for col in range(math.floor(x - half_width), math.ceil(x + half_width))}
        assert len(rows) == 1, (x, y, rows)
        return rows.pop()

    return first_row


def geometry(atlas, frames, clips):
    level = (SOURCE / "scripts/Levels/water_level.gd").read_text(encoding="utf-8")
    spawn = re.search(r'Enemies.spawn_boss\(Vector2\((-?\d+), (-?\d+)\), "waterboss"', level)
    x, y = map(int, spawn.groups())
    assert (x, y) == (-7312, 1213)
    boss_scene = level.split("func _boss_scene():", 1)[1].split("\nfunc ", 1)[0]
    threshold, = set(map(float, re.findall(r'player.position.y > ([\d.]+)', boss_scene)))
    _, _, half_width, _ = shape(BODY, "CollisionShape2D")
    first_row = arena_floor()
    rows = {dy: first_row(x, y + dy, half_width) for dy in (112, 0, -112, -224)}
    assert all(first_row(x + 194, y + dy, half_width) == floor == y + dy + 5
               for dy, floor in rows.items()), rows
    floor = first_row(x + 95, y + 112, half_width)
    assert floor == 1330
    sprite = godot.parse(SOURCE / BODY)[2]["AnimatedSprite2D"]
    _, sy, _, oy, scale, _ = drawing_transform(sprite)
    for name, start, count, _ in clips:
        if name in ("IDLE", "INTRO", "SLAM"):
            feet = {sy + scale * (oy + (cy + atlas.images[rect].height) / 2)
                    for rect, _, _, cy in frames[start:start + count]}
            assert feet == {2.0}, (name, feet)
    print(f"  Spawn ({x}, {y}), platform y={rows[0]}, floor y={floor}, visible feet y={y + 2}")
    scalars = {"SPAWN_X": x, "SPAWN_Y": y, "ENTRY_Y": threshold, "FLOOR_Y": floor, "FEET_Y": 2,
               "PLATFORM_TOP_OFFSET": rows[0] - y}
    output = [f"constexpr float WB_{name} = {cpp_float(value)};" for name, value in scalars.items()]
    for name, scene, path in (
        ("HURT", BODY, "Damage/CollisionShape2D"), ("SHOT_BODY", SHOT, "CollisionShape2D"),
        ("SHOT_HURT", SHOT, "Damage/CollisionShape2D"),
        ("BOLT_HURT", STANDING_SHOT, "Damage/CollisionShape2D"), ("ROCK_HURT", ROCKS, "Damage/CollisionShape2D"),
    ):
        output.append(f"constexpr WaterBossBox WB_{name} = {{ {cpp_values(shape(scene, path))} }};")
    return "\n".join(output)


def dialogue():
    blocks = dict(sections((SOURCE / "scripts/Cutscenes/Dialogs/Water_Level/boss.tres").read_text(encoding="utf-8")))
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        english = {row[0]: row[1] for row in csv.reader(source) if len(row) > 1}
    lines = []
    for key in re.findall(r'SubResource\("([^"]+)"\)', blocks["resource"]):
        block = blocks[f'sub_resource type="Resource" id="{key}"']
        speaker = re.search(r'^speaker = "([^"]+)"', block, re.M)[1]
        line = re.search(r'^text = "([^"]+)"', block, re.M)[1]
        lines.append(({"hydro": "DLG_HYDRO", "x": "DLG_X"}[speaker], json.dumps(english[line])))
    return table_rows(lines)


def dialogue_timing():
    _, _, level = godot.parse(SOURCE / LEVEL)
    _, _, warning = godot.parse(SOURCE / "scenes/Menu/warning_label.tscn")
    warning_delay = float(warning["startDialogTimer"].props["wait_time"])
    stage_delay = float(level["WarningLabel"].props["dialog_delay"])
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
    print(f"  Dialogue: {delay} ticks after spawn, opening {begin}–{end}, first line at {line_tick}")
    return f"""constexpr int WB_DIALOG_DELAY_TICKS = {delay};
constexpr DialogOpening WB_DIALOG_OPENING = {{ {begin}, {end}, {line_tick}, {offset} }};"""


def write_atlas(atlas):
    for width, height in ((256, 256), (256, 512), (512, 256), (512, 512), (1024, 512), (1024, 1024)):
        try:
            atlas.layout(bounds=(width - 1, height - 1))
            break
        except ValueError:
            continue
    else:
        raise ValueError("Hydrolotl's sprites exceed 1024x1024")
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    output = ROOT / "romfs/boss_water.t3x"
    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        png = Path(temp) / "boss_water.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"boss_water: {width}x{height}, {width * height * 2 // 1024} KiB, {output.stat().st_size} bytes on disk")


def main():
    atlas = BossAtlas(1024, 1024)
    frames, clips, poses = animations(atlas)
    arena = geometry(atlas, frames, clips)
    slam = slam_particles(atlas, frames, clips)
    timing = dialogue_timing()
    sprites = SOURCE / "assets/sprites"
    bars = sprites / "Menus/HealthBars"
    art = [
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
        ("ROCK_CHIP", sprites / "Objects/BreakingUnderwaterEarth/earthParticle.png", None),
        *((f"ROCK{i}", sprites / f"Enemies/water_boss/rocksBrokenPart{i}.png", None) for i in range(1, 5)),
    ]
    ids = "\n".join(f"constexpr int WB_{name}_RECT = {add_image(atlas, path, crop)};" for name, path, crop in art)
    names = "\n".join(f"    WB_{name}," for name, *_ in clips)
    write_atlas(atlas)
    header = f"""// Generated by tools/make_water_boss_assets.py.
#pragma once

#include "../source/dialog.h"

enum WaterBossClip
{{
{names}
}};

struct WaterBossRect {{ int x, y, w, h; }};
struct WaterBossStep {{ int rect, ticks, centerX2, centerY2; }};
struct WaterBossAnim {{ int start, count, loop; }};
struct WaterBossPose {{ float x, y, offsetX, offsetY, scale; bool flip; }};
struct WaterBossBox {{ float x, y, halfW, halfH; }};
constexpr int WB_TICK_UNITS = {TICK_UNITS};
{ids}
{poses}
{arena}
{slam}
{timing}

constexpr WaterBossRect waterBossRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr WaterBossStep waterBossSteps[] = {{
{table_rows(frames)}
}};
constexpr WaterBossAnim waterBossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};
constexpr DialogLine waterBossDialog[] = {{
{dialogue()}
}};
"""
    (ROOT / "generated/water_boss_data.h").write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
