"""Export Sigma 2's 7 gimmick object types, spawns, animations, debris and RAM atlas."""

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
from make_water_stage_assets import export_texture, instances
from sprite_lighting import bake_sprite_frames, scene_light

RES = stage.RESOURCES
LEVEL = "scenes/Levels/sigma2_level.tscn"
AMBIENT_LEVEL = 0.4
LAVA_PROFILE_SIZE = 32

LAVA = "scenes/FX/lava.tscn"
LAVA_SPARK = "scenes/FX/lava_spark.tscn"
CONVEYOR = "scenes/FX/conveyor.tscn"
WALL = "scenes/Objects/breakable_desert_wall.tscn"
FLOOR = "scenes/Objects/kickable_space_floor.tscn"
BOX = "scenes/Objects/box.tscn"
LARGE_BOX = "scenes/Objects/large_box.tscn"
ELEVATOR = "scenes/Objects/elevator_large2.tscn"


def table(kind, name, values):
    return f"constexpr {kind} {name}[] = {{\n{rows(values)}\n}};\n"


def sprite_image(exts, sprite):
    with Image.open(RES / godot.res_path(sprite.props["texture"], exts)) as src:
        return src.convert("RGBA")


def local_shape(scene_path, shape_path, base):
    return shape_rect(base["."], shape_path, base, rect_sizes(RES / scene_path), {}, {})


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


def export_debris(atlas):
    def parts(prefix, entries):
        for number, x, y, direction in entries:
            with Image.open(RES / f"assets/sprites/{prefix}{number}.png") as image:
                yield row(map(str, (atlas.add(image.convert("RGBA")), x, y, direction)))

    wall_rects = []
    for num in (1, 2, 3):
        with Image.open(RES / f"assets/sprites/Map/DesertLevel/breakableWallBrokenPart{num}.png") as image:
            wall_rects.append(atlas.add(image.convert("RGBA")))

    # kickable_space_floor.gd offsets & directions.
    floor_offsets = ((1, 0, 0, -1), (2, -25, 3, -1), (1, 25, -3, 1), (2, -4, 0, 1))
    # box.gd & large_box.gd offsets & directions.
    box_offsets = ((1, 10, 5, 1), (2, 5, -10, -1), (3, 15, -15, 1),
                   (4, 10, 0, -1), (5, 3, -20, 1), (6, 14, -5, -1))
    large_offsets = ((1, 10, 5, 1), (2, 5, -10, -1), (3, 15, -15, 1),
                     (1, 10, 0, -1), (5, 3, -20, 1), (4, 14, -5, -1))
    return (
        f"constexpr int wallDebris[] = {row(map(str, wall_rects))};\n"
        + table("DebrisPart", "floorParts", parts("Map/SpaceLevel/breakableSpaceWallBrokenPart", floor_offsets))
        + table("DebrisPart", "boxParts", parts("Objects/Box/brokenPart", box_offsets))
        + table("DebrisPart", "largeBoxParts", parts("Objects/Box/LBbrokenPart", large_offsets))
    )


def export_lava_data(lava_scene, spark_scene, placements, nodes):
    lava_exts, _, lava_base = lava_scene
    _, _, spark_base = spark_scene
    pl = lava_base["PointLight2D"]
    grad_path = RES / godot.res_path(pl.props["texture"], lava_exts)
    with Image.open(grad_path) as src:
        gw, gh = src.size
        grad = src.convert("RGBA").resize((LAVA_PROFILE_SIZE, LAVA_PROFILE_SIZE), Image.Resampling.BILINEAR)
        profile = [round((r + g + b) * a / (3 * 255)) for r, g, b, a in grad.getdata()]
    r, g, b, a = map(float, pl.props["color"][6:-1].split(","))
    mask = int(pl.props["range_item_cull_mask"])
    glow_ticks = timer_ticks(lava_base, "glowTimer")
    spark_init_ticks = timer_ticks(lava_base, "createSparkTimer")
    spark_up_ticks = timer_ticks(spark_base, "upTimer")
    spark_life_ticks = timer_ticks(spark_base, "freeTimer")
    spark_alpha = float(spark_base["AnimatedSprite2D"].props["modulate"][6:-1].split(",")[-1])

    lava_rows = []
    for n in placements:
        mat = world_matrix(n, nodes)
        px, py = mat.point(0, 0)
        sx = (mat.a * mat.a + mat.b * mat.b) ** 0.5
        width = int(n.props.get("width", 1))
        lava_rows.append(row([float_row((px, py)), cpp_float(sx), str(width)]))

    profile_rows = [
        ", ".join(map(str, profile[i:i + LAVA_PROFILE_SIZE]))
        for i in range(0, len(profile), LAVA_PROFILE_SIZE)
    ]
    return (
        f"constexpr int LAVA_PROFILE_SIZE = {LAVA_PROFILE_SIZE};\n"
        f"constexpr Point LAVA_LIGHT_HALF = {float_row((gw * 0.5, gh * 0.5))};\n"
        f"constexpr float LAVA_LIGHT_COLOR[3] = {float_row((r * a, g * a, b * a))};\n"
        f"constexpr unsigned LAVA_LIGHT_MASK = {mask};\n"
        f"constexpr float LAVA_LIGHT_LOW = {cpp_float(0.8 + AMBIENT_LEVEL)};\n"
        f"constexpr float LAVA_LIGHT_HIGH = {cpp_float(2.2 + AMBIENT_LEVEL)};\n"
        f"constexpr float LAVA_LIGHT_START = {cpp_float(float(pl.props['energy']))};\n"
        f"constexpr int LAVA_GLOW_TICKS = {glow_ticks};\n"
        f"constexpr int LAVA_SPARK_INIT_TICKS = {spark_init_ticks};\n"
        f"constexpr int LAVA_SPARK_UP_TICKS = {spark_up_ticks};\n"
        f"constexpr int LAVA_SPARK_LIFE_TICKS = {spark_life_ticks};\n"
        f"constexpr float LAVA_SPARK_ALPHA = {cpp_float(spark_alpha)};\n"
        f"constexpr unsigned char lavaLightProfile[LAVA_PROFILE_SIZE * LAVA_PROFILE_SIZE] = {{\n"
        f"{rows(profile_rows)}\n}};\n"
        + table("LavaSpawn", "lavaSpawns", lava_rows)
    )


def export_elevator_data(elev_scene, placements, nodes):
    elev_exts, _, elev_base = elev_scene
    elev_sizes = rect_sizes(RES / ELEVATOR)
    elev_script = (RES / "scripts/Objects/elevator_large2.gd").read_text(encoding="utf-8")
    speed = float(re.search(r"const DEFAULT_SPEED = ([\d.]+)", elev_script)[1])
    level_script = (RES / "scripts/Levels/sigma2_level.gd").read_text(encoding="utf-8")
    cam_offset = float(re.search(r"elevator_large_2\.position\.y \+ ([\d.]+)", level_script)[1])

    solid = local_shape(ELEVATOR, "CollisionShape2D", elev_base)
    trigger = local_shape(ELEVATOR, "Area2D/CollisionShape2D", elev_base)
    art_off = godot.world_pos(elev_base["AnimatedSprite2D"], elev_base)
    ray_node = elev_base["RayCast2D"]
    ray_origin = godot.world_pos(ray_node, elev_base)
    ray_delta = godot.vec(ray_node, "target_position")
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

    assert len(placements) == 1
    ex, ey = godot.world_pos(placements[0], nodes)
    elev_row = row([
        float_row((ex, ey)),
        float_row(solid),
        float_row(trigger),
        float_row(art_off),
        row([float_row(ray_origin), float_row(ray_delta)]),
        cpp_float(speed),
        str(motor_ticks),
        str(smoke_ticks),
        cpp_float(cam_offset),
        row([
            float_row(bl_pos),
            float_row((bw * bl_scale * 0.5, bh * bl_scale * 0.5)),
            float_row((bl_energy, bl_energy, bl_energy)),
            str(bl_mask),
        ]),
    ])
    return table("ElevatorSpawn", "elevatorSpawns", [elev_row])


def export_gimmicks(tex3ds, exts, nodes, write_header):
    counts = {
        LAVA: 21,
        CONVEYOR: 7,
        WALL: 23,
        FLOOR: 1,
        BOX: 1,
        LARGE_BOX: 1,
        ELEVATOR: 1,
    }
    placements = {path: instances(exts, nodes, path) for path in counts}
    assert {path: len(items) for path, items in placements.items()} == counts, (
        {path: len(items) for path, items in placements.items()}
    )
    scenes = {path: godot.parse(RES / path) for path in (*counts, LAVA_SPARK)}
    level_sizes = rect_sizes(RES / LEVEL)

    # KickableSpaceFloor in sigma2_level.tscn overrides sprite_frames with SpriteFrames_xphbe.
    floor_node = placements[FLOOR][0]
    floor_sprite_node = nodes[f"{floor_node.path}/AnimatedSprite2D"]
    floor_frames_id = sub_id(floor_sprite_node.props["sprite_frames"])

    atlas = BossAtlas(512, 256)
    clips = {
        ELEVATOR: {"idle": "ELEVATOR_IDLE", "moving": "ELEVATOR_MOVING"},
        LEVEL: {
            (floor_frames_id, "default"): "FLOOR_DEFAULT",
            (floor_frames_id, "broken"): "FLOOR_BROKEN",
        },
        LARGE_BOX: {"default": "LARGE_BOX_ANIM"},
        LAVA_SPARK: {"default": "LAVA_SPARK_ANIM"},
    }
    steps, anims = pack_animations(atlas, clips, ticks_per_second=60, cumulative_timing=clips)

    # BreakableDesertWall raw sprite.
    wall_exts, _, wall_base = scenes[WALL]
    wall_rect = atlas.add(sprite_image(wall_exts, wall_base["Sprite2D"]))

    # Box & LargeBox raw, lit and hit art.
    box_exts, _, box_base = scenes[BOX]
    lb_exts, _, lb_base = scenes[LARGE_BOX]
    raw_box = sprite_image(box_exts, box_base["Sprite2D"])
    lit_box = next(bake_box_frames(
        [raw_box], RES, box_base, "Sprite2D", ambient_energy=AMBIENT_LEVEL, ambient_level=AMBIENT_LEVEL
    ))
    box_rects = (atlas.add(raw_box), atlas.add(lit_box), atlas.add(bake_box_hit(raw_box)))

    lb_lit_rects = bake_unique_clip_frames(
        atlas, steps, anims, "LARGE_BOX_ANIM",
        lambda frames: bake_box_frames(
            frames, RES, lb_base, "AnimatedSprite2D", ambient_energy=AMBIENT_LEVEL, ambient_level=AMBIENT_LEVEL
        ),
    )
    lb_hit_rects = bake_unique_clip_frames(
        atlas, steps, anims, "LARGE_BOX_ANIM",
        lambda frames: (bake_box_hit(f) for f in frames),
    )

    # ElevatorLarge2 baked lit frames (SelfLight energy += ambient_level - 0.2).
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

    debris_code = export_debris(atlas)

    # Pack atlas cleanly with 1-px gutter inside power-of-two bounds.
    atlas.layout(bounds=(atlas.image.width - 1, atlas.image.height - 1))
    width = pow2(max(x + w + 1 for x, _, w, _ in atlas.rects))
    height = pow2(max(y + h + 1 for _, y, _, h in atlas.rects))
    assert width <= atlas.image.width and height <= atlas.image.height
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "sigma2_gimmicks", atlas.image.crop((0, 0, width, height)))

    # Conveyors (7).
    cv_base = scenes[CONVEYOR][2]
    cv_sizes = rect_sizes(RES / CONVEYOR)
    conveyor_rows = []
    for n in placements[CONVEYOR]:
        cx, cy = godot.world_pos(n, nodes)
        area = shape_rect(n, "CollisionShape2D", cv_base, cv_sizes, nodes, level_sizes)
        direction = "1" if n.props.get("direction") == "1" else "-1"
        conveyor_rows.append(row([float_row((cx, cy)), float_row(area), direction]))

    # BreakableDesertWalls (23), sorted by x for quick sweep pruning.
    wall_positions = sorted((godot.world_pos(n, nodes) for n in placements[WALL]), key=lambda p: (p[0], p[1]))
    wall_body = local_shape(WALL, "CollisionShape2D", wall_base)
    wall_hurt = local_shape(WALL, "Area2D/CollisionShape2D", wall_base)

    # KickableSpaceFloor (1) with its sigma2_level.tscn shape & sprite overrides.
    kf_base = scenes[FLOOR][2]
    kf_sizes = rect_sizes(RES / FLOOR)
    fx, fy = godot.world_pos(floor_node, nodes)
    f_art_off = godot.vec(floor_sprite_node, "position")
    f_solid = shape_rect(floor_node, "CollisionShape2D", kf_base, kf_sizes, nodes, level_sizes)
    f_area = shape_rect(floor_node, "Area2D/CollisionShape2D", kf_base, kf_sizes, nodes, level_sizes)
    floor_rows = [row([float_row((fx, fy)), float_row(f_art_off), float_row(f_solid), float_row(f_area)])]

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
        f"constexpr int WALL_RECT = {wall_rect};\n"
        f"constexpr collision::Rect WALL_BODY = {float_row(wall_body)};\n"
        f"constexpr collision::Rect WALL_HURT = {float_row(wall_hurt)};\n"
        + table("Point", "wallSpawns", (float_row(p) for p in wall_positions))
        + table("FloorSpawn", "floorSpawns", floor_rows)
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
        + f"constexpr int elevatorIdleLitRects[] = {row(map(str, elev_idle_lit))};\n"
        + f"constexpr int elevatorMovingLitRects[] = {row(map(str, elev_moving_lit))};\n"
        + export_elevator_data(scenes[ELEVATOR], placements[ELEVATOR], nodes)
        + table("Conveyor", "conveyors", conveyor_rows)
        + export_lava_data(scenes[LAVA], scenes[LAVA_SPARK], placements[LAVA], nodes)
        + debris_code
    )
    write_header("gimmicks_data", data)
    print(f"Sigma 2 gimmicks: {sum(counts.values())} instances, {len(atlas.rects)} sprites, "
          f"{width}x{height} RGBA5551 ({width * height * 2 // 1024} KiB in RAM)")
