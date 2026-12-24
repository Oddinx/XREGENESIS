"""Export Space's interactive scene instances and stage-local sprite atlas."""

import math
import re
import wave

from PIL import Image

import audit_godot_stage as godot
import make_stage_assets as stage
from box_assets import bake_box_hit
from make_desert_stage_assets import shape_rect
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import pack_animations, table_rows
from make_lighting_assets import local_matrix, world_matrix
from make_snow_stage_assets import pow2, rect_sizes
from make_swamp_stage_assets import cpp_float, float_row, row, rows, sub_id
from make_water_stage_assets import bounds, export_texture, instances

RES = stage.RESOURCES
ELEVATOR = "scenes/Objects/elevator.tscn"
CONVEYOR = "scenes/FX/conveyor.tscn"
BOX = "scenes/Objects/large_box.tscn"
WALL = "scenes/Objects/breakable_space_wall.tscn"
FLOOR = "scenes/Objects/kickable_space_floor.tscn"
GLASS = "scenes/FX/space_level/glass_spikes.tscn"
SHOCK = "scenes/FX/space_level/shock_wall.tscn"
SWING = "scenes/FX/swinging_light.tscn"
SPIN = "scenes/FX/spinning_light.tscn"
SMALL_LIGHT = "scenes/FX/small_light.tscn"
SOLID = "CollisionShape2D"
AREA = "Area2D/CollisionShape2D"
AMBIENT_LEVEL = 0.7  # stage_select.gd, Space entry
PROFILE_SIZE = 32


def table(kind, name, values):
    return f"constexpr {kind} {name}[] = {{\n{rows(values)}\n}};\n"


def position(node, nodes):
    return world_matrix(node, nodes).point(0, 0)


def props_rect(transform, size):
    w, h = size
    return bounds(transform.point(x, y) for x in (-w / 2, w / 2) for y in (-h / 2, h / 2))


def clip_key(node, name):
    return sub_id(node.props["sprite_frames"]), name


def initial_ticks(props, steps, clips, name):
    _, start, _, _ = next(clip for clip in clips if clip[0] == name)
    return str(int(float(props.get("frame_progress", 0)) * steps[start][1]))


def motor_brake_ticks(distance, speed, acceleration, deceleration, start_ticks):
    # Before braking, stepLift uses only the acceleration ramp from elevator.gd.
    traveled = 0.0
    for tick in range(start_ticks):
        if distance - traveled < deceleration:
            return tick
        accel = min(traveled / acceleration, 1.0) if acceleration > 0 else 1.0
        traveled += speed * (0.25 + 0.75 * accel ** 0.35) / 60
    return start_ticks


def export_elevators(placements, scene, nodes, sizes, level_clips, write_header):
    _, _, base = scene
    base_sizes = rect_sizes(RES / ELEVATOR)
    source = (RES / "scripts/Objects/elevator.gd").read_text(encoding="utf-8")
    defaults = dict(re.findall(r"\bvar (\w+):\s*=\s*([\d.]+)", source))
    with wave.open(str(RES / "assets/sounds/motorStart.wav"), "rb") as motor:
        start_ticks = math.ceil(motor.getnframes() * 60 / motor.getframerate())
    elevator_rows = []
    shortened = set()
    for n in placements:
        x, y = position(n, nodes)
        props = {**defaults, **base["."].props, **n.props}
        count = int(props["number_of_stops"])
        stops = [y] + [y - float(props[f"dist_to_stop_{i}"]) for i in range(1, count + 1)]
        assert stops == sorted(set(stops), reverse=True)
        speed, acceleration, deceleration = (float(props[key]) for key in
                                             ("speed", "acceleration_distance", "deceleration_distance"))
        motor_starts = []
        for lower, upper in zip(stops, stops[1:]):
            ticks = motor_brake_ticks(lower - upper, speed, acceleration, deceleration, start_ticks)
            if ticks == start_ticks:
                motor_starts.append("SFX_MOTOR_START")
            elif ticks == 0:
                motor_starts.append("SFX_COUNT")  # The route starts in the braking zone.
            else:
                shortened.add(ticks)
                motor_starts.append(f"SFX_SPACE_LIFT_START_{ticks}")
        local_rects = []
        for path in (SOLID, AREA):
            l, t, r, b = shape_rect(n, path, base, base_sizes, nodes, sizes)
            local_rects.append(float_row((l - x, t - y, r - x, b - y)))
        sprite = nodes.get(f"{n.path}/AnimatedSprite2D")
        prefix = level_clips[sub_id(sprite.props["sprite_frames"])] if sprite else "LIFT_BASE"
        elevator_rows.append(row([float_row((x, y)), *local_rects, float_row(stops), row(motor_starts), str(count),
                                  props["starting_stop"], *map(cpp_float, (speed, acceleration, deceleration)),
                                  props.get("show_hint", "false"), props.get("freeze_player_on_start_and_stop", "false"),
                                  f"{prefix}_IDLE", f"{prefix}_MOVING"]))
    write_header("lift_sfx", "".join(f"SPACE_LIFT_START({ticks})\n" for ticks in sorted(shortened)))
    timings = [f"constexpr int MOTOR_START_TICKS = {start_ticks};"]
    for path, name in (("smokeTimer", "LIFT_SMOKE_TICKS"), ("unfreezePlayerTimer", "LIFT_LOCK_TICKS")):
        timings.append(f"constexpr int {name} = {round(float(base[path].props['wait_time']) * 60)};")
    return table("ElevatorSpawn", "elevatorSpawns", elevator_rows) + "\n".join(timings) + "\n"


def export_props(placements, scenes, nodes, sizes, steps, clips):
    data = ""
    for path, name in ((BOX, "boxSpawns"), (WALL, "wallSpawns"), (FLOOR, "floorSpawns"),
                       (CONVEYOR, "conveyors")):
        base = scenes[path][2]
        base_sizes = rect_sizes(RES / path)
        values = []
        for n in placements[path]:
            x, y = position(n, nodes)
            solid = shape_rect(n, SOLID, base, base_sizes, nodes, sizes)
            if path == CONVEYOR:
                values.append(row([float_row((x, y)), float_row(solid),
                                   "1" if n.props.get("direction") == "1" else "-1"]))
            else:
                area = shape_rect(n, AREA, base, base_sizes, nodes, sizes)
                values.append(row([float_row((x, y)), float_row(solid), float_row(area)]))
        data += table("Conveyor" if path == CONVEYOR else "PropSpawn", name, values)

    instant_path = RES / "scenes/Enemies/instant_death.tscn"
    _, _, instant = godot.parse(instant_path)
    damage_path = "Damage/CollisionShape2D"
    instant_size = rect_sizes(instant_path)[sub_id(instant[damage_path].props["shape"])]
    glass = scenes[GLASS][2]
    glass_shape = glass["Spikes/" + damage_path]
    glass_rows = []
    for n in placements[GLASS]:
        damage = props_rect(world_matrix(n, nodes) * world_matrix(glass_shape, glass), instant_size)
        trigger = shape_rect(n, AREA, glass, rect_sizes(RES / GLASS), nodes, sizes)
        glass_rows.append(row([float_row(position(n, nodes)), float_row(damage), float_row(trigger)]))
    data += table("GlassSpawn", "glassSpawns", glass_rows)

    shock = scenes[SHOCK][2]
    shock_shape = shock[damage_path]
    shock_size = rect_sizes(RES / SHOCK)[sub_id(shock_shape.props["shape"])]
    shock_rows = []
    for n in placements[SHOCK]:
        mat = world_matrix(n, nodes)
        assert math.isclose(math.atan2(mat.b, mat.a) / (math.pi / 2),
                            round(math.atan2(mat.b, mat.a) / (math.pi / 2)), abs_tol=1e-6)
        damage = props_rect(mat * world_matrix(shock_shape, shock), shock_size)
        shock_rows.append(row([float_row(position(n, nodes)), float_row(damage),
                               cpp_float(math.atan2(mat.b, mat.a))]))
    data += table("ShockSpawn", "shockSpawns", shock_rows)
    for path, node, clip in ((BOX, "AnimatedSprite2D", "LARGE_BOX"), (SHOCK, "AnimatedSprite2D", "SHOCK"),
                             (GLASS, "Sparkle", "SPARKLE"), (GLASS, "Sparkle2", "SPARKLE_2")):
        sprite = scenes[path][2][node]
        name = "SPARKLE" if path == GLASS else clip
        data += f"constexpr int {clip}_START = {initial_ticks(sprite.props, steps, clips, name)};\n"
    wall_sprite = scenes[WALL][2]["AnimatedSprite2D"]
    data += f"constexpr unsigned WALL_LIGHT_MASK = {wall_sprite.props['light_mask']};\n"
    return data


def light_data(gestures, scenes):
    light_exts, _, small = godot.parse(RES / SMALL_LIGHT)
    profiles = {}
    data = ""
    for path, name, items in gestures:
        resources, _, nodes = scenes[path]
        values = []
        for key, ambient in items:
            node = nodes[key]
            props = {**small["."].props, **node.props} if node.instance else node.props
            asset = godot.res_path(props["texture"], light_exts if node.instance else resources)
            if asset not in profiles:
                with Image.open(RES / asset) as image:
                    profile = image.convert("RGBA").resize((PROFILE_SIZE, PROFILE_SIZE), Image.Resampling.BILINEAR)
                    profiles[asset] = (len(profiles), image.size,
                                       [round((r + g + b) * a / (3 * 255)) for r, g, b, a in profile.getdata()])
            index, (width, height), _ = profiles[asset]
            transform = local_matrix(node)
            texture_scale = float(props.get("texture_scale", 1))
            sx, sy = math.hypot(transform.a, transform.b), math.hypot(transform.c, transform.d)
            dx, dy = map(float, props.get("offset", "Vector2(0, 0)")[8:-1].split(","))
            r, g, b, a = map(float, props.get("color", "Color(1, 1, 1, 1)")[6:-1].split(","))
            energy = (float(props.get("energy", 1)) + ambient) * a
            values.append(row([float_row(transform.point(0, 0)), float_row((dx * sx, dy * sy)),
                               float_row((width * sx * texture_scale / 2, height * sy * texture_scale / 2)),
                               cpp_float(math.atan2(transform.b, transform.a)), float_row((r * energy, g * energy, b * energy)),
                               props.get("range_item_cull_mask", "1"), str(index)]))
        data += table("LampLight", name, values)
    data += f"constexpr int LIGHT_PROFILE_SIZE = {PROFILE_SIZE};\n"
    data += "constexpr unsigned char lightProfiles[][LIGHT_PROFILE_SIZE * LIGHT_PROFILE_SIZE] = {\n"
    for _, _, samples in profiles.values():
        data += "    {\n" + rows(", ".join(map(str, samples[i:i + PROFILE_SIZE]))
                                   for i in range(0, len(samples), PROFILE_SIZE)) + "\n    },\n"
    return data + "};\n"


def sprite_art(atlas, scenes):
    data = ""
    for path, name, key in ((GLASS, "GLASS", "Sprite2D"), (SWING, "SWING_BULB", "Sprite2D"),
                            (SPIN, "SPIN_BODY", "Sprite2D")):
        exts, _, base = scenes[path]
        sprite = base[key]
        with Image.open(RES / godot.res_path(sprite.props["texture"], exts)) as image:
            data += f"constexpr int {name}_RECT = {atlas.add(image.convert('RGBA'))};\n"
        data += f"constexpr Point {name}_OFFSET = {float_row(position(sprite, base))};\n"
    for path, key, label in ((ELEVATOR, "AnimatedSprite2D", "LIFT_ART"), (ELEVATOR, "hint", "LIFT_HINT"),
                             (GLASS, "Sparkle", "SPARKLE"), (GLASS, "Sparkle2", "SPARKLE_2")):
        base = scenes[path][2]
        data += f"constexpr Point {label}_OFFSET = {float_row(position(base[key], base))};\n"
    return data


def debris_art(atlas):
    def parts(prefix, entries):
        for number, x, y, direction in entries:
            with Image.open(RES / f"assets/sprites/{prefix}{number}.png") as image:
                yield row(map(str, (atlas.add(image.convert("RGBA")), x, y, direction)))

    wall = "Map/SpaceLevel/breakableSpaceWallBrokenPart"
    return "".join(table("DebrisPart", name, parts(prefix, entries)) for name, prefix, entries in (
        ("boxParts", "Objects/Box/LBbrokenPart", ((1, 10, 5, 1), (2, 5, -10, -1), (3, 15, -15, 1),
                                                 (1, 10, 0, -1), (5, 3, -20, 1), (4, 14, -5, -1))),
        ("wallParts", wall, ((1, 0, 0, -1), (2, 5, -25, 1), (1, 0, 25, 1), (2, -4, 0, -1))),
        ("floorParts", wall, ((1, 0, 0, -1), (2, -25, 3, -1), (1, 25, -3, 1), (2, -4, 0, 1))),
        ("glassParts", "Map/SpaceLevel/glassSpikesBrokenPart",
         ((1, 0, 0, -1), (2, 8, -25, 1), (3, 0, 25, 1), (4, -8, 0, -1)))))


def export_gimmicks(tex3ds, exts, nodes, write_header):
    counts = {ELEVATOR: 3, CONVEYOR: 8, BOX: 7, WALL: 1, FLOOR: 2, GLASS: 16, SHOCK: 25, SWING: 16, SPIN: 11}
    placements = {path: instances(exts, nodes, path) for path in counts}
    assert {path: len(items) for path, items in placements.items()} == counts
    scenes = {path: godot.parse(RES / path) for path in counts}
    sizes = rect_sizes(RES / "scenes/Levels/space_level.tscn")
    atlas = BossAtlas(256, 512)
    elevator = scenes[ELEVATOR][2]
    lamp = scenes[SWING][2]
    level_clips = {}
    level_anims = {}
    for n in placements[ELEVATOR]:
        sprite = nodes.get(f"{n.path}/AnimatedSprite2D")
        if sprite:
            frames = sub_id(sprite.props["sprite_frames"])
            prefix = level_clips.setdefault(frames, f"LIFT_LEVEL_{len(level_clips)}")
            level_anims.update({(frames, name): f"{prefix}_{name.upper()}" for name in ("idle", "moving")})
    for n in placements[SWING]:
        sprite = nodes.get(f"{n.path}/AnimatedSprite2D")
        if sprite:
            # Space overrides the clip with the same frame sequence and timings.
            level_anims[clip_key(sprite, "default")] = "SWING_LEVEL"
    clips = {ELEVATOR: {**{clip_key(elevator["AnimatedSprite2D"], name): f"LIFT_BASE_{name.upper()}"
                         for name in ("idle", "moving")}, "up": "HINT_UP", "down": "HINT_DOWN"},
             BOX: {"default": "LARGE_BOX"}, WALL: {"default": "WALL"},
             FLOOR: {"default": "FLOOR", "broken": "FLOOR_BROKEN"}, GLASS: {"default": "SPARKLE"},
             SHOCK: {"default": "SHOCK"}, SWING: {"default": "SWING"}, "scenes/Levels/space_level.tscn": level_anims}
    steps, anims = pack_animations(atlas, clips, ticks_per_second=240, cumulative_timing=clips)
    _, start, count, _ = next(clip for clip in anims if clip[0] == "LARGE_BOX")
    box_frames = [atlas.images[rect] for rect, *_ in steps[start:start + count]]
    box_art = table("int", "boxHitRects", [", ".join(str(atlas.add(bake_box_hit(frame))) for frame in box_frames)])
    swing_rows = []
    for n in placements[SWING]:
        sprite = nodes.get(f"{n.path}/AnimatedSprite2D")
        props = {**lamp["AnimatedSprite2D"].props, **(sprite.props if sprite else {})}
        name = "SWING_LEVEL" if sprite else "SWING"
        swing_rows.append(row([float_row(position(n, nodes)), name, initial_ticks(props, steps, anims, name)]))
    spin_script = (RES / "scripts/FX/spinning_light.gd").read_text(encoding="utf-8")
    rate = float(re.search(r"const ROTATE_SPEED = ([\d.]+)", spin_script)[1])
    sprites = sprite_art(atlas, scenes) + debris_art(atlas)
    atlas.layout(bounds=(atlas.image.width - 1, atlas.image.height - 1))
    width = pow2(max(x + w + 1 for x, _, w, _ in atlas.rects))
    height = pow2(max(y + h + 1 for _, y, _, h in atlas.rects))
    assert width <= atlas.image.width and height <= atlas.image.height
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "space_gimmicks", atlas.image.crop((0, 0, width, height)))
    data = f"""constexpr int ART_TICKS_PER_FRAME = 4;
constexpr int ART_WIDTH = {width}, ART_HEIGHT = {height};
constexpr float SPIN_SPEED = {cpp_float(rate)};
enum AnimId {{ {", ".join(name for name, *_ in anims)} }};
constexpr ArtRect artRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr AnimStep animSteps[] = {{
{table_rows(steps)}
}};
"""
    data += table("AnimDef", "anims", (row(map(str, clip[1:])) for clip in anims))
    data += sprites + box_art + export_elevators(placements[ELEVATOR], scenes[ELEVATOR], nodes, sizes,
                                               level_clips, write_header)
    data += export_props(placements, scenes, nodes, sizes, steps, anims)
    data += table("SwingSpawn", "swingSpawns", swing_rows)
    data += table("Point", "spinSpawns", (float_row(position(n, nodes)) for n in placements[SPIN]))
    data += light_data(((SWING, "swingLights", (("PointLight2D", AMBIENT_LEVEL), ("SelfLight", AMBIENT_LEVEL))),
                        (SPIN, "spinLights", (("Sprite2D/PointLight2D", AMBIENT_LEVEL),
                                              ("Sprite2D/PointLight2D2", AMBIENT_LEVEL),
                                              ("Sprite2D/SelfLight", AMBIENT_LEVEL - 0.1),
                                              ("Sprite2D/SelfLight2", AMBIENT_LEVEL - 0.1))),
                        (ELEVATOR, "liftSelfLights", (("SelfLight", AMBIENT_LEVEL - 0.2),)),
                        (SHOCK, "shockLights", (("SelfLight", 0),))), scenes)
    write_header("gimmicks_data", data)
    print(f"Space gimmicks: {sum(counts.values())} instances, {len(atlas.rects)} sprites, "
          f"{width}x{height} RGBA5551 ({width * height * 2} bytes in RAM)")
