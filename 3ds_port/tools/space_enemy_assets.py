"""Export Space's normal-mode spawn table and new enemy/vehicle artwork."""

import re

from PIL import Image

import audit_godot_stage as godot
import make_stage_assets as stage
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import pack_animations, sections, table_rows
from make_lighting_assets import world_matrix
from make_snow_stage_assets import pow2
from make_swamp_stage_assets import cpp_float, float_row, row, sub_id
from ride_armor_assets import pack_ride_pilot

RES = stage.RESOURCES
RIDE_SCENE = "scenes/Player/ride_armor_space.tscn"
RIDE_JUMP = ("SpriteFrames_v2tdq", "jump")
TYPES = {
    "ridearmorspace": ("ENEMY_RIDE_ARMOR_SPACE", 1),
    "turncannon": ("ENEMY_TURN_CANNON", 10),
    "flamehoganmer": ("ENEMY_HOGANMER", 11),
    "wallcannon": ("ENEMY_WALL_CANNON", 4),
    "groundcannon": ("ENEMY_GROUND_CANNON", 6),
    "spikybounce": ("ENEMY_SPIKY_BOUNCE", 13),
    "spikeroller": ("ENEMY_SPIKE_ROLLER", 7),
    "jamminger": ("ENEMY_JAMMINGER", 5),
    "dejira": ("ENEMY_DEJIRA", 21),
    "pusher": ("ENEMY_PUSHER", 3),
    "explodingplatform": ("ENEMY_EXPLODING_PLATFORM", 21),
}

ANIMATIONS = {
    "scenes/Enemies/spike_roller.tscn": {
        "walking": "SPACE_ROLLER_WALK", "turning": "SPACE_ROLLER_TURN", "bounce": "SPACE_ROLLER_BOUNCE",
    },
    "scenes/Enemies/jamminger.tscn": {
        "idle": "SPACE_JAMMINGER_IDLE", "default": "SPACE_JAMMINGER_PROP",
    },
    "scenes/Enemies/spiky_bounce.tscn": {
        "default": "SPIKY_BOUNCE_DEFAULT",
        "bounce": "SPIKY_BOUNCE_BOUNCE",
    },
    "scenes/Enemies/dejira.tscn": {
        ("SpriteFrames_uith3", "default"): "DEJIRA_DEFAULT",
        ("SpriteFrames_uith3", "turnAround"): "DEJIRA_TURN",
        ("SpriteFrames_j5ufl", "default"): "DEJIRA_JETS",
        ("SpriteFrames_8em7p", "default"): "DEJIRA_FRONT_FX",
    },
    "scenes/Objects/exploding_platform.tscn": {
        ("SpriteFrames_e41nt", "default"): "EXPLODING_PLATFORM_DEFAULT",
        ("SpriteFrames_e41nt", "countdown"): "EXPLODING_PLATFORM_COUNTDOWN",
        ("SpriteFrames_f574c", "default"): "EXPLODING_PLATFORM_JET",
    },
    RIDE_SCENE: {
        ("SpriteFrames_v2tdq", "sittingEmpty"): "SPACE_RIDE_PARKED",
        ("SpriteFrames_v2tdq", "idle"): "SPACE_RIDE_IDLE",
        ("SpriteFrames_v2tdq", "walking"): "SPACE_RIDE_WALK",
        ("SpriteFrames_v2tdq", "dash"): "SPACE_RIDE_DASH",
        ("SpriteFrames_v2tdq", "endDash"): "SPACE_RIDE_END_DASH",
        RIDE_JUMP: "SPACE_RIDE_JUMP",
        ("SpriteFrames_v2tdq", "landing"): "SPACE_RIDE_LANDING",
        ("SpriteFrames_v2tdq", "shoot1"): "SPACE_RIDE_SHOOT1",
        ("SpriteFrames_v2tdq", "shoot2"): "SPACE_RIDE_SHOOT2",
        ("SpriteFrames_v2tdq", "jumpShot1"): "SPACE_RIDE_JUMP_SHOT1",
        ("SpriteFrames_v2tdq", "jumpShot2"): "SPACE_RIDE_JUMP_SHOT2",
        ("SpriteFrames_v2tdq", "sitUp"): "SPACE_RIDE_SIT_UP",
        ("SpriteFrames_v2tdq", "sitDown"): "SPACE_RIDE_SIT_DOWN",
    },
    "scenes/FX/Shots/space_armor_shot.tscn": {
        "default": "SPACE_ARMOR_SHOT_FLY",
        "shotHit": "SPACE_ARMOR_SHOT_HIT",
        "protectedHit": "SPACE_ARMOR_SHOT_PROTECTED",
    },
}


def add_image(atlas, path, crop=None):
    with Image.open(RES / "assets/sprites" / path) as image:
        rgba = image.convert("RGBA")
        if crop is not None:
            rgba = rgba.crop(crop)
        return atlas.add(rgba)


def export_spawns(nodes, write_header):
    script = (RES / "scripts/Levels/space_level.gd").read_text(encoding="utf-8")
    spawner = script.split("func _spawner(", 1)[1].split("\nfunc ", 1)[0]
    final = int(re.search(r"^\s*final_checkpoint = (\d+)", script, re.M)[1])
    assert final == 3
    markers = [n for n in nodes.values() if n.parent == "SpawnPoints" and n.type == "Marker2D"]
    spawns = {}
    hard = set()
    for ids, body in re.findall(r"^\t\t([0-9, ]+):\n((?:\t\t\t[^\n]*\n)+)", spawner, re.M):
        indices = list(map(int, ids.split(",")))
        if 'if GameManager.difficulty == "hard"' in body:
            hard.update(indices)
            continue
        tank = re.search(r"_spawn_(etank|heartpowerup)_space\(spawnPointPos\)", body)
        direction, kind = ("0", tank[1]) if tank else re.search(
            r'Enemies\.spawn_enemy\(spawnPointPos, enemy_name, (-?\d+), "(\w+)", self\)', body
        ).groups()
        for i in indices:
            assert markers[i].name == f"SpawnPoint{i}"
            # GDScript match takes the first branch when #81 appears in both dejira branches.
            spawns.setdefault(i, (kind, int(direction), world_matrix(markers[i], nodes).point(0, 0)))
    assert hard == set(range(101, 109))
    assert spawns[81][:2] == ("dejira", -1)
    assert spawns[55][0] == "heartpowerup" and spawns[80][0] == "etank"
    spawns = dict(sorted(spawns.items()))
    for kind, (_, count) in TYPES.items():
        actual = sum(spawn[0] == kind for spawn in spawns.values())
        assert actual == count, f"{kind}: expected {count}, got {actual}"

    entries = [
        f"    {row([TYPES[kind][0], *map(cpp_float, pos), str(direction), 'false', 'false'])}, // #{i}"
        for i, (kind, direction, pos) in spawns.items() if kind in TYPES
    ]
    write_header("enemy_spawns", f'''#include "../source/enemy_types.h"

constexpr int SPACE_FINAL_ENEMY_CHECKPOINT = {final};
constexpr EnemySpawn spaceEnemySpawns[] = {{
{chr(10).join(entries)}
}};
constexpr float SPACE_HEART_X = {cpp_float(spawns[55][2][0])};
constexpr float SPACE_HEART_Y = {cpp_float(spawns[55][2][1])};
constexpr float SPACE_ETANK_X = {cpp_float(spawns[80][2][0])};
constexpr float SPACE_ETANK_Y = {cpp_float(spawns[80][2][1])};
''')
    return spawns


def export_hogan_flame(write_header):
    path = RES / "scenes/Enemies/flame_hoganmer.tscn"
    _, _, nodes = godot.parse(path)
    emitter = nodes["flameParticles"].props
    blocks = dict(sections(path.read_text(encoding="utf-8")))

    def resource(kind, reference):
        body = blocks[f'sub_resource type="{kind}" id="{sub_id(reference)}"']
        return dict(re.findall(r"^(\w+) = (.+)$", body, re.M))

    def components(value):
        return tuple(map(float, value.split("(", 1)[1].rstrip(")").split(",")))

    material = resource("ParticleProcessMaterial", emitter["process_material"])
    assert material["emission_shape"] == "3"
    shape_scale = components(material["emission_shape_scale"])
    extents = components(material["emission_box_extents"])
    half_width, half_height = (shape_scale[i] * extents[i] for i in range(2))
    gravity_y = components(material["gravity"])[1]
    ramp = resource("GradientTexture1D", material["color_ramp"])
    gradient = resource("Gradient", ramp["gradient"])
    first, middle, last = components(gradient["offsets"])
    rgba = components(gradient["colors"])
    assert first == 0 and 0 < middle < last == 1 and len(rgba) == 12
    colors = row(float_row(channel * 255 for channel in rgba[i:i + 4]) for i in range(0, 12, 4))
    speed_scale = float(emitter["speed_scale"])
    lifetime_ticks = round(float(emitter["lifetime"]) * 60 / speed_scale)

    write_header("hogan_flame", f'''#include "../source/enemy_catalog.h"

constexpr fireEnemy::HoganFlameProfile SPACE_HOGAN_FLAME = {{
    {cpp_float(half_width)}, {cpp_float(half_height)}, {cpp_float(float(material["spread"]))},
    {cpp_float(float(material["initial_velocity_min"]))}, {cpp_float(float(material["initial_velocity_max"]))},
    {cpp_float(float(material["scale_min"]))}, {cpp_float(float(material["scale_max"]))},
    {cpp_float(speed_scale)}, {cpp_float(gravity_y)},
    {cpp_float(float(material["anim_speed_min"]))}, {cpp_float(float(material["anim_speed_max"]))},
    {lifetime_ticks}, 0, 128,
    {cpp_float(middle)}, {colors},
}};
''')


def pack_enemy_animations(atlas):
    jet_step = None

    def split_jet(path, clip, index, frame):
        if (path, clip, index) != (RIDE_SCENE, RIDE_JUMP, 1):
            return frame
        nonlocal jet_step
        # The blue/white pixels of the flame in AtlasTexture_konj2. Keep
        # the nozzle and the leg pixels in the lit body frame.
        left, top, right, bottom = 17, 51, 30, 63
        flame = frame.crop((left, top, right, bottom))
        palette = {(240, 240, 240, 255), (112, 184, 224, 255)}
        body = frame.copy()
        for y in range(flame.height):
            for x in range(flame.width):
                if flame.getpixel((x, y)) in palette:
                    body.putpixel((left + x, top + y), (0, 0, 0, 0))
                else:
                    flame.putpixel((x, y), (0, 0, 0, 0))
        assert flame.getbbox() == (0, 0, flame.width, flame.height)
        jet_step = (atlas.add(flame), 1, left + right - frame.width, top + bottom - frame.height)
        return body

    steps, animations = pack_animations(atlas, ANIMATIONS, trim=True, cumulative_timing=ANIMATIONS,
                                        transform=split_jet)
    assert jet_step is not None
    animations.append(("SPACE_RIDE_JET_EMISSIVE", len(steps), 1, 0))
    steps.append(jet_step)
    return steps, animations


def export_enemies(tex3ds, export_texture, nodes, write_header):
    export_spawns(nodes, write_header)
    export_hogan_flame(write_header)
    atlas = BossAtlas(512, 512)
    steps, animations = pack_enemy_animations(atlas)
    pilot = pack_ride_pilot(atlas, RES, RIDE_SCENE, ANIMATIONS[RIDE_SCENE], animations)

    def debris_table(name, entries):
        items = [row(map(str, (rect, ox, oy, d))) for rect, ox, oy, d in entries]
        return f"constexpr DebrisPart {name}[] = {{\n    " + ", ".join(items) + "\n};"

    spiky_debris = [(add_image(atlas, f"Enemies/spiky_bounce/SpikyBounceBrokenPart{i}.png"), 0, 0, -1 if i % 2 else 1)
                    for i in range(1, 6)]
    dejira_debris = [(add_image(atlas, f"Enemies/dejira/DejiraBrokenPart{i}.png"), 0, 0, -1 if idx % 2 == 0 else 1)
                     for idx, i in enumerate((1, 2, 3, 4, 4, 5))]
    platform_debris = [(add_image(atlas, f"Objects/ExplodingPlatform/ExplodingPlatformBrokenPart{i}.png"), 0, 0, -1 if i % 2 else 1)
                       for i in range(1, 5)]
    ride_offsets = ((11, 0, 1), (15, 0, -1), (20, 0, 1), (10, 0, -1), (35, 0, 1), (12, 0, -1), (30, 0, 1))
    ride_debris = [(add_image(atlas, f"Player/RideArmor/rideArmorSpaceBrokenPart{i}.png"), ox - 25, oy, d)
                   for i, (ox, oy, d) in enumerate(ride_offsets, 1)]
    ride_bar = add_image(atlas, "Menus/HealthBars/emptyRideArmorBar.png")
    ride_pip = add_image(atlas, "Menus/HealthBars/oneHealthAnimated.png", (0, 3, 8, 6))

    atlas.layout(bounds=(512, 512))
    width, height = (max(8, pow2(max(r[i] + r[i + 2] for r in atlas.rects))) for i in range(2))
    assert all(0 <= x < x + w <= width and 0 <= y < y + h <= height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "space_enemies", atlas.image.crop((0, 0, width, height)))

    write_header("enemy_art", f'''#include "../source/ride_armor.h"

namespace space::enemies {{
struct ArtRect {{ int x, y, w, h; }};
struct ArtStep {{ int rect, ticks, centerX2, centerY2; }};
struct ArtClip {{ int start, count, loop; }};
struct DebrisPart {{ int rect, offsetX, offsetY, direction; }};
enum Clip {{ {", ".join(name for name, *_ in animations)} }};
constexpr ArtRect rects[] = {{
{table_rows(atlas.rects)}
}};
constexpr ArtStep steps[] = {{
{table_rows(steps)}
}};
constexpr ArtClip clips[] = {{
{table_rows([anim[1:] for anim in animations])}
}};
{debris_table("spikyBounceDebris", spiky_debris)}
{debris_table("dejiraDebris", dejira_debris)}
{debris_table("explodingPlatformDebris", platform_debris)}
{debris_table("rideArmorSpaceDebris", ride_debris)}
constexpr int SPACE_RIDE_BAR_RECT = {ride_bar};
constexpr int SPACE_RIDE_PIP_RECT = {ride_pip};
{pilot}
}}
''')
