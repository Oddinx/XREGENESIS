"""Export Sigma Boss 2 (Fortress 2 Phantom/Laser boss) art, baby color-swaps, and animation curves."""

import math
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

import audit_godot_stage as godot
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image, scene_blocks, sprite_animation_specs

BODY = "scenes/Enemies/sigma_boss2.tscn"
BABY = "scenes/Enemies/sigma_boss2_baby.tscn"
PHASE_FX = "scenes/FX/sigma_boss2/phase_in_out.tscn"
KILLER_SHOT = "scenes/FX/killer_shot.tscn"
TICK_UNITS = 10_000

SPRITES = {
    BODY: {
        "AnimatedSprite2D": {
            "PhaseIn": "PHASE_IN",
            "PhaseOut": "PHASE_OUT",
            "dying": "DYING",
            "dyingSaber": "DYING_SABER",
            "idle": "IDLE",
            "intro": "INTRO",
        },
        "SigmaBoss2Baby/SigmaBoss2LaserVertical": {
            "default": "LASER_VERT",
        },
        "SigmaBoss2Baby6/SigmaBoss2LaserHorizontal": {
            "default": "LASER_HORIZ",
            "prep": "LASER_HORIZ_PREP",
        },
    },
    PHASE_FX: {
        ".": {
            "default": "PHASE_FX",
        },
    },
    KILLER_SHOT: {
        "AnimatedSprite2D": {
            "default": "KILLER_SHOT",
            "hit": "KILLER_SHOT_HIT",
        },
    },
}

ATTACK_ANIMS = (
    ("ATK_ATTACK1", "attack1"),
    ("ATK_ATTACK2", "attack2"),
    ("ATK_ATTACK3", "attack3"),
    ("ATK_ATTACK4", "attack4"),
    ("ATK_ATTACK5", "attack5"),
    ("ATK_ATTACK6", "attack6"),
    ("ATK_ATTACK7", "attack7"),
)

BABY_NODES = (
    "SigmaBoss2Baby",
    "SigmaBoss2Baby2",
    "SigmaBoss2Baby3",
    "SigmaBoss2Baby4",
    "SigmaBoss2Baby5",
    "SigmaBoss2Baby6",
    "SigmaBoss2Baby7",
    "SigmaBoss2Baby8",
)

METHOD_IDS = {
    ("_phase_in", "true"): 0,
    ("_phase_in", "false"): 1,
    ("_enabled_vertical_lasers", ""): 2,
    ("_disable_vertical_lasers", ""): 3,
    ("_prep_horizontal_lasers", ""): 4,
    ("_enabled_horizontal_lasers", ""): 5,
    ("_disable_horizontal_lasers", ""): 6,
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
            wanted[scene].update({(resource, name): f"S2B_{clip}" for name, clip in names.items()})
            *transform, flip = sprite_pose(sprite)
            values = f"{cpp_values(transform)}, {str(flip).lower()}"
            poses += [f"constexpr Sigma2BossPose S2B_{clip}_POSE = {{ {values} }};" for clip in names.values()]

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


def apply_color_swap(img, swaps, tolerance):
    """Apply Godot shaders/color_swap.gdshader exactly to an RGBA PIL image."""
    out = img.copy()
    px = out.load()
    w, h = out.size
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a == 0:
                continue
            rf, gf, bf = r / 255.0, g / 255.0, b / 255.0
            for tr, tg, tb, rr, rg, rb in swaps:
                if math.sqrt((rf - tr) ** 2 + (gf - tg) ** 2 + (bf - tb) ** 2) < tolerance:
                    px[x, y] = (
                        max(0, min(255, round(rr * 255.0))),
                        max(0, min(255, round(rg * 255.0))),
                        max(0, min(255, round(rb * 255.0))),
                        a,
                    )
                    break
    return out


def parse_shader_materials(blocks):
    materials = {}
    for key, body in blocks.items():
        m = re.fullmatch(r'sub_resource type="ShaderMaterial" id="([^"]+)"', key)
        if not m:
            continue
        tol_m = re.search(r'^shader_parameter/tolorance = ([\d.eE+-]+)', body, re.M)
        tol = float(tol_m[1]) if tol_m else 0.0
        swaps = []
        for idx in range(7):
            tm = re.search(rf'^shader_parameter/target_color{idx} = Color\(([^)]+)\)', body, re.M)
            rm = re.search(rf'^shader_parameter/replace_color{idx} = Color\(([^)]+)\)', body, re.M)
            if not tm or not rm:
                continue
            tvals = [float(v) for v in tm[1].split(",")]
            rvals = [float(v) for v in rm[1].split(",")]
            if tvals[:3] == [0.0, 0.0, 0.0] and rvals[:3] == [0.0, 0.0, 0.0]:
                continue
            swaps.append((tvals[0], tvals[1], tvals[2], rvals[0], rvals[1], rvals[2]))
        materials[m[1]] = (swaps, tol)
    return materials


def export_babies(atlas, blocks):
    """Export all 18 frames of sigmaBoss2Baby.png for each of the 8 elemental babies."""
    materials = parse_shader_materials(blocks)
    _, _, nodes = godot.parse(SOURCE / BODY)

    # Extract the 18 frame regions from sigma_boss2_baby.tscn in exact order (5x4 grid of 19x19).
    baby_sheet = Image.open(SOURCE / "assets/sprites/Enemies/sigma_boss2/sigmaBoss2Baby.png").convert("RGBA")
    frame_crops = []
    for i in range(18):
        col = i % 5
        row = i // 5
        frame_crops.append(baby_sheet.crop((col * 19, row * 19, (col + 1) * 19, (row + 1) * 19)))

    baby_rects = []
    baby_types = []
    baby_init_pos = []
    baby_init_frames = []

    for bname in BABY_NODES:
        node = nodes[bname]
        mat_id = re.fullmatch(r'SubResource\("([^"]+)"\)', node.props["material"])[1]
        swaps, tol = materials[mat_id]
        btype = int(node.props.get("baby_type", 0))
        bx, by = godot.vec(node, "position")
        spr_node = nodes[f"{bname}/AnimatedSprite2D"]
        init_frame = int(spr_node.props.get("frame", 0))
        baby_types.append(btype)
        baby_init_pos.append((bx, by))
        baby_init_frames.append(init_frame)

        row_rects = []
        for crop in frame_crops:
            swapped = apply_color_swap(crop, swaps, tol)
            row_rects.append(atlas.add(swapped))
        baby_rects.append(row_rects)

    return baby_rects, baby_types, baby_init_pos, baby_init_frames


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


def export_curves(blocks, baby_init_pos, baby_init_frames):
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

    pos_keys = []      # (time, x, y)
    pos_tracks = []    # 9 per anim: [0]=boss body, [1..8]=baby 0..7 -> (start, count, interp)
    frame_keys = []    # (time, frame)
    frame_tracks = []  # 8 per anim: baby 0..7 -> (start, count)
    method_events = [] # (time, methodId)
    anim_defs = []

    for const_name, anim_name in ATTACK_ANIMS:
        length, loop_mode, tracks = anims_by_name[anim_name]
        pos_map = {}
        frm_map = {}
        ev_start = len(method_events)

        for ttype, path, interp, times, keys in tracks:
            if ttype == "value" and path.endswith(":position"):
                node = path[:-len(":position")]
                vecs = [(float(x), float(y)) for x, y in re.findall(r'Vector2\((-?[\d.eE+-]+),\s*(-?[\d.eE+-]+)\)', keys)]
                assert len(vecs) == len(times), (anim_name, path)
                pos_map[node] = (interp, list(zip(times, vecs)))
            elif ttype == "value" and path.endswith("/AnimatedSprite2D:frame"):
                node = path[:-len("/AnimatedSprite2D:frame")]
                vals_m = re.search(r'"values": \[([^\]]+)\]', keys)
                vals = [int(v.strip()) for v in vals_m[1].split(",")]
                assert len(vals) == len(times), (anim_name, path)
                frm_map[node] = list(zip(times, vals))
            elif ttype == "method":
                calls = re.findall(r'"args": \[([^\]]*)\],\s*"method": &"([^"]+)"', keys)
                assert len(calls) == len(times), (anim_name, calls, times)
                for t, (arg, meth) in zip(times, calls):
                    arg_clean = arg.strip()
                    mid = METHOD_IDS[(meth, arg_clean)]
                    method_events.append((t, mid))

        pos_base = len(pos_tracks)
        # Track 0: AnimatedSprite2D (boss body). If absent (laser attacks), mark count=0 so body holds position.
        if "AnimatedSprite2D" in pos_map:
            ip, pts = pos_map["AnimatedSprite2D"]
            ks = len(pos_keys)
            for t, (x, y) in pts:
                pos_keys.append((t, x, y))
            pos_tracks.append((ks, len(pts), ip))
        else:
            pos_tracks.append((0, 0, 1))

        # Tracks 1..8: babies 0..7
        for i, bname in enumerate(BABY_NODES):
            if bname in pos_map:
                ip, pts = pos_map[bname]
                ks = len(pos_keys)
                for t, (x, y) in pts:
                    pos_keys.append((t, x, y))
                pos_tracks.append((ks, len(pts), ip))
            else:
                ks = len(pos_keys)
                pos_keys.append((0.0, baby_init_pos[i][0], baby_init_pos[i][1]))
                pos_tracks.append((ks, 1, 1))

        frm_base = len(frame_tracks)
        for i, bname in enumerate(BABY_NODES):
            if bname in frm_map:
                pts = frm_map[bname]
                ks = len(frame_keys)
                for t, f in pts:
                    frame_keys.append((t, f))
                frame_tracks.append((ks, len(pts)))
            else:
                frame_tracks.append((0, 0))

        anim_defs.append((const_name, length, loop_mode, pos_base, frm_base, ev_start, len(method_events) - ev_start))

    anim_enum = "\n".join(f"    S2B_{name}," for name, *_ in anim_defs)
    pos_key_rows = "\n".join(f"    {{ {cpp_float(t)}, {cpp_float(x)}, {cpp_float(y)} }}," for t, x, y in pos_keys)
    pos_track_rows = "\n".join(f"    {{ {s}, {c}, {ip} }}," for s, c, ip in pos_tracks)
    frm_key_rows = "\n".join(f"    {{ {cpp_float(t)}, {f} }}," for t, f in frame_keys)
    frm_track_rows = "\n".join(f"    {{ {s}, {c} }}," for s, c in frame_tracks)
    ev_rows = "\n".join(f"    {{ {cpp_float(t)}, {m} }}," for t, m in method_events)
    def_rows = "\n".join(
        f"    {{ {cpp_float(ln)}, {lp}, {pb}, {fb}, {es}, {ec} }},"
        for _, ln, lp, pb, fb, es, ec in anim_defs
    )

    return f"""enum Sigma2AttackAnimId
{{
{anim_enum}
    S2B_ATTACK_ANIM_COUNT
}};
enum Sigma2MethodEventKind
{{
    S2B_EV_PHASE_IN_BOSS = 0,
    S2B_EV_PHASE_IN_BABIES = 1,
    S2B_EV_ENABLE_VERT_LASERS = 2,
    S2B_EV_DISABLE_VERT_LASERS = 3,
    S2B_EV_PREP_HORIZ_LASERS = 4,
    S2B_EV_ENABLE_HORIZ_LASERS = 5,
    S2B_EV_DISABLE_HORIZ_LASERS = 6,
}};
struct Sigma2PosKey {{ float time, x, y; }};
struct Sigma2PosTrack {{ int start, count, interp; }};
struct Sigma2FrameKey {{ float time; int frame; }};
struct Sigma2FrameTrack {{ int start, count; }};
struct Sigma2MethodEvent {{ float time; int kind; }};
struct Sigma2AttackAnimDef {{ float length; int loopMode, posBase, frameBase, eventStart, eventCount; }};

constexpr Sigma2PosKey sigma2BossPosKeys[] = {{
{pos_key_rows}
}};
constexpr Sigma2PosTrack sigma2BossPosTracks[] = {{
{pos_track_rows}
}};
constexpr Sigma2FrameKey sigma2BossFrameKeys[] = {{
{frm_key_rows}
}};
constexpr Sigma2FrameTrack sigma2BossFrameTracks[] = {{
{frm_track_rows}
}};
constexpr Sigma2MethodEvent sigma2BossMethodEvents[] = {{
{ev_rows}
}};
constexpr Sigma2AttackAnimDef sigma2BossAttackAnims[] = {{
{def_rows}
}};"""


def write_atlas(atlas):
    for width, height in ((256, 256), (512, 256), (256, 512), (512, 512), (1024, 512)):
        try:
            atlas.layout(bounds=(width - 1, height - 1))
            break
        except ValueError:
            continue
    else:
        raise ValueError("Sigma 2 boss sprites exceed 1024x512")
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    output = ROOT / "romfs/boss_sigma2.t3x"
    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        png = Path(temp) / "boss_sigma2.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"boss_sigma2: {width}x{height} RGBA5551, {width * height * 2 // 1024} KiB RAM, "
          f"{output.stat().st_size} bytes on disk, {len(atlas.rects)} rects")


def main():
    atlas = BossAtlas(1024, 512)
    blocks = scene_blocks(BODY)
    frames, clips, poses = export_animations(atlas)
    baby_rects, baby_types, baby_init_pos, baby_init_frames = export_babies(atlas, blocks)
    curves = export_curves(blocks, baby_init_pos, baby_init_frames)

    sprites = SOURCE / "assets/sprites"
    bars = sprites / "Menus/HealthBars"
    art = [
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
        *((f"BABY_PART{i}", sprites / f"Enemies/sigma_boss2/babyBrokenPart{i}.png", None) for i in range(1, 5)),
    ]
    ids = "\n".join(f"constexpr int S2B_{name}_RECT = {add_image(atlas, path, crop)};" for name, path, crop in art)
    names = "\n".join(f"    {name}," for name, *_ in clips)
    write_atlas(atlas)

    level = (SOURCE / "scripts/Levels/sigma2_level.gd").read_text(encoding="utf-8")
    spawn = re.search(r'Enemies\.spawn_boss\(Vector2\((-?\d+), (-?\d+)\), "sigmaboss2"', level)
    sx, sy = map(int, spawn.groups())
    assert (sx, sy) == (5424, -1166), (sx, sy)

    _, _, body_nodes = godot.parse(SOURCE / BODY)
    center_x, center_y = godot.vec(body_nodes["CenterOfRoom"], "position")

    baby_rect_rows = "\n".join("    { " + ", ".join(map(str, row)) + " }," for row in baby_rects)
    baby_type_str = ", ".join(map(str, baby_types))
    baby_frame_str = ", ".join(map(str, baby_init_frames))
    baby_pos_rows = "\n".join(f"    {{ {cpp_float(x)}, {cpp_float(y)} }}," for x, y in baby_init_pos)

    header = f"""// Generated by tools/make_sigma2_boss_assets.py.
#pragma once

enum Sigma2BossClip
{{
{names}
}};

struct Sigma2BossRect {{ int x, y, w, h; }};
struct Sigma2BossStep {{ int rect, ticks, centerX2, centerY2; }};
struct Sigma2BossAnim {{ int start, count, loop; }};
struct Sigma2BossPose {{ float x, y, offsetX, offsetY, scale; bool flip; }};
struct Sigma2Vec2 {{ float x, y; }};
constexpr int S2B_TICK_UNITS = {TICK_UNITS};
constexpr float S2B_SPAWN_X = {cpp_float(sx)};
constexpr float S2B_SPAWN_Y = {cpp_float(sy)};
constexpr float S2B_CENTER_OFFSET_X = {cpp_float(center_x)};
constexpr float S2B_CENTER_OFFSET_Y = {cpp_float(center_y)};
constexpr int S2B_BABY_COUNT = 8;
constexpr int S2B_BABY_FRAME_COUNT = 18;
constexpr int S2B_BABY_TYPES[S2B_BABY_COUNT] = {{ {baby_type_str} }};
constexpr int S2B_BABY_INIT_FRAMES[S2B_BABY_COUNT] = {{ {baby_frame_str} }};
constexpr Sigma2Vec2 S2B_BABY_INIT_POS[S2B_BABY_COUNT] = {{
{baby_pos_rows}
}};
constexpr int S2B_BABY_RECTS[S2B_BABY_COUNT][S2B_BABY_FRAME_COUNT] = {{
{baby_rect_rows}
}};
{ids}
{poses}
{curves}

constexpr Sigma2BossRect sigma2BossRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr Sigma2BossStep sigma2BossSteps[] = {{
{table_rows(frames)}
}};
constexpr Sigma2BossAnim sigma2BossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};
"""
    (ROOT / "generated/sigma2_boss_data.h").write_text(header, encoding="utf-8")


if __name__ == "__main__":
    main()
