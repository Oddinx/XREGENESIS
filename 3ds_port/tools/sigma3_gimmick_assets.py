"""Export Sigma 3's 8 gimmick object types, spawns, animations, debris and RAM atlas."""

import re

from PIL import Image

import audit_godot_stage as godot
import make_stage_assets as stage
from box_assets import bake_box_frames, bake_box_hit
from make_desert_stage_assets import shape_rect
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import pack_animations, table_rows
from make_lighting_assets import world_matrix
from make_snow_stage_assets import pow2, rect_sizes
from make_swamp_stage_assets import cpp_float, float_row, row, rows, sub_id
from make_water_stage_assets import bounds, export_texture, instances
from sprite_lighting import bake_sprite_frames, scene_light

RES = stage.RESOURCES
LEVEL = "scenes/Levels/sigma3_level.tscn"
AMBIENT_LEVEL = 0.4

AIR_PLATFORM = "scenes/Objects/air_level_platform.tscn"
ELEVATOR = "scenes/Objects/elevator_large.tscn"
THIN_PLATFORM = "scenes/Objects/thin_platform_up.tscn"
BOX = "scenes/Objects/box.tscn"
LARGE_BOX = "scenes/Objects/large_box.tscn"
EXPLODING_SPIKES = "scenes/FX/exploding_spikes.tscn"
FALL_WARNING = "scenes/FX/fall_warning_symbol.tscn"
PIPE_SMOKE = "scenes/FX/intro_level/pipe_smoke.tscn"
MEDIUM_SMOKE = "scenes/FX/medium_smoke.tscn"
SMALL_LIGHT = "scenes/FX/small_light.tscn"


def table(kind, name, values):
    return f"constexpr {kind} {name}[] = {{\n{rows(values)}\n}};\n"


def sprite_image(exts, sprite):
    with Image.open(RES / godot.res_path(sprite.props["texture"], exts)) as src:
        return src.convert("RGBA")


def local_shape(scene_path, shape_path, base):
    return shape_rect(base["."], shape_path, base, rect_sizes(RES / scene_path), {}, {})


def rect_from_matrix(matrix, size):
    w, h = size
    return bounds(matrix.point(x, y) for x in (-w / 2, w / 2) for y in (-h / 2, h / 2))


def timer_ticks(scene_nodes, path):
    return max(1, round(60.0 * float(scene_nodes[path].props.get("wait_time", 1.0))))


def initial_ticks(props, steps, clips, name):
    _, start, _, _ = next(clip for clip in clips if clip[0] == name)
    return int(float(props.get("frame_progress", 0.0)) * steps[start][1])


def bake_unique_clip_frames(atlas, steps, anims, clip_name, bake_fn):
    """Bake unique atlas frames for an animation clip while preserving per-step rect indexing."""
    _, start, count, _ = next(c for c in anims if c[0] == clip_name)
    raw_rects = [rect for rect, *_ in steps[start:start + count]]
    unique_rects = list(dict.fromkeys(raw_rects))
    baked = list(bake_fn([atlas.images[r] for r in unique_rects]))
    mapping = {r: atlas.add(img) for r, img in zip(unique_rects, baked)}
    return [mapping[r] for r in raw_rects]


def export_thin_platform_lights(base):
    small_exts, _, small_scene = godot.parse(RES / SMALL_LIGHT)
    sprops = small_scene["."].props
    stex = RES / godot.res_path(sprops["texture"], small_exts)
    with Image.open(stex) as sim:
        sw, sh = sim.size
    rows_out = []
    for name in ("JetLight", "BackLight"):
        node = base[name]
        props = {**sprops, **node.props}
        px, py = godot.world_pos(node, base)
        sx, sy = godot.vec(node, "scale", (1.0, 1.0))
        tscale = float(props.get("texture_scale", 1.0))
        r, g, b, a = map(float, props.get("color", "Color(1, 1, 1, 1)")[6:-1].split(","))
        # thin_platform_up.gd adds GameManager.ambient_level to all three lights.
        energy = (float(props.get("energy", 1.0)) + AMBIENT_LEVEL) * a
        mask = int(props.get("range_item_cull_mask", 1))
        rows_out.append(row([
            float_row((px, py)),
            float_row((sw * sx * tscale / 2, sh * sy * tscale / 2)),
            float_row((r * energy, g * energy, b * energy)),
            str(mask),
        ]))
    return table("MovingLight", "thinPlatformLights", rows_out)


def export_elevator_data(elev_scene, placements, nodes, steps, anims):
    elev_exts, _, elev_base = elev_scene
    elev_script = (RES / "scripts/Objects/elevator_large.gd").read_text(encoding="utf-8")
    speed = float(re.search(r"const SPEED = ([\d.]+)", elev_script)[1])
    travel = float(re.search(r"distance_squared_to\(starting_pos\)\s*>\s*([\d.]+)\s*\*\s*\1", elev_script)[1])

    solid = local_shape(ELEVATOR, "CollisionShape2D", elev_base)
    trigger = local_shape(ELEVATOR, "Area2D/CollisionShape2D", elev_base)
    art_off = godot.world_pos(elev_base["AnimatedSprite2D"], elev_base)
    back_off = godot.world_pos(elev_base["Back"], elev_base)
    motor_ticks = timer_ticks(elev_base, "motorLoopTimer")
    smoke_ticks = timer_ticks(elev_base, "smokeTimer")

    bl = elev_base["BackLight"]
    bl_tex = RES / godot.res_path(bl.props["texture"], elev_exts)
    with Image.open(bl_tex) as im:
        bw, bh = im.size
    bl_pos = godot.world_pos(bl, elev_base)
    bl_scale = float(bl.props.get("texture_scale", 1.0))
    bl_energy = float(bl.props.get("energy", 0.0)) + AMBIENT_LEVEL
    bl_mask = int(bl.props.get("range_item_cull_mask", 4))

    light_rows = []
    for suffix in ("", "2", "3", "4", "5", "6"):
        node = elev_base[f"Back/Light{suffix}"]
        lx, ly = godot.world_pos(node, elev_base)
        start_ticks = initial_ticks(node.props, steps, anims, "ELEVATOR_LIGHT_ANIM")
        light_rows.append(row([float_row((lx, ly)), str(start_ticks)]))

    assert len(placements) == 1
    ex, ey = godot.world_pos(placements[0], nodes)
    elev_row = row([
        float_row((ex, ey)),
        float_row(solid),
        float_row(trigger),
        float_row(art_off),
        float_row(back_off),
        cpp_float(speed),
        cpp_float(travel),
        str(motor_ticks),
        str(smoke_ticks),
        row([
            float_row(bl_pos),
            float_row((bw * bl_scale * 0.5, bh * bl_scale * 0.5)),
            float_row((bl_energy, bl_energy, bl_energy)),
            str(bl_mask),
        ]),
    ])
    return (
        table("ElevatorSpawn", "elevatorSpawns", [elev_row])
        + table("ElevatorLightDef", "elevatorLights", light_rows)
    )


def export_debris(atlas):
    def parts(prefix, entries):
        for number, x, y, direction in entries:
            with Image.open(RES / f"assets/sprites/{prefix}{number}.png") as image:
                yield row(map(str, (atlas.add(image.convert("RGBA")), x, y, direction)))

    box_offsets = ((1, 10, 5, 1), (2, 5, -10, -1), (3, 15, -15, 1),
                   (4, 10, 0, -1), (5, 3, -20, 1), (6, 14, -5, -1))
    large_offsets = ((1, 10, 5, 1), (2, 5, -10, -1), (3, 15, -15, 1),
                     (1, 10, 0, -1), (5, 3, -20, 1), (4, 14, -5, -1))
    spike_rects = []
    for num in (1, 3):
        with Image.open(RES / f"assets/sprites/FX/explodingSpikes/spikesBrokenPart{num}.png") as image:
            spike_rects.append(atlas.add(image.convert("RGBA")))
    return (
        table("DebrisPart", "boxParts", parts("Objects/Box/brokenPart", box_offsets))
        + table("DebrisPart", "largeBoxParts", parts("Objects/Box/LBbrokenPart", large_offsets))
        + f"constexpr int spikeDebris[] = {row(map(str, spike_rects))};\n"
    )


def export_gimmicks(tex3ds, exts, nodes, write_header):
    counts = {
        AIR_PLATFORM: 10,
        ELEVATOR: 1,
        THIN_PLATFORM: 2,
        BOX: 1,
        LARGE_BOX: 1,
        EXPLODING_SPIKES: 17,
        FALL_WARNING: 3,
        PIPE_SMOKE: 10,
    }
    placements = {path: instances(exts, nodes, path) for path in counts}
    assert {path: len(items) for path, items in placements.items()} == counts, (
        {path: len(items) for path, items in placements.items()}
    )
    scenes = {path: godot.parse(RES / path) for path in (*counts, MEDIUM_SMOKE)}
    atlas = BossAtlas(512, 512)

    clips = {
        AIR_PLATFORM: {"default": "FALL_FAN_ANIM"},
        ELEVATOR: {
            ("SpriteFrames_2n7au", "idle"): "ELEVATOR_IDLE",
            ("SpriteFrames_2n7au", "moving"): "ELEVATOR_MOVING",
            ("SpriteFrames_bfoql", "default"): "ELEVATOR_LIGHT_ANIM",
        },
        THIN_PLATFORM: {
            ("SpriteFrames_b6772", "default"): "THIN_PLATFORM_BODY_ANIM",
            ("SpriteFrames_c72e0", "elevating"): "THIN_JET_ELEVATING",
            ("SpriteFrames_c72e0", "idle"): "THIN_JET_IDLE",
            ("SpriteFrames_c72e0", "startElevating"): "THIN_JET_START",
        },
        LARGE_BOX: {"default": "LARGE_BOX_ANIM"},
        FALL_WARNING: {("SpriteFrames_tqvac", "default"): "FALL_WARNING_ANIM"},
        MEDIUM_SMOKE: {"default": "PIPE_SMOKE_ANIM"},
    }
    steps, anims = pack_animations(atlas, clips, ticks_per_second=60, cumulative_timing=clips)

    # AirLevelPlatform: sigma3_level.tscn overrides Platform texture to Map/SigmaLevel3/platform.png.
    _, _, fall_base = scenes[AIR_PLATFORM]
    fall_tex_paths = {
        godot.res_path(nodes[f"{n.path}/Platform"].props["texture"], exts)
        for n in placements[AIR_PLATFORM]
    }
    assert len(fall_tex_paths) == 1, f"Mixed AirLevelPlatform textures: {fall_tex_paths}"
    with Image.open(RES / next(iter(fall_tex_paths))) as src:
        fall_platform_rect = atlas.add(src.convert("RGBA"))
    fall_body = local_shape(AIR_PLATFORM, "CollisionShape2D", fall_base)
    fall_detector = local_shape(AIR_PLATFORM, "ShapeCast2D", fall_base)
    fdx, fdy = godot.vec(fall_base["ShapeCast2D"], "target_position")
    assert fdx == 0 and fdy >= 0
    fall_detector = (*fall_detector[:3], fall_detector[3] + fdy)
    fall_notifier = godot.rect_world(fall_base["VisibleOnScreenNotifier2D"], "rect", fall_base)
    fall_fan_offset = godot.world_pos(fall_base["Fan"], fall_base)
    fall_fan_progress = float(fall_base["Fan"].props.get("frame_progress", 0.0))

    # ElevatorLarge: baked SelfLight on AnimatedSprite2D + baked BackLight on Back.
    elev_exts, _, elev_base = scenes[ELEVATOR]
    elev_lights = [scene_light(RES, elev_exts, elev_base, "SelfLight", energy_offset=AMBIENT_LEVEL - 0.2)]
    elev_idle_lit = bake_unique_clip_frames(
        atlas, steps, anims, "ELEVATOR_IDLE",
        lambda frames: bake_sprite_frames(frames, elev_base, "AnimatedSprite2D", elev_lights,
                                          ambient_energy=AMBIENT_LEVEL),
    )
    elev_moving_lit = bake_unique_clip_frames(
        atlas, steps, anims, "ELEVATOR_MOVING",
        lambda frames: bake_sprite_frames(frames, elev_base, "AnimatedSprite2D", elev_lights,
                                          ambient_energy=AMBIENT_LEVEL),
    )
    elev_back_raw = sprite_image(elev_exts, elev_base["Back"])
    elev_back_lights = [scene_light(RES, elev_exts, elev_base, "BackLight", energy_offset=AMBIENT_LEVEL)]
    elev_back_lit = next(bake_sprite_frames(
        [elev_back_raw], elev_base, "Back", elev_back_lights, ambient_energy=AMBIENT_LEVEL,
    ))
    elev_back_rects = (atlas.add(elev_back_raw), atlas.add(elev_back_lit))

    # ThinPlatform body lit frames (SelfLight + JetLight + ambient_level).
    tp_exts, _, tp_base = scenes[THIN_PLATFORM]
    tp_lights = [scene_light(RES, tp_exts, tp_base, n, energy_offset=AMBIENT_LEVEL) for n in ("SelfLight", "JetLight")]
    tp_lit_rects = bake_unique_clip_frames(
        atlas, steps, anims, "THIN_PLATFORM_BODY_ANIM",
        lambda frames: bake_sprite_frames(frames, tp_base, "Platform", tp_lights, ambient_energy=AMBIENT_LEVEL),
    )
    tp_script = (RES / "scripts/Objects/thin_platform_up.gd").read_text(encoding="utf-8")
    tp_travel = float(re.search(r"const TRAVEL_DISTANCE = ([\d.]+)", tp_script)[1])
    tp_speed = float(re.search(r"const SPEED = ([\d.]+)", tp_script)[1])

    # Box & LargeBox raw, lit and hit art.
    box_exts, _, box_base = scenes[BOX]
    lb_exts, _, lb_base = scenes[LARGE_BOX]
    raw_box = sprite_image(box_exts, box_base["Sprite2D"])
    lit_box = next(bake_box_frames(
        [raw_box], RES, box_base, "Sprite2D", ambient_energy=AMBIENT_LEVEL, ambient_level=AMBIENT_LEVEL,
    ))
    box_rects = (atlas.add(raw_box), atlas.add(lit_box), atlas.add(bake_box_hit(raw_box)))

    lb_lit_rects = bake_unique_clip_frames(
        atlas, steps, anims, "LARGE_BOX_ANIM",
        lambda frames: bake_box_frames(
            frames, RES, lb_base, "AnimatedSprite2D", ambient_energy=AMBIENT_LEVEL, ambient_level=AMBIENT_LEVEL,
        ),
    )
    lb_hit_rects = bake_unique_clip_frames(
        atlas, steps, anims, "LARGE_BOX_ANIM",
        lambda frames: (bake_box_hit(f) for f in frames),
    )

    # ExplodingSpikes sprite & local damage rect.
    esp_exts, _, esp_base = scenes[EXPLODING_SPIKES]
    spike_rect = atlas.add(sprite_image(esp_exts, esp_base["Sprite2D"]))
    esp_sizes = rect_sizes(RES / EXPLODING_SPIKES)
    esp_shape = esp_base["InstantDeath/Damage/CollisionShape2D"]
    spike_damage = rect_from_matrix(world_matrix(esp_shape, esp_base), esp_sizes[sub_id(esp_shape.props["shape"])])

    debris_code = export_debris(atlas)

    # Pack atlas cleanly with 1-px gutter inside power-of-two bounds.
    atlas.layout(bounds=(atlas.image.width - 1, atlas.image.height - 1))
    width = pow2(max(x + w + 1 for x, _, w, _ in atlas.rects))
    height = pow2(max(y + h + 1 for _, y, _, h in atlas.rects))
    assert width <= atlas.image.width and height <= atlas.image.height
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "sigma3_gimmicks", atlas.image.crop((0, 0, width, height)))

    # ThinPlatform spawns (direction_type 0 = UP -> -1, 1 = DOWN -> +1).
    tp_rows = []
    for n in placements[THIN_PLATFORM]:
        px, py = godot.world_pos(n, nodes)
        direction = 1 if int(n.props.get("direction_type", 0)) == 1 else -1
        tp_rows.append(row([float_row((px, py)), str(direction)]))

    # FallWarningSymbol tints & shadow offset.
    _, _, warn_base = scenes[FALL_WARNING]
    warn_rgba = [round(float(v) * 255) for v in warn_base["."].props["modulate"][6:-1].split(",")]
    warn_shadow_rgba = [round(float(v) * 255) for v in warn_base["Shadow"].props["modulate"][6:-1].split(",")]
    warn_shadow_off = godot.world_pos(warn_base["Shadow"], warn_base)

    # PipeSmoke constants.
    _, _, ps_base = scenes[PIPE_SMOKE]
    _, _, ms_base = scenes[MEDIUM_SMOKE]
    pipe_smoke_y = godot.vec(ms_base["AnimatedSprite2D"], "position")[1]
    pipe_smoke_init = timer_ticks(ps_base, "Timer")

    data = f"""constexpr int ART_WIDTH = {width}, ART_HEIGHT = {height};
enum AnimId {{ {", ".join(name for name, *_ in anims)} }};
constexpr ArtRect artRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr AnimStep animSteps[] = {{
{table_rows(steps)}
}};
"""
    data += table("AnimDef", "anims", (row(map(str, clip[1:])) for clip in anims))
    data += (
        f"constexpr int FALL_PLATFORM_RECT = {fall_platform_rect};\n"
        f"constexpr collision::Rect FALL_BODY = {float_row(fall_body)};\n"
        f"constexpr collision::Rect FALL_DETECTOR = {float_row(fall_detector)};\n"
        f"constexpr collision::Rect FALL_NOTIFIER = {float_row(fall_notifier)};\n"
        f"constexpr Point FALL_FAN_OFFSET = {float_row(fall_fan_offset)};\n"
        f"constexpr float FALL_FAN_PROGRESS = {cpp_float(fall_fan_progress)};\n"
        + table("Point", "fallPlatformSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[AIR_PLATFORM]))
        + f"constexpr int elevatorIdleLitRects[] = {row(map(str, elev_idle_lit))};\n"
        + f"constexpr int elevatorMovingLitRects[] = {row(map(str, elev_moving_lit))};\n"
        + f"constexpr int elevatorBackRects[] = {row(map(str, elev_back_rects))}; // raw, lit\n"
        + export_elevator_data(scenes[ELEVATOR], placements[ELEVATOR], nodes, steps, anims)
        + f"constexpr int thinPlatformLitRects[] = {row(map(str, tp_lit_rects))};\n"
        + f"constexpr int THIN_PLATFORM_START = {initial_ticks(tp_base['Platform'].props, steps, anims, 'THIN_PLATFORM_BODY_ANIM')};\n"
        + f"constexpr float THIN_PLATFORM_TRAVEL = {cpp_float(tp_travel)};\n"
        + f"constexpr float THIN_PLATFORM_SPEED = {cpp_float(tp_speed)};\n"
        + f"constexpr collision::Rect THIN_PLATFORM_BODY = {float_row(local_shape(THIN_PLATFORM, 'CollisionShape2D', tp_base))};\n"
        + f"constexpr Point THIN_PLATFORM_JET_OFFSET = {float_row(godot.world_pos(tp_base['Jet'], tp_base))};\n"
        + export_thin_platform_lights(tp_base)
        + table("ThinPlatformSpawn", "thinPlatformSpawns", tp_rows)
        + f"constexpr int boxRects[] = {row(map(str, box_rects))}; // raw, lit, hit\n"
        + f"constexpr int largeBoxLitRects[] = {row(map(str, lb_lit_rects))};\n"
        + f"constexpr int largeBoxHitRects[] = {row(map(str, lb_hit_rects))};\n"
        + f"constexpr int LARGE_BOX_START = {initial_ticks(lb_base['AnimatedSprite2D'].props, steps, anims, 'LARGE_BOX_ANIM')};\n"
        + f"constexpr collision::Rect BOX_BODY = {float_row(local_shape(BOX, 'CollisionShape2D', box_base))};\n"
        + f"constexpr collision::Rect BOX_HURT = {float_row(local_shape(BOX, 'Area2D/CollisionShape2D', box_base))};\n"
        + f"constexpr collision::Rect LARGE_BOX_BODY = {float_row(local_shape(LARGE_BOX, 'CollisionShape2D', lb_base))};\n"
        + f"constexpr collision::Rect LARGE_BOX_HURT = {float_row(local_shape(LARGE_BOX, 'Area2D/CollisionShape2D', lb_base))};\n"
        + table("Point", "boxSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[BOX]))
        + table("Point", "largeBoxSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[LARGE_BOX]))
        + f"constexpr int SPIKE_RECT = {spike_rect};\n"
        + f"constexpr collision::Rect EXPLODING_SPIKE_DAMAGE = {float_row(spike_damage)};\n"
        + table("Point", "explodingSpikeSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[EXPLODING_SPIKES]))
        + f"constexpr Point WARNING_SHADOW_OFFSET = {float_row(warn_shadow_off)};\n"
        + f"constexpr unsigned char WARNING_RGBA[] = {row(map(str, warn_rgba))};\n"
        + f"constexpr unsigned char WARNING_SHADOW_RGBA[] = {row(map(str, warn_shadow_rgba))};\n"
        + table("Point", "fallWarningSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[FALL_WARNING]))
        + f"constexpr float PIPE_SMOKE_OFFSET_Y = {cpp_float(pipe_smoke_y)};\n"
        + f"constexpr int PIPE_SMOKE_INITIAL_TICKS = {pipe_smoke_init};\n"
        + table("Point", "pipeSmokeSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[PIPE_SMOKE]))
        + debris_code
    )
    write_header("gimmicks_data", data)
    print(f"Sigma 3 gimmicks: {sum(counts.values())} instances, {len(atlas.rects)} sprites, "
          f"{width}x{height} RGBA5551 ({width * height * 2 // 1024} KiB in RAM)")
