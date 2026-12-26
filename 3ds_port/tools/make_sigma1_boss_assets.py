"""Export Sigma Boss 1 (Fortress 1 Piston/Eye boss) art, animation curves, and arena anchors."""

import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

import audit_godot_stage as godot
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image, scene_blocks, sprite_animation_specs

BODY = "scenes/Enemies/sigma_boss1.tscn"
BABY = "scenes/Enemies/sigma_boss1_baby.tscn"
KILLER_SHOT = "scenes/FX/killer_shot.tscn"
AIMED_SHOT = "scenes/Enemies/Sigma/sigma_boss_aimed_shot.tscn"
DEATH_FX = "scenes/FX/boss_death_fx.tscn"
TICK_UNITS = 10_000

SPRITES = {
    BODY: {
        "AnimatedSprite2D": {
            "close": "EYE_CLOSE",
            "dying": "EYE_DYING",
            "dyingSaber": "EYE_DYING_SABER",
            "idle": "EYE_IDLE",
            "open": "EYE_OPEN",
            "shoot": "EYE_SHOOT",
        },
        "AnimatedSprite2D/Jet": {
            "down": "JET_DOWN",
            "startUp": "JET_START_UP",
            "up": "JET_UP",
        },
        "Pistons/PistonBottom1/LightsB1": {
            "crush": "LIGHT_CRUSH",
            "default": "LIGHT_IDLE",
        },
        "Pistons/PistonBottom6/Sprite2D/GunLeft": {
            "shoot": "GUN_SHOOT",
        },
    },
    BABY: {
        "AnimatedSprite2D": {
            "land": "BABY_LAND",
            "moving": "BABY_MOVING",
            "phase": "BABY_PHASE",
        },
    },
    KILLER_SHOT: {
        "AnimatedSprite2D": {
            "default": "KILLER_SHOT",
            "hit": "KILLER_SHOT_HIT",
        },
    },
    AIMED_SHOT: {
        "Shot": {
            "shot": "AIMED_SHOT",
        },
    },
}

PISTON_ANIMS = (
    ("PISTON_INTRO", "PistonIntro"),
    ("PISTON_IDLE", "PistonIdle"),
    ("PISTON_RESET", "PistonReset"),
    ("PISTON_ATTACK1", "PistonAttack1"),
    ("PISTON_ATTACK2", "PistonAttack2"),
    ("PISTON_ATTACK3", "PistonAttack3"),
    ("PISTON_ATTACK4", "PistonAttack4"),
    ("PISTON_ATTACK5", "PistonAttack5"),
    ("PISTON_ATTACK6", "PistonAttack6"),
    ("PISTON_ATTACK7", "PistonAttack7"),
    ("PISTON_STAIRS", "stairs"),
)

EYE_ANIMS = (
    ("EYE_TRACK_UP_DOWN", "upAndDown"),
    ("EYE_TRACK_ATTACK", "eyeAttack"),
    ("EYE_TRACK_STAIRS", "stairsAttack"),
)

PISTON_PATHS = (
    *(f"Pistons/PistonBottom{i}" for i in range(1, 7)),
    *(f"Pistons/PistonTop{i}" for i in range(1, 7)),
)
LIGHT_PATHS = (
    *(f"Pistons/PistonBottom{i}/LightsB{i}" for i in range(1, 7)),
    *(f"Pistons/PistonTop{i}/LightsT{i}" for i in range(1, 7)),
)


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
            wanted[scene].update({(resource, name): f"S1B_{clip}" for name, clip in names.items()})
            *transform, flip = sprite_pose(sprite)
            values = f"{cpp_values(transform)}, {str(flip).lower()}"
            poses += [f"constexpr Sigma1BossPose S1B_{clip}_POSE = {{ {values} }};" for clip in names.values()]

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


def export_curves():
    blocks = scene_blocks(BODY)
    anims_by_name = {}
    for key, body in blocks.items():
        if not key.startswith('sub_resource type="Animation" '):
            continue
        rn = re.search(r'^resource_name = "([^"]+)"', body, re.M)
        if not rn:
            continue
        length = float(re.search(r'^length = ([\d.]+)', body, re.M)[1])
        loop_m = re.search(r'^loop_mode = (\d+)', body, re.M)
        loop_mode = int(loop_m[1]) if loop_m else 0
        anims_by_name[rn[1]] = (length, loop_mode, parse_tracks(body))

    # Piston tracks: each animation has 12 position tracks (6 bottom + 6 top), 12 light tracks, and sfx events.
    piston_keys = []
    piston_tracks = []  # 12 per anim: (start, count, interp)
    light_tracks = []   # 12 per anim: (crushStart, crushEnd) in seconds, -1 if unused
    sfx_events = []
    piston_anim_defs = []

    for const_name, anim_name in PISTON_ANIMS:
        length, loop_mode, tracks = anims_by_name[anim_name]
        pos_map = {}
        light_map = {}
        ev_start = len(sfx_events)
        for ttype, path, interp, times, keys in tracks:
            if ttype == "value" and path.endswith(":position"):
                node = path[:-len(":position")]
                vecs = [(float(x), float(y)) for x, y in re.findall(r'Vector2\((-?[\d.eE+-]+),\s*(-?[\d.eE+-]+)\)', keys)]
                assert len(vecs) == len(times), (anim_name, path)
                pos_map[node] = (interp, list(zip(times, vecs)))
            elif ttype == "value" and path.endswith(":animation"):
                node = path[:-len(":animation")]
                vals = re.findall(r'&"([^"]+)"', keys)
                t_on = times[vals.index("crush")] if "crush" in vals else -1.0
                t_off = times[vals.index("default")] if "default" in vals else -1.0
                light_map[node] = (t_on, t_off)
            elif ttype == "method":
                methods = re.findall(r'"method": &"([^"]+)"', keys)
                assert len(methods) == len(times), (anim_name, methods, times)
                for t, meth in zip(times, methods):
                    kind = 0 if meth == "_play_bulldozer_sfx" else 1
                    sfx_events.append((t, kind))

        track_base = len(piston_tracks)
        for idx, ppath in enumerate(PISTON_PATHS):
            default_y = -5.0 if idx < 6 else -291.0
            if ppath in pos_map:
                interp, pts = pos_map[ppath]
            else:
                interp, pts = 1, [(0.0, (0.0, default_y))]
            k_start = len(piston_keys)
            for t, (_, y) in pts:
                piston_keys.append((t, y))
            piston_tracks.append((k_start, len(pts), interp))

        light_base = len(light_tracks)
        for lpath in LIGHT_PATHS:
            light_tracks.append(light_map.get(lpath, (-1.0, -1.0)))

        piston_anim_defs.append((const_name, length, loop_mode, track_base, light_base, ev_start, len(sfx_events) - ev_start))

    # Eye tracks: position (x, y), jet visible [t_on, t_off], flip_h [t_on, t_off].
    eye_keys = []
    eye_anim_defs = []
    for const_name, anim_name in EYE_ANIMS:
        length, loop_mode, tracks = anims_by_name[anim_name]
        pos_interp = 1
        pos_pts = []
        jet_on, jet_off = -1.0, -1.0
        flip_on, flip_off = -1.0, -1.0
        open_t, close_t = -1.0, -1.0
        for ttype, path, interp, times, keys in tracks:
            if ttype != "value":
                continue
            if path == "AnimatedSprite2D:position":
                pos_interp = interp
                vecs = [(float(x), float(y)) for x, y in re.findall(r'Vector2\((-?[\d.eE+-]+),\s*(-?[\d.eE+-]+)\)', keys)]
                pos_pts = list(zip(times, vecs))
            elif path == "AnimatedSprite2D/Jet:visible":
                vals = re.findall(r'\b(true|false)\b', keys.split('"values":', 1)[1])
                if "true" in vals:
                    jet_on = times[vals.index("true")]
                    jet_off = times[vals.index("false")] if "false" in vals else length
            elif path == "AnimatedSprite2D:flip_h":
                vals = re.findall(r'\b(true|false)\b', keys.split('"values":', 1)[1])
                if "true" in vals:
                    idx_t = vals.index("true")
                    flip_on = times[idx_t]
                    later = [times[i] for i in range(idx_t + 1, len(vals)) if vals[i] == "false"]
                    flip_off = later[0] if later else length
            elif path == "AnimatedSprite2D:animation":
                vals = re.findall(r'&"([^"]+)"', keys)
                if "open" in vals:
                    open_t = times[vals.index("open")]
                if "close" in vals:
                    close_t = times[vals.index("close")]
        k_start = len(eye_keys)
        for t, (x, y) in pos_pts:
            eye_keys.append((t, x, y))
        eye_anim_defs.append((const_name, length, loop_mode, k_start, len(pos_pts), pos_interp,
                              jet_on, jet_off, flip_on, flip_off, open_t, close_t))

    piston_enum = "\n".join(f"    S1B_{name}," for name, *_ in piston_anim_defs)
    eye_enum = "\n".join(f"    S1B_{name}," for name, *_ in eye_anim_defs)
    piston_key_rows = "\n".join(f"    {{ {cpp_float(t)}, {cpp_float(y)} }}," for t, y in piston_keys)
    piston_track_rows = "\n".join(f"    {{ {s}, {c}, {i} }}," for s, c, i in piston_tracks)
    light_rows = "\n".join(f"    {{ {cpp_float(a)}, {cpp_float(b)} }}," for a, b in light_tracks)
    sfx_rows = "\n".join(f"    {{ {cpp_float(t)}, {k} }}," for t, k in sfx_events)
    piston_def_rows = "\n".join(
        f"    {{ {cpp_float(ln)}, {lp}, {tb}, {lb}, {es}, {ec} }},"
        for _, ln, lp, tb, lb, es, ec in piston_anim_defs
    )
    eye_key_rows = "\n".join(f"    {{ {cpp_float(t)}, {cpp_float(x)}, {cpp_float(y)} }}," for t, x, y in eye_keys)
    eye_def_rows = "\n".join(
        f"    {{ {cpp_float(ln)}, {lp}, {ks}, {kc}, {ki}, {cpp_float(jon)}, {cpp_float(joff)}, "
        f"{cpp_float(fon)}, {cpp_float(foff)}, {cpp_float(ot)}, {cpp_float(ct)} }},"
        for _, ln, lp, ks, kc, ki, jon, joff, fon, foff, ot, ct in eye_anim_defs
    )
    return f"""enum Sigma1PistonAnimId
{{
{piston_enum}
    S1B_PISTON_ANIM_COUNT
}};
enum Sigma1EyeAnimId
{{
{eye_enum}
    S1B_EYE_ANIM_COUNT
}};
struct Sigma1PistonKey {{ float time, y; }};
struct Sigma1PistonTrack {{ int start, count, interp; }};
struct Sigma1LightSpan {{ float start, end; }};
struct Sigma1SfxEvent {{ float time; int kind; }}; // 0=bulldozer, 1=crush
struct Sigma1PistonAnimDef {{ float length; int loopMode, trackBase, lightBase, sfxStart, sfxCount; }};
struct Sigma1EyeKey {{ float time, x, y; }};
struct Sigma1EyeAnimDef
{{
    float length;
    int loopMode, keyStart, keyCount, interp;
    float jetOn, jetOff, flipOn, flipOff, openTime, closeTime;
}};

constexpr float S1B_PISTON_X[6] = {{ 24.0f, 72.0f, 120.0f, 168.0f, 216.0f, 264.0f }};
constexpr Sigma1PistonKey sigma1PistonKeys[] = {{
{piston_key_rows}
}};
constexpr Sigma1PistonTrack sigma1PistonTracks[] = {{
{piston_track_rows}
}};
constexpr Sigma1LightSpan sigma1PistonLights[] = {{
{light_rows}
}};
constexpr Sigma1SfxEvent sigma1PistonSfx[] = {{
{sfx_rows}
}};
constexpr Sigma1PistonAnimDef sigma1PistonAnims[] = {{
{piston_def_rows}
}};
constexpr Sigma1EyeKey sigma1EyeKeys[] = {{
{eye_key_rows}
}};
constexpr Sigma1EyeAnimDef sigma1EyeAnims[] = {{
{eye_def_rows}
}};"""


def write_atlas(atlas):
    for width, height in ((256, 256), (256, 512), (512, 256), (512, 512), (1024, 512)):
        try:
            atlas.layout(bounds=(width - 1, height - 1))
            break
        except ValueError:
            continue
    else:
        raise ValueError("Sigma 1 boss sprites exceed 1024x512")
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    output = ROOT / "romfs/boss_sigma1.t3x"
    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        png = Path(temp) / "boss_sigma1.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"boss_sigma1: {width}x{height} RGBA5551, {width * height * 2 // 1024} KiB RAM, "
          f"{output.stat().st_size} bytes on disk, {len(atlas.rects)} rects")


def main():
    atlas = BossAtlas(1024, 512)
    frames, clips, poses = export_animations(atlas)
    curves = export_curves()
    sprites = SOURCE / "assets/sprites"
    bars = sprites / "Menus/HealthBars"
    art = [
        ("PISTON", sprites / "Enemies/sigma_boss1/piston.png", None),
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
        *((f"BABY_PART{i}", sprites / f"Enemies/turn_cannon/brokenPart{i}.png", None) for i in range(1, 6)),
    ]
    ids = "\n".join(f"constexpr int S1B_{name}_RECT = {add_image(atlas, path, crop)};" for name, path, crop in art)
    names = "\n".join(f"    {name}," for name, *_ in clips)
    write_atlas(atlas)

    level = (SOURCE / "scripts/Levels/sigma1_level.gd").read_text(encoding="utf-8")
    spawn = re.search(r'Enemies\.spawn_boss\(Vector2\((-?\d+), (-?\d+)\), "sigmaboss1"', level)
    sx, sy = map(int, spawn.groups())
    assert (sx, sy) == (2784, -1420), (sx, sy)

    header = f"""// Generated by tools/make_sigma1_boss_assets.py.
#pragma once

enum Sigma1BossClip
{{
{names}
}};

struct Sigma1BossRect {{ int x, y, w, h; }};
struct Sigma1BossStep {{ int rect, ticks, centerX2, centerY2; }};
struct Sigma1BossAnim {{ int start, count, loop; }};
struct Sigma1BossPose {{ float x, y, offsetX, offsetY, scale; bool flip; }};
constexpr int S1B_TICK_UNITS = {TICK_UNITS};
constexpr float S1B_SPAWN_X = {cpp_float(sx)};
constexpr float S1B_SPAWN_Y = {cpp_float(sy)};
{ids}
{poses}
{curves}

constexpr Sigma1BossRect sigma1BossRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr Sigma1BossStep sigma1BossSteps[] = {{
{table_rows(frames)}
}};
constexpr Sigma1BossAnim sigma1BossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};
"""
    (ROOT / "generated/sigma1_boss_data.h").write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
