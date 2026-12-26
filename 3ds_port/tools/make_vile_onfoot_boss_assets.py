"""Export Vile on-foot boss (Sigma 3 final boss) sprites, curves, projectiles, and dialogue."""

import csv
import re
import subprocess
from copy import copy
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

import audit_godot_stage as godot
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image, scene_blocks, sprite_animation_specs
from sprite_lighting import bake_sprite_frames, scene_light

BODY = "scenes/Enemies/Vile_Boss/vile_boss.tscn"
AIMED_SHOT = "scenes/Enemies/Vile_Boss/vile_boss_aimed_shot.tscn"
FIRE_SHOT = "scenes/Enemies/Vile_Boss/vile_boss_fire_shot.tscn"
FIRE_TRAIL = "scenes/Enemies/Vile_Boss/fire_trail.tscn"
ENEMY_SHOT = "scenes/FX/vile_enemy_shot.tscn"
SHOT_FLASH = "scenes/Enemies/Space_Boss/space_boss_shot_flash.tscn"
DIALOG_TRES = "scripts/Cutscenes/Dialogs/Sigma3_Level/sigma3_vile.tres"
TRANSLATIONS_CSV = "translations/translations.csv"
TICK_UNITS = 10_000
AMBIENT = 0.4  # Sigma 3 AmbientLight and stage_select.gd entry ambient level.
FLASH_COLOR = (0.88, 0.723, 1.0, 1.0)

SPRITES = {
    BODY: {
        "AnimatedSprite2D": {
            "dash": "DASH",
            "dying": "DYING",
            "dyingSaber": "DYING_SABER",
            "endDash": "END_DASH",
            "idle": "IDLE",
            "jump": "JUMP",
            "jumpAimedShot": "JUMP_AIMED_SHOT",
            "landing": "LANDING",
            "legShot": "LEG_SHOT",
            "shootHigh": "SHOOT_HIGH",
            "shootLow": "SHOOT_LOW",
            "startDash": "START_DASH",
            "startJump": "START_JUMP",
        },
    },
    AIMED_SHOT: {
        "Shot": {
            "shot": "AIMED_SHOT",
            "startShot": "AIMED_START_SHOT",
        },
    },
    FIRE_SHOT: {
        "ShotBall": {
            "default": "FIRE_BALL",
        },
        "FireWall": {
            "loop": "FIRE_WALL_LOOP",
            "start": "FIRE_WALL_START",
        },
    },
    FIRE_TRAIL: {
        ".": {
            "default": "FIRE_TRAIL",
        },
    },
    ENEMY_SHOT: {
        "AnimatedSprite2D": {
            "default": "SHOT",
        },
    },
    SHOT_FLASH: {
        ".": {
            "default": "SHOT_FLASH",
        },
    },
}

BODY_CLIP_MAP = {
    "dash": "VOF_DASH",
    "dying": "VOF_DYING",
    "dyingSaber": "VOF_DYING_SABER",
    "endDash": "VOF_END_DASH",
    "idle": "VOF_IDLE",
    "jump": "VOF_JUMP",
    "jumpAimedShot": "VOF_JUMP_AIMED_SHOT",
    "landing": "VOF_LANDING",
    "legShot": "VOF_LEG_SHOT",
    "shootHigh": "VOF_SHOOT_HIGH",
    "shootLow": "VOF_SHOOT_LOW",
    "startDash": "VOF_START_DASH",
    "startJump": "VOF_START_JUMP",
}

FIRE_WALL_CLIP_MAP = {
    "loop": "VOF_FIRE_WALL_LOOP",
    "start": "VOF_FIRE_WALL_START",
}

ACTION_ANIMS = (
    ("ACT_INTRO", "intro"),
    ("ACT_DASH_LEFT", "dashLeft"),
    ("ACT_DASH_RIGHT", "dashRight"),
    ("ACT_JUMP_LEFT", "jumpLeft"),
    ("ACT_JUMP_RIGHT", "jumpRight"),
    ("ACT_JUMP_SHOT_LEFT", "jumpShotLeft"),
    ("ACT_JUMP_SHOT_RIGHT", "jumpShotRight"),
    ("ACT_SHOOT_LEFT", "shootLeft"),
    ("ACT_SHOOT_RIGHT", "shootRight"),
    ("ACT_JUMP_AIMED_SHOT_LEFT", "jumpAimedShotLeft"),
    ("ACT_JUMP_AIMED_SHOT_RIGHT", "jumpAimedShotRight"),
)

ACTION_METHOD_IDS = {
    "_play_dash_sfx": 0,
    "_reset_action_to_idle": 1,
    "_shake_platform": 2,
    "_intro_landed": 3,
    "_create_aimed_shot": 4,
    "_play_current_animation": 5,
    "_leg_shot_anim": 6,
    "_create_low_shot": 7,
    "_create_high_shot": 8,
}

FIRE_METHOD_IDS = {
    "_shake": 0,
    "_play_loop": 1,
    "_create_fire_trail": 2,
    "_end_shot": 3,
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
    lighting = {}
    for scene, sprites in SPRITES.items():
        exts, _, nodes = godot.parse(SOURCE / scene)
        specs = sprite_animation_specs(scene)
        wanted[scene] = {}
        for path, names in sprites.items():
            sprite = nodes[path]
            resource = re.fullmatch(r'SubResource\("([^"]+)"\)', sprite.props["sprite_frames"])[1]
            assert {name for key, name in specs if key == resource} == names.keys(), (scene, path)
            wanted[scene].update({(resource, name): f"VOF_{clip}" for name, clip in names.items()})
            for name in names:
                lighting[scene, (resource, name)] = (exts, nodes, path)
            *transform, flip = sprite_pose(sprite)
            values = f"{cpp_values(transform)}, {str(flip).lower()}"
            poses += [f"constexpr VileOnFootPose VOF_{clip}_POSE = {{ {values} }};" for clip in names.values()]

    frames, clips = pack_animations(atlas, wanted, trim=True, ticks_per_second=60 * TICK_UNITS)

    def bake(scene, key, frame_index, frame):
        exts, nodes, path = lighting[scene, key]
        light_path = "SelfLight" if path == "." or scene == ENEMY_SHOT else f"{path}/SelfLight"
        energy_offset = 0.0 if scene in (BODY, ENEMY_SHOT) else AMBIENT
        if scene == ENEMY_SHOT:
            # vile_enemy_shot.gd overrides the light on each displayed frame.
            light = copy(nodes[light_path])
            light.props = {**light.props, "energy": "2.5" if frame_index == 0 else "1.0",
                           "texture_scale": "1.2" if frame_index == 0 else "0.8"}
            nodes = {**nodes, light_path: light}
        light = scene_light(SOURCE, exts, nodes, light_path, energy_offset=energy_offset)
        modulate = FLASH_COLOR if scene == SHOT_FLASH else None
        return next(bake_sprite_frames([frame], nodes, path, [light], ambient_energy=AMBIENT,
                                       modulate=modulate))

    lit_frames, _ = pack_animations(atlas, wanted, trim=True, ticks_per_second=60 * TICK_UNITS, transform=bake)
    assert [step[1:] for step in frames] == [step[1:] for step in lit_frames]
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
    return frames, clips, "\n".join(poses), [rect for rect, *_ in lit_frames]


def export_world_lights():
    lights = []
    for name, scene, path in (
        ("FIRE", FIRE_SHOT, "FireWall/WorldLight"),
        ("AIMED", AIMED_SHOT, "Shot/WorldLight"),
        ("LINEAR", ENEMY_SHOT, "BackLight"),
        ("FLASH", SHOT_FLASH, "WorldLight"),
    ):
        exts, _, nodes = godot.parse(SOURCE / scene)
        node = nodes[path]
        tex = godot.res_path(node.props.get("texture"), exts)
        if tex is None:
            light_scene = godot.res_path(node.instance, exts)
            assert light_scene == "scenes/FX/small_light.tscn"
            exts, _, base = godot.parse(SOURCE / light_scene)
            tex = godot.res_path(base["."].props["texture"], exts)
        # These lights all use the round gradient already exported by Sigma 3.
        assert tex == "assets/sprites/Gradients/roundGradient.png", tex
        scale = float(node.props.get("texture_scale", 1))
        with Image.open(SOURCE / tex) as gradient:
            rx, ry = (n * scale / 2 for n in gradient.size)
        energy = float(node.props.get("energy", 1)) + AMBIENT
        r, g, b, a = map(float, node.props.get("color", "Color(1, 1, 1, 1)")[6:-1].split(","))
        x, y = godot.vec(node, "position")
        mask = int(node.props.get("range_item_cull_mask", 1))
        lights.append(f"constexpr VileWorldLight VOF_{name}_WORLD_LIGHT = {{ "
                      f"{cpp_values((x, y, rx, ry))}, {{ {cpp_values((r * a * energy, g * a * energy, b * a * energy))} }}, {mask} }};")
    return "struct VileWorldLight { float x, y, rx, ry, rgb[3]; unsigned mask; };\n" + "\n".join(lights)


def parse_tracks(body):
    tracks = []
    for chunk in re.split(r'^tracks/\d+/type = ', body, flags=re.M)[1:]:
        ttype = re.match(r'"([^"]+)"', chunk)[1]
        if re.search(r'^tracks/\d+/enabled = false', chunk, re.M):
            continue
        path = re.search(r'^tracks/\d+/path = NodePath\("([^"]+)"\)', chunk, re.M)[1]
        interp = int(re.search(r'^tracks/\d+/interp = (\d+)', chunk, re.M)[1])
        keys = re.search(r'^tracks/\d+/keys = \{(.*)\}\s*$', chunk, re.M | re.S)[1]
        times_m = re.search(r'"times": PackedFloat32Array\(([^)]*)\)', keys)
        times = [float(t) for t in times_m[1].split(",") if t.strip()] if times_m else []
        tracks.append((ttype, path, interp, times, keys))
    return tracks


def parse_animations(blocks):
    anims = {}
    for key, body in blocks.items():
        if not key.startswith('sub_resource type="Animation" '):
            continue
        rn = re.search(r'^resource_name = "([^"]+)"', body, re.M)
        if not rn:
            continue
        length = float(re.search(r'^length = ([\d.]+)', body, re.M)[1])
        anims[rn[1]] = (length, parse_tracks(body))
    return anims


def parse_vec2s(keys):
    return [(float(x), float(y)) for x, y in re.findall(r'Vector2\((-?[\d.eE+-]+),\s*(-?[\d.eE+-]+)\)', keys)]


def parse_bools(keys):
    m = re.search(r'"values": \[([^\]]+)\]', keys)
    return [1 if v.strip() == "true" else 0 for v in m[1].split(",")]


def parse_ints(keys):
    m = re.search(r'"values": \[([^\]]+)\]', keys)
    return [int(v.strip()) for v in m[1].split(",")]


def parse_names(keys):
    return re.findall(r'&"([^"]+)"', keys)


def parse_methods(keys):
    return re.findall(r'"method": &"([^"]+)"', keys)


def export_action_curves(blocks):
    anims = parse_animations(blocks)
    pos_keys = []
    int_keys = []
    events = []
    defs = []

    def push_pos(pts, interp):
        start = len(pos_keys)
        for t, (x, y) in pts:
            pos_keys.append((t, x, y))
        return start, len(pts), interp

    def push_int(pts):
        start = len(int_keys)
        for t, v in pts:
            int_keys.append((t, v))
        return start, len(pts)

    for const_name, anim_name in ACTION_ANIMS:
        length, tracks = anims[anim_name]
        anim_track = (0, 0)
        flip_track = (0, 0)
        spr_pos = (0, 0, 1)
        dmg_pos = (0, 0, 1)
        frm_track = (0, 0)
        ev_start = len(events)

        for ttype, path, interp, times, keys in tracks:
            if ttype == "value" and path == "AnimatedSprite2D:animation":
                vals = [BODY_CLIP_MAP[n] for n in parse_names(keys)]
                assert len(vals) == len(times), (anim_name, path)
                anim_track = push_int(list(zip(times, vals)))
            elif ttype == "value" and path == "AnimatedSprite2D:flip_h":
                vals = parse_bools(keys)
                assert len(vals) == len(times), (anim_name, path)
                flip_track = push_int(list(zip(times, vals)))
            elif ttype == "value" and path == "AnimatedSprite2D:position":
                vecs = parse_vec2s(keys)
                assert len(vecs) == len(times), (anim_name, path)
                spr_pos = push_pos(list(zip(times, vecs)), interp)
            elif ttype == "value" and path == "Damage/CollisionShape2D:position":
                vecs = parse_vec2s(keys)
                assert len(vecs) == len(times), (anim_name, path)
                dmg_pos = push_pos(list(zip(times, vecs)), interp)
            elif ttype == "value" and path == "AnimatedSprite2D:frame":
                vals = parse_ints(keys)
                assert len(vals) == len(times), (anim_name, path)
                frm_track = push_int(list(zip(times, vals)))
            elif ttype == "method":
                methods = parse_methods(keys)
                assert len(methods) == len(times), (anim_name, methods, times)
                for t, meth in zip(times, methods):
                    events.append((t, ACTION_METHOD_IDS[meth]))

        defs.append((const_name, length, anim_track, flip_track, spr_pos, dmg_pos, frm_track,
                     ev_start, len(events) - ev_start))

    enum_rows = "\n".join(f"    VOF_{name}," for name, *_ in defs)
    pos_rows = "\n".join(f"    {{ {cpp_float(t)}, {cpp_float(x)}, {cpp_float(y)} }}," for t, x, y in pos_keys)
    int_rows = "\n".join(f"    {{ {cpp_float(t)}, {v} }}," for t, v in int_keys)
    ev_rows = "\n".join(f"    {{ {cpp_float(t)}, {m} }}," for t, m in events)
    def_rows = "\n".join(
        f"    {{ {cpp_float(ln)}, {{ {a[0]}, {a[1]} }}, {{ {fl[0]}, {fl[1]} }}, "
        f"{{ {sp[0]}, {sp[1]}, {sp[2]} }}, {{ {dp[0]}, {dp[1]}, {dp[2]} }}, "
        f"{{ {fr[0]}, {fr[1]} }}, {es}, {ec} }},"
        for _, ln, a, fl, sp, dp, fr, es, ec in defs
    )

    return f"""enum VileOnFootActionAnim
{{
{enum_rows}
    VOF_ACTION_ANIM_COUNT
}};
enum VileOnFootEventKind
{{
    VOF_EV_DASH_SFX = 0,
    VOF_EV_RESET_IDLE = 1,
    VOF_EV_SHAKE_PLATFORM = 2,
    VOF_EV_INTRO_LANDED = 3,
    VOF_EV_AIMED_SHOT = 4,
    VOF_EV_PLAY_CURRENT_ANIM = 5,
    VOF_EV_LEG_SHOT_ANIM = 6,
    VOF_EV_LOW_SHOT = 7,
    VOF_EV_HIGH_SHOT = 8,
}};
struct VileOnFootVecKey {{ float time, x, y; }};
struct VileOnFootVecTrack {{ int start, count, interp; }};
struct VileOnFootIntKey {{ float time; int value; }};
struct VileOnFootIntTrack {{ int start, count; }};
struct VileOnFootEvent {{ float time; int kind; }};
struct VileOnFootActionDef
{{
    float length;
    VileOnFootIntTrack anim, flip;
    VileOnFootVecTrack spritePos, damagePos;
    VileOnFootIntTrack frame;
    int eventStart, eventCount;
}};

constexpr VileOnFootVecKey vileOnFootActionVecKeys[] = {{
{pos_rows}
}};
constexpr VileOnFootIntKey vileOnFootActionIntKeys[] = {{
{int_rows}
}};
constexpr VileOnFootEvent vileOnFootActionEvents[] = {{
{ev_rows}
}};
constexpr VileOnFootActionDef vileOnFootActionDefs[] = {{
{def_rows}
}};"""


def export_fire_curves(blocks):
    anims = parse_animations(blocks)
    vec_keys = []
    int_keys = []
    events = []
    defs = []

    def push_vec(pts, interp):
        start = len(vec_keys)
        for t, (x, y) in pts:
            vec_keys.append((t, x, y))
        return start, len(pts), interp

    def push_int(pts):
        start = len(int_keys)
        for t, v in pts:
            int_keys.append((t, v))
        return start, len(pts)

    for side_idx, anim_name in enumerate(("left", "right")):
        length, tracks = anims[anim_name]
        ball_pos = (0, 0, 1)
        ball_vis = (0, 0)
        wall_pos = (0, 0, 1)
        wall_vis = (0, 0)
        wall_anim = (0, 0)
        wall_frame = (0, 0)
        dmg_dis = (0, 0)
        dmg_pos = (0, 0, 1)
        dmg_size = (0, 0, 1)
        wall_flip = 1 if side_idx == 0 else 0
        ev_start = len(events)

        for ttype, path, interp, times, keys in tracks:
            if ttype == "value" and path == "ShotBall:position":
                ball_pos = push_vec(list(zip(times, parse_vec2s(keys))), interp)
            elif ttype == "value" and path == "ShotBall:visible":
                ball_vis = push_int(list(zip(times, parse_bools(keys))))
            elif ttype == "value" and path == "FireWall:position":
                wall_pos = push_vec(list(zip(times, parse_vec2s(keys))), interp)
            elif ttype == "value" and path == "FireWall:visible":
                wall_vis = push_int(list(zip(times, parse_bools(keys))))
            elif ttype == "value" and path == "FireWall:flip_h":
                wall_flip = parse_bools(keys)[0]
            elif ttype == "value" and path == "FireWall:animation":
                vals = [FIRE_WALL_CLIP_MAP[n] for n in parse_names(keys)]
                wall_anim = push_int(list(zip(times, vals)))
            elif ttype == "value" and path == "FireWall:frame":
                wall_frame = push_int(list(zip(times, parse_ints(keys))))
            elif ttype == "value" and path == "FireWall/Damage/CollisionShape2D:disabled":
                dmg_dis = push_int(list(zip(times, parse_bools(keys))))
            elif ttype == "value" and path == "FireWall/Damage/CollisionShape2D:position":
                dmg_pos = push_vec(list(zip(times, parse_vec2s(keys))), interp)
            elif ttype == "value" and path == "FireWall/Damage/CollisionShape2D:shape:size":
                dmg_size = push_vec(list(zip(times, parse_vec2s(keys))), interp)
            elif ttype == "method":
                methods = parse_methods(keys)
                assert len(methods) == len(times), (anim_name, methods, times)
                for t, meth in zip(times, methods):
                    events.append((t, FIRE_METHOD_IDS[meth]))

        defs.append((length, wall_flip, ball_pos, ball_vis, wall_pos, wall_vis,
                     wall_anim, wall_frame, dmg_dis, dmg_pos, dmg_size, ev_start, len(events) - ev_start))

    vec_rows = "\n".join(f"    {{ {cpp_float(t)}, {cpp_float(x)}, {cpp_float(y)} }}," for t, x, y in vec_keys)
    int_rows = "\n".join(f"    {{ {cpp_float(t)}, {v} }}," for t, v in int_keys)
    ev_rows = "\n".join(f"    {{ {cpp_float(t)}, {m} }}," for t, m in events)
    def_rows = "\n".join(
        f"    {{ {cpp_float(ln)}, {str(bool(wf)).lower()}, "
        f"{{ {bp[0]}, {bp[1]}, {bp[2]} }}, {{ {bv[0]}, {bv[1]} }}, "
        f"{{ {wp[0]}, {wp[1]}, {wp[2]} }}, {{ {wv[0]}, {wv[1]} }}, "
        f"{{ {wa[0]}, {wa[1]} }}, {{ {wfr[0]}, {wfr[1]} }}, "
        f"{{ {dd[0]}, {dd[1]} }}, {{ {dp[0]}, {dp[1]}, {dp[2]} }}, {{ {ds[0]}, {ds[1]}, {ds[2]} }}, "
        f"{es}, {ec} }},"
        for ln, wf, bp, bv, wp, wv, wa, wfr, dd, dp, ds, es, ec in defs
    )

    return f"""enum VileFireEventKind
{{
    VOF_FIRE_EV_SHAKE = 0,
    VOF_FIRE_EV_PLAY_LOOP = 1,
    VOF_FIRE_EV_CREATE_TRAIL = 2,
    VOF_FIRE_EV_END_SHOT = 3,
}};
struct VileFireAnimDef
{{
    float length;
    bool wallFlip;
    VileOnFootVecTrack ballPos;
    VileOnFootIntTrack ballVisible;
    VileOnFootVecTrack wallPos;
    VileOnFootIntTrack wallVisible;
    VileOnFootIntTrack wallAnim;
    VileOnFootIntTrack wallFrame;
    VileOnFootIntTrack dmgDisabled;
    VileOnFootVecTrack dmgPos;
    VileOnFootVecTrack dmgSize;
    int eventStart, eventCount;
}};

constexpr VileOnFootVecKey vileFireVecKeys[] = {{
{vec_rows}
}};
constexpr VileOnFootIntKey vileFireIntKeys[] = {{
{int_rows}
}};
constexpr VileOnFootEvent vileFireEvents[] = {{
{ev_rows}
}};
constexpr VileFireAnimDef vileFireAnimDefs[2] = {{
{def_rows}
}};"""


def export_dialog():
    tres = (SOURCE / DIALOG_TRES).read_text(encoding="utf-8")
    entries = re.findall(r'speaker = "([^"]+)"\s+text = "([^"]+)"', tres)
    assert len(entries) == 5, entries

    english = {}
    with (SOURCE / TRANSLATIONS_CSV).open("r", encoding="utf-8", newline="") as fh:
        for row in csv.reader(fh):
            if len(row) >= 2:
                english[row[0]] = row[1]

    speaker_map = {"vile": "DLG_VILE", "x": "DLG_X"}
    lines = []
    for sp, key in entries:
        text = english[key].replace("\\", "\\\\").replace('"', '\\"')
        lines.append(f'    {{ {speaker_map[sp]}, "{text}" }},')
    return "\n".join(lines)


def write_atlas(atlas):
    for width, height in ((256, 256), (512, 256), (256, 512), (512, 512)):
        try:
            atlas.layout(bounds=(width - 1, height - 1))
            break
        except ValueError:
            continue
    else:
        raise ValueError("Vile on-foot boss sprites exceed 512x512")
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    output = ROOT / "romfs/boss_vile_onfoot.t3x"
    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        png = Path(temp) / "boss_vile_onfoot.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"boss_vile_onfoot: {width}x{height} RGBA5551, {width * height * 2 // 1024} KiB RAM, "
          f"{output.stat().st_size} bytes on disk, {len(atlas.rects)} rects")


def main():
    atlas = BossAtlas(512, 512)
    body_blocks = scene_blocks(BODY)
    fire_blocks = scene_blocks(FIRE_SHOT)

    frames, clips, poses, lit_rects = export_animations(atlas)
    action_curves = export_action_curves(body_blocks)
    fire_curves = export_fire_curves(fire_blocks)
    dialog_rows = export_dialog()

    bars = SOURCE / "assets/sprites/Menus/HealthBars"
    art = [
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
    ]
    ids = "\n".join(f"constexpr int VOF_{name}_RECT = {add_image(atlas, path, crop)};" for name, path, crop in art)
    names = "\n".join(f"    {name}," for name, *_ in clips)
    write_atlas(atlas)

    level = (SOURCE / "scripts/Levels/sigma3_level.gd").read_text(encoding="utf-8")
    spawn = re.search(r'Enemies\.spawn_boss\(Vector2\((-?\d+), (-?\d+)\), "vileboss"', level)
    sx, sy = map(int, spawn.groups())
    assert (sx, sy) == (7983, -154), (sx, sy)

    header = f"""// Generated by tools/make_vile_onfoot_boss_assets.py.
#pragma once

#include "../source/dialog.h"

enum VileOnFootClip
{{
{names}
}};

struct VileOnFootRect {{ int x, y, w, h; }};
struct VileOnFootStep {{ int rect, ticks, centerX2, centerY2; }};
struct VileOnFootAnim {{ int start, count, loop; }};
struct VileOnFootPose {{ float x, y, offsetX, offsetY, scale; bool flip; }};
constexpr int VOF_TICK_UNITS = {TICK_UNITS};
constexpr float VOF_SPAWN_X = {cpp_float(sx)};
constexpr float VOF_SPAWN_Y = {cpp_float(sy)};
{ids}
{poses}
{export_world_lights()}
{action_curves}
{fire_curves}

constexpr DialogLine sigma3VileDialog[] = {{
{dialog_rows}
}};

constexpr VileOnFootRect vileOnFootRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr VileOnFootStep vileOnFootSteps[] = {{
{table_rows(frames)}
}};
constexpr int vileOnFootLitRects[] = {{ {", ".join(map(str, lit_rects))} }};
constexpr VileOnFootAnim vileOnFootAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};
"""
    (ROOT / "generated/vile_onfoot_boss_data.h").write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
