"""Pack the Fire Stage boss: Arson Vulpine, his fire babies, shots, blasts and the rising lava."""

import base64
import re
import struct
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

import audit_godot_stage as godot
from make_beeblader_assets import numbers
from make_fire_entities_assets import FitAtlas, LEVEL, light_enemy_fragments
from make_gameplay_assets import ATLAS_SIZE, ROOT, SOURCE, pack_animations, sections, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds

SPRITES = SOURCE / "assets/sprites"

ANIMATIONS = {
    "scenes/Enemies/Fire_Boss/fire_boss.tscn": {
        "idle": "FB_IDLE", "hurt": "FB_HURT", "intro": "FB_INTRO",
        "preDash": "FB_PRE_DASH", "dash": "FB_DASH",
        "hover": "FB_HOVER", "hoverAttack": "FB_HOVER_ATTACK", "hoverAttack2": "FB_HOVER_ATTACK2",
        "hoverAttackRisingLava": "FB_HOVER_LAVA",
        "onWall": "FB_ON_WALL", "spawnBabies": "FB_SPAWN_BABIES",
        "startFireSummon": "FB_START_BLAST", "summonFireBlast": "FB_SUMMON_BLAST",
        "teleportIn": "FB_TELEPORT_IN", "teleportInHover": "FB_TELEPORT_IN_HOVER",
        "teleportOut": "FB_TELEPORT_OUT", "teleportOutHover": "FB_TELEPORT_OUT_HOVER",
        "teleportOutWall": "FB_TELEPORT_OUT_WALL", "teleportWallIn": "FB_TELEPORT_WALL_IN",
        "dying": "FB_DYING", "dyingSaber": "FB_DYING_SABER",
    },
    "scenes/Enemies/Fire_Boss/fire_baby.tscn": {"spawn": "FB_BABY_SPAWN", "walking": "FB_BABY_WALK"},
    "scenes/FX/fire_level/fire_blast.tscn": {"default": "FB_BLAST"},
    "scenes/FX/fire_level/fire_boss_shot.tscn": {
        "start": "FB_SHOT_START", "default": "FB_SHOT", "hit": "FB_SHOT_HIT",
    },
    "scenes/Enemies/Fire_Boss/fire_boss_shot_flash.tscn": {"default": "FB_SHOT_FLASH"},
}

BROKEN_PARTS = ("BabyBrokenPart1", "BabyBrokenPart2", "BabyBrokenPart3", "BabyBrokenPart4")
LAVA_PARTICLES = ("lavaParticle2", "lavaParticle", "lavaParticle3")
LAVA_TILE = 16
# The original lights its fire particles with additive PointLight2Ds, which brightens them.
PARTICLE_GLOW = 1.5
LAVA_SOURCE_COORDS = ((0, 17), (1, 17), (2, 17), (0, 18), (1, 18), (2, 18),
                      (0, 19), (1, 19), (2, 19), (0, 20), (1, 20), (2, 20),
                      (6, 15), (6, 16), (6, 17))
# RisingLava's Lava TileMapLayer (light_mask = 4) is lit by its white PointLight2D (energy = 1.0,
# vertical GradientTexture2D_roay3) plus arena warm lights, giving ~2.0x linear gain on the lava body
# and ~1.55x across the upper dark crust where the gradient tapers off.
LAVA_CREST_BOOST = (1.55, 1.40, 1.25)
LAVA_BODY_BOOST = (2.00, 1.92, 1.95)
# The 11 FX/lava.tscn gimmicks sit 32 px apart from x = -160 to 160, 27 px below the lava origin.
LAVA_FX_COUNT = 11
LAVA_FX_STEP = 32
LAVA_FX_Y = 27

class BossAtlas(FitAtlas):
    """MaxRects (Best-Short-Side-Fit) packer for boss atlases."""

    def layout(self, *, bounds=None, padding=0):
        if padding:
            self.image.paste((0, 0, 0, 0), (0, 0, *self.image.size))
        order = sorted(range(len(self.images)),
                       key=lambda i: (-max(self.images[i].size), -self.images[i].width * self.images[i].height))
        width, height = bounds or (ATLAS_SIZE, ATLAS_SIZE)
        free = [(0, 0, width, height)]
        for i in order:
            iw, ih = self.images[i].size
            w, h = iw + padding * 2, ih + padding * 2
            best = None
            for fx, fy, fw, fh in free:
                if fw >= w and fh >= h:
                    score = (min(fw - w, fh - h), max(fw - w, fh - h), fy, fx)
                    if best is None or score < best[0]:
                        best = (score, fx, fy)
            if best is None:
                raise ValueError(f"Sprites exceed the {width}x{height} atlas")
            _, x, y = best
            assert x >= 0 and y >= 0 and x + w <= width and y + h <= height
            self.rects[i] = (x + padding, y + padding, iw, ih)
            self.image.paste(self.images[i], (x + padding, y + padding))
            next_free = []
            for fx, fy, fw, fh in free:
                if x >= fx + fw or x + w <= fx or y >= fy + fh or y + h <= fy:
                    next_free.append((fx, fy, fw, fh))
                    continue
                if x > fx:
                    next_free.append((fx, fy, x - fx, fh))
                if x + w < fx + fw:
                    next_free.append((x + w, fy, fx + fw - (x + w), fh))
                if y > fy:
                    next_free.append((fx, fy, fw, y - fy))
                if y + h < fy + fh:
                    next_free.append((fx, y + h, fw, fy + fh - (y + h)))
            # Prune rectangles completely contained inside another free rectangle.
            free = [r for idx, r in enumerate(next_free)
                    if not any(j != idx and o[0] <= r[0] and o[1] <= r[1] and
                               o[0] + o[2] >= r[0] + r[2] and o[1] + o[3] >= r[1] + r[3]
                               for j, o in enumerate(next_free))]
        self.y, self.row_height = height, 0

def grab(text, pattern, what):
    match = re.search(pattern, text, re.M)
    if not match:
        raise ValueError(f"Could not find {what}")
    return float(match[1])

def scalar(body, field):
    return float(re.search(rf"^{field} = ([\d.]+)", body, re.M)[1])

def timers(scene):
    found = {}
    for name, body in scene:
        node = re.match(r'node name="(\w+)" type="Timer"', name)
        if node:
            wait = re.search(r"^wait_time = ([\d.]+)", body, re.M)
            found[node[1]] = float(wait[1]) if wait else 1.0
    return found

def lava_cells():
    """Cells of the two RisingLava tile layers back-to-front: Lava2 (z=2) then Lava (z=3)."""
    text = (SOURCE / "scenes/Enemies/Fire_Boss/rising_lava.tscn").read_text(encoding="utf-8")
    rows = []
    for layer, name in enumerate(("Lava2", "Lava")):
        node = re.search(rf'\[node name="{name}" type="TileMapLayer"[\s\S]*?tile_map_data = PackedByteArray\("([^"]*)"\)', text)
        body = base64.b64decode(node[1])[2:]
        for offset in range(0, len(body), 12):
            x, y, _, ax, ay, alt = struct.unpack("<hhhhhh", body[offset:offset + 12])
            assert (alt & 0x4000) == 0, f"Unexpected transposed lava tile at ({x}, {y}): alt={alt}"
            flip = (alt >> 12) & 3  # bit 0 = flip_h (0x1000), bit 1 = flip_v (0x2000)
            rows.append((layer, x, y, ax, ay, flip))
    return rows

def shot_trajectories(script):
    """Per spawnType: (x factor, y factor) of the shot speed, x already signed by the shooter direction."""
    rows = {}
    for number, body in re.findall(r"spawnType == (\d+):\n((?:\t\t[^\n]*\n?)+)", script):
        x = re.search(r"velocity\.x = (?:lerp\(velocity\.x, (.+), 0\.8\)|(0\.0))", body)
        y = re.search(r"velocity\.y = (?:lerp\(velocity\.y, (.+), 0\.8\)|(0\.0))", body)
        rows[int(number)] = (factor(x[1], True) if x[1] else 0.0, factor(y[1], False) if y[1] else 0.0)
    if sorted(rows) != list(range(len(rows))) or len(rows) != 23:
        raise ValueError(f"Unexpected shot types {sorted(rows)}")
    return [rows[i] for i in range(len(rows))]

def factor(expression, horizontal):
    sign = -1.0 if expression.startswith("-") else 1.0
    divisor = re.search(r"/ ([\d.]+)", expression)
    if horizontal and "direction" not in expression:
        raise ValueError(expression)
    return sign / (float(divisor[1]) if divisor else 1.0)

def encounter_metadata():
    level = (SOURCE / "scripts/Levels/fire_level.gd").read_text(encoding="utf-8")
    boss = (SOURCE / "scripts/Enemies/Fire_boss/fire_boss.gd").read_text(encoding="utf-8")
    base = (SOURCE / "scripts/Enemies/boss_base.gd").read_text(encoding="utf-8")
    baby = (SOURCE / "scripts/Enemies/Fire_boss/fire_baby.gd").read_text(encoding="utf-8")
    shot = (SOURCE / "scripts/FX/fire_level/fire_boss_shot.gd").read_text(encoding="utf-8")
    blast = (SOURCE / "scripts/FX/fire_level/fire_blast.gd").read_text(encoding="utf-8")
    lava = (SOURCE / "scripts/Enemies/Fire_boss/rising_lava.gd").read_text(encoding="utf-8")
    boss_scene = sections((SOURCE / "scenes/Enemies/Fire_Boss/fire_boss.tscn").read_text(encoding="utf-8"))
    baby_scene = sections((SOURCE / "scenes/Enemies/Fire_Boss/fire_baby.tscn").read_text(encoding="utf-8"))
    blast_scene = sections((SOURCE / "scenes/FX/fire_level/fire_blast.tscn").read_text(encoding="utf-8"))
    shot_scene = sections((SOURCE / "scenes/FX/fire_level/fire_boss_shot.tscn").read_text(encoding="utf-8"))
    lava_scene = sections((SOURCE / "scenes/Enemies/Fire_Boss/rising_lava.tscn").read_text(encoding="utf-8"))
    level_scene = sections((SOURCE / "scenes/Levels/fire_level.tscn").read_text(encoding="utf-8"))

    spawn = re.search(r'Vector2\((-?\d+), (-?\d+)\), "fireboss"', level)
    wall = next(body for name, body in level_scene if name.startswith('node name="InvisibleWall" '))
    wall_x, wall_y = numbers(wall, "position")
    timer = timers(boss_scene)
    baby_timer = timers(baby_scene)
    blast_timer = timers(blast_scene)
    lava_shape = next(body for name, body in lava_scene if 'id="RectangleShape2D_imlay"' in name)
    lava_w, lava_h = numbers(lava_shape, "size")
    lava_offset = next(numbers(body, "position") for name, body in lava_scene
                       if name.startswith('node name="CollisionShape2D" type="CollisionShape2D" parent="RisingLava/Damage"'))
    lava_anim = next(body for name, body in lava_scene if 'resource_name = "default"' in body)
    heights = re.search(r'"values": \[((?:Vector2\([^)]*\)(?:, )?)+)\]', lava_anim)[1]
    lava_y = [float(v) for v in re.findall(r"Vector2\(0, (-?[\d.]+)\)", heights)]
    lava_times = [float(v) for v in re.search(r'"times": PackedFloat32Array\(([^)]*)\)', lava_anim)[1].split(",")]
    sfx_times = re.findall(r'"times": PackedFloat32Array\(([^)]*)\)', lava_anim)[1]
    sfx_calls = re.findall(r'&"(_\w+)"', lava_anim)
    sfx_times = [float(v) for v in sfx_times.split(",")]
    start_sfx = sfx_times[sfx_calls.index("_start_SFX")]
    stop_sfx = sfx_times[sfx_calls.index("_stop_SFX")]
    shake_times = [t for t, call in zip(sfx_times, sfx_calls) if call == "_shake_camera"]

    shot_damage = grab(shot, r"damage\.enemy_collision_damage = (\d+)", "shot damage")
    shot_circle = next(body for name, body in shot_scene if 'id="CircleShape2D_ed843"' in name)
    boss_capsule = next(body for name, body in boss_scene if 'id="CapsuleShape2D_m56wx"' in name)
    blast_capsule = next(body for name, body in blast_scene if 'id="CapsuleShape2D_fibni"' in name)
    shot_types = shot_trajectories(shot)

    consts = {
        "HP": grab(base, r"^var enemy_health: float = ([\d.]+)", "boss hp"),
        "HP_EASY": grab(base, r"^\t\t\tenemy_health = (\d+)", "easy hp"),
        "BODY_DAMAGE": grab(base, r"^\t\t\tdamage\.enemy_collision_damage = (4)$", "body damage"),
        "SHOT_DAMAGE": shot_damage,
        "SHOT_SPEED": grab(shot, r"^const SPEED = ([\d.]+)", "shot speed"),
        "SHOT_RADIUS": scalar(shot_circle, "radius"),
        "BLAST_SPEED": grab(blast, r"^const SPEED = ([\d.]+)", "blast speed"),
        "BLAST_START_OFFSET": grab(blast, r"^const MOVE_OUT_OF_SCREEN_AMOUNT = ([\d.]+)", "blast offset"),
        "BLAST_HEIGHT": scalar(blast_capsule, "height"),
        "BLAST_LIFE": blast_timer["freeTimer"],
        "BLAST_SPARK_TIME": blast_timer["sparkTimer"],
        "BLAST_SFX_TIME": blast_timer["sfxTimer"],
        "WALK_SPEED": grab(boss, r"^const WALK_SPEED = ([\d.]+)", "walk speed"),
        "DASH_SPEED": grab(boss, r"^const DASH_SPEED = ([\d.]+)", "dash speed"),
        "GRAVITY": grab(boss, r"^const GRAVITY = ([\d.]+)", "gravity"),
        "MAX_FALL": grab(boss, r"^const MAX_GRAVITY_SPEED = ([\d.]+)", "fall speed"),
        "FIRST_ACTION_DELAY": grab(boss, r"^const FIRST_ACTION_DELAY = ([\d.]+)", "first action delay"),
        "BABY_SPEED": grab(baby, r"^const SPEED = ([\d.]+)", "baby speed"),
        "BABY_GRAVITY": grab(baby, r"^const GRAVITY = ([\d.]+)", "baby gravity"),
        "BABY_MAX_FALL": grab(baby, r"^const MAX_GRAVITY_SPEED = ([\d.]+)", "baby fall speed"),
        "BABY_HP": grab(baby, r"^\tenemy_health = (\d+)", "baby hp"),
        "BABY_DAMAGE": grab(baby, r"damage\.enemy_collision_damage = (\d+)", "baby damage"),
        "BABY_LIFE": baby_timer["dieTimer"],
        "LAVA_SPEED": grab(lava, r"^var SPEED = ([\d.]+)", "lava speed"),
        "LAVA_DAMAGE_EASY": grab(lava, r'"easy":\n\t\t\tdamage\.enemy_collision_damage = (\d+)', "lava easy"),
        "LAVA_DAMAGE_NORMAL": grab(lava, r'"normal":\n\t\t\tdamage\.enemy_collision_damage = (\d+)', "lava normal"),
        "LAVA_DAMAGE_HARD": grab(lava, r'"hard":\n\t\t\tdamage\.enemy_collision_damage = (\d+)', "lava hard"),
        "LAVA_W": lava_w, "LAVA_H": lava_h,
        "LAVA_HIT_X": lava_offset[0], "LAVA_HIT_Y": lava_offset[1],
        "LAVA_ANIM_LENGTH": grab(lava_anim, r"^length = ([\d.]+)", "lava length"),
        "LAVA_SFX_START": start_sfx, "LAVA_SFX_STOP": stop_sfx,
        "SPAWN_X": float(spawn[1]), "SPAWN_Y": float(spawn[2]),
        "ROOM_MIDDLE_OFFSET": grab(boss, r"^\tmiddle_of_room_pos = spawnPos\.x - ([\d.]+)", "room middle"),
        "HOVER_HEIGHT": grab(boss, r"^\toff_floor_pos = spawnPos\.y - ([\d.]+)", "hover height"),
        "WALL_HEIGHT": grab(boss, r"^\t\t\t\t\t\tif position\.y > spawnPos\.y - ([\d.]+):", "wall height"),
        "WALL_RIGHT_OFFSET": grab(boss, r"position\.x = middle_of_room_pos \+ ([\d.]+)", "wall right"),
        "WALL_LEFT_OFFSET": grab(boss, r"position\.x = middle_of_room_pos - ([\d.]+)\n\t\t\t\t\t\t_show_boss", "wall left"),
        "RUN_IN_X": grab(level, r"player\.position\.x > (-?[\d.]+) and not running_into_boss_place", "run in"),
        "WARNING_X": grab(level, r"player\.position\.x >= (-?[\d.]+) and not boss_scene_ended", "warning"),
        "ALREADY_DEFEATED_X": grab(level, r"fire_level_complete and player\.position\.x >= (-?[\d.]+)", "defeated"),
        "DOOR_WALL_X": wall_x, "DOOR_WALL_Y": wall_y,
        "HURT_BOX_RADIUS": scalar(boss_capsule, "radius"), "HURT_BOX_HEIGHT": scalar(boss_capsule, "height"),
        "HURT_BOX_SCALE": 0.71,
    }
    consts.update({f"TIMER_{re.sub(r'(?<!^)(?=[A-Z])', '_', k).upper()}": v for k, v in timer.items()})
    consts["BABY_DELAY_1"] = timer["spawnBaby1Timer"]
    consts["BABY_DELAY_2"] = timer["spawnBaby2Timer"]
    lines = [f"constexpr float FB_{k} = {v:.6f}f;" for k, v in consts.items()]
    lines.append(f"constexpr float FB_LAVA_TIMES[{len(lava_times)}] = {{ " + ", ".join(f"{v:.6f}f" for v in lava_times) + " };")
    lines.append(f"constexpr float FB_LAVA_Y[{len(lava_y)}] = {{ " + ", ".join(f"{v:.6f}f" for v in lava_y) + " };")
    lines.append(f"constexpr float FB_LAVA_SHAKES[{len(shake_times)}] = {{ " + ", ".join(f"{v:.6f}f" for v in shake_times) + " };")
    lines.append(f"constexpr int FB_LAVA_FX_COUNT = {LAVA_FX_COUNT};")
    lines.append(f"constexpr float FB_LAVA_FX_STEP = {LAVA_FX_STEP}.0f;")
    lines.append(f"constexpr float FB_LAVA_FX_Y = {LAVA_FX_Y}.0f;")
    lines.append(f"constexpr int FB_SHOT_TYPE_COUNT = {len(shot_types)};")
    lines.append("// Shot velocity as a factor of FB_SHOT_SPEED: x is multiplied by the shooter's facing, y points down.")
    rows = ",\n".join(f"    {{ {x:.6f}f, {y:.6f}f }}" for x, y in shot_types)
    lines.append("constexpr float FB_SHOT_TYPES[FB_SHOT_TYPE_COUNT][2] = {\n" + rows + "\n};")
    return "\n".join(lines)

def normalize(image):
    px = list(image.getdata())
    peaks = [max((p[c] for p in px if p[3] > 0), default=0) for c in range(3)]
    out = [(0, 0, 0, 0) if a == 0 else tuple(min(255, round(v * 255.0 / peaks[c])) if peaks[c] else 0
                                             for c, v in enumerate((r, g, b))) + (a,)
           for r, g, b, a in px]
    result = image.copy()
    result.putdata(out)
    return result

def boost(tile, factors):
    r, g, b, a = tile.split()
    return Image.merge("RGBA", tuple(ch.point(lambda v, k=k: min(255, round(v * k)))
                                     for ch, k in zip((r, g, b), factors)) + (a,))

def scale(image, factor):
    r, g, b, a = image.split()
    lut = [min(255, round(v * factor)) for v in range(256)]
    return Image.merge("RGBA", (r.point(lut), g.point(lut), b.point(lut), a))

def pack_mouth(atlas, frames, animations):
    """Pack the mouth blink, which sits in a second SpriteFrames of the boss scene."""
    scene = (SOURCE / "scenes/Enemies/Fire_Boss/fire_boss.tscn").read_text(encoding="utf-8")
    parts = sections(scene)
    regions = {re.search(r'id="([^"]+)"', n)[1]: tuple(map(int, re.search(r"region = Rect2\(([^)]+)\)", b)[1].split(", ")))
               for n, b in parts if n.startswith('sub_resource type="AtlasTexture"')}
    body = next(b for n, b in parts if 'id="SpriteFrames_1i5pn"' in n)
    clip = re.search(r'"frames": \[(.*?)\],\s*"loop": (\w+),\s*"name": &"default",\s*"speed": ([\d.]+)', body, re.S)
    with Image.open(SPRITES / "Enemies/fire_boss/FireBossMouth.png") as src:
        sheet = src.convert("RGBA")
    start = len(frames)
    for duration, texture in re.findall(r'"duration": ([\d.]+),\s*"texture": (?:SubResource\("([^"]+)"\)|null)', clip[1]):
        index = -1
        if texture:
            x, y, w, h = regions[texture]
            index = atlas.add(sheet.crop((x, y, x + w, y + h)))
        frames.append((index, max(1, round(float(duration) * 60 / float(clip[3]))), 0, 0))
    animations.append(("FB_MOUTH", start, len(frames) - start, int(clip[2] in ("true", "1"))))

def main():
    atlas = BossAtlas()
    frames, animations = pack_animations(atlas, ANIMATIONS, trim=True)
    pack_mouth(atlas, frames, animations)

    fb = SPRITES / "Enemies/fire_boss"
    with Image.open(fb / "fireTank.png") as src:
        tank_rect = atlas.add(src.convert("RGBA"))
    part_rects = []
    for name in BROKEN_PARTS:
        with Image.open(fb / f"{name}.png") as src:
            part_rects.append(atlas.add(src.convert("RGBA")))
    with Image.open(SPRITES / "Enemies/vile/fireTrail.png") as src:
        trail_rect = atlas.add(scale(src.convert("RGBA"), PARTICLE_GLOW))
    particle_rects = []
    for name in LAVA_PARTICLES:
        with Image.open(SPRITES / f"Map/FireLevel/{name}.png") as src:
            particle_rects.append(atlas.add(scale(src.convert("RGBA"), PARTICLE_GLOW)))

    bars = SPRITES / "Menus/HealthBars"
    with Image.open(bars / "emptyBossBar.png") as src:
        bar_rect = atlas.add(src.convert("RGBA"))
    with Image.open(bars / "oneHealthAnimated.png") as src:
        pip_rect = atlas.add(src.convert("RGBA").crop((0, 0, 8, 3)))
    with Image.open(bars / "oneHealthAnimated2.png") as src:
        pip2_rect = atlas.add(src.convert("RGBA").crop((0, 0, 8, 3)))

    cells = lava_cells()
    tile_anims = {}
    lava_frames = []
    with Image.open(SPRITES / "Map/FireLevel/tileset.png") as src:
        tileset = src.convert("RGBA")
    for ax, ay in sorted({(ax, ay) for _, _, _, ax, ay, _ in cells}):
        count, ticks = (3, 12) if ax == 0 else (4, 18)
        start = len(lava_frames)
        for i in range(count):
            box = ((ax + i) * LAVA_TILE, ay * LAVA_TILE, (ax + i + 1) * LAVA_TILE, (ay + 1) * LAVA_TILE)
            tile = tileset.crop(box)
            if ax == 0:
                factors = LAVA_CREST_BOOST if ay <= 18 else LAVA_BODY_BOOST
                tile = boost(tile, factors)
            lava_frames.append(atlas.add(tile))
        tile_anims[(ax, ay)] = (start, count, ticks)
    cell_rows = [(layer, x, y, *tile_anims[(ax, ay)], flip) for layer, x, y, ax, ay, flip in cells]

    atlas.layout()
    output = ROOT / "romfs/boss_fire.t3x"
    header = ROOT / "generated/boss_fire_data.h"
    output.parent.mkdir(exist_ok=True)
    header.parent.mkdir(exist_ok=True)

    names = "\n".join(f"    {name}," for name, *_ in animations)
    header.write_text(f"""// Generated by tools/make_fire_boss_assets.py.
#pragma once

{encounter_metadata()}

constexpr int FB_ATLAS_SIZE = {ATLAS_SIZE};
constexpr int FB_TANK_RECT = {tank_rect};
constexpr int FB_PART_RECTS[{len(part_rects)}] = {{ {", ".join(map(str, part_rects))} }};
constexpr int FB_TRAIL_RECT = {trail_rect};
constexpr int FB_PARTICLE_RECTS[{len(particle_rects)}] = {{ {", ".join(map(str, particle_rects))} }};
constexpr int FB_BAR_RECT = {bar_rect};
constexpr int FB_PIP_RECT = {pip_rect};
constexpr int FB_PIP2_RECT = {pip2_rect};
constexpr int FB_LAVA_TILE = {LAVA_TILE};
enum FireBossAnim {{
{names}
}};
struct FireBossRect {{ int x, y, w, h; }};
struct FireBossFrame {{ int rect, ticks, centerX2, centerY2; }};
struct FireBossClip {{ int start, count; bool loop; }};
// One cell of the RisingLava tile layers: layer 0 is Lava2, layer 1 is Lava; x and y are in tiles;
// flip bit 0 = flip_h, bit 1 = flip_v (from Godot tile_map_data alt flags).
struct FireBossLavaCell {{ int layer, x, y, first, count, ticks, flip; }};

static constexpr FireBossRect fireBossRects[] = {{
{table_rows(atlas.rects)}
}};
static constexpr FireBossFrame fireBossFrames[] = {{
{table_rows(frames)}
}};
static constexpr FireBossClip fireBossClips[] = {{
{table_rows(row[1:] for row in animations)}
}};
static constexpr int fireBossLavaFrames[] = {{ {", ".join(map(str, lava_frames))} }};
static constexpr FireBossLavaCell fireBossLavaCells[] = {{
{table_rows(cell_rows)}
}};
""", encoding="utf-8")

    tex3ds = find_tex3ds(find_devkitpro())
    _, _, level_nodes = godot.parse(LEVEL)
    ambient_energy = float(level_nodes["AmbientLight"].props["energy"])
    with TemporaryDirectory() as temp:
        image = Path(temp) / "boss_fire.png"
        baked = atlas.image.copy()
        fragment_rects = [tank_rect, *part_rects]
        fragments = light_enemy_fragments((atlas.images[i] for i in fragment_rects), ambient_energy)
        for index, fragment in zip(fragment_rects, fragments, strict=True):
            baked.paste(fragment, atlas.rects[index][:2])
        baked.save(image)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(image)], check=True)

    print(f"Fire boss atlas: {ATLAS_SIZE}x{ATLAS_SIZE} RGBA5551, "
          f"{output.stat().st_size:,} bytes on disk, {ATLAS_SIZE * ATLAS_SIZE * 2:,} bytes in VRAM, "
          f"{len(atlas.rects)} rects, {len(frames)} frames, {len(cell_rows)} lava cells")

if __name__ == "__main__":
    main()
