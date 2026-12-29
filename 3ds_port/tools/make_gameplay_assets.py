"""Pack the Intro Stage combat sprites and extract its enemy placements."""

import math
import re
import subprocess
from decimal import Decimal
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

import audit_godot_stage as godot
from ambient_palette import bake_ambient
from make_stage_assets import find_devkitpro, find_tex3ds
from sprite_lighting import bake_broken_part_frames, bake_sprite_frames, scene_light


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT.parent / "Regenesisresources"
ATLAS_SIZE = 512
HUD_MAX_HP = 16
ENEMY_TYPES = {
    "phunter": "ENEMY_PHUNTER", "spiky": "ENEMY_SPIKY", "telly": "ENEMY_TELLY",
    "balldevoux": "ENEMY_BALL_DE_VOUX", "smasher": "ENEMY_SMASHER",
    "pusher": "ENEMY_PUSHER", "citystormer": "ENEMY_CITY_STORMER", "birdy": "ENEMY_BIRDY",
}
EXISTING_ENEMIES = {"ENEMY_PHUNTER", "ENEMY_SPIKY", "ENEMY_TELLY"}
ANIMATIONS = {
    "scenes/Enemies/phunter.tscn": {
        "idle": "PHUNTER_IDLE", "run": "PHUNTER_RUN",
        "shoot": "PHUNTER_SHOOT", "dying": "PHUNTER_HURT", "dyingSaber": "PHUNTER_DYING_SABER",
    },
    "scenes/Enemies/spiky.tscn": {"default": "SPIKY_ROLL", "dying": "SPIKY_DYING"},
    "scenes/Enemies/telly.tscn": {"idle": "TELLY_FLY"},
    "scenes/FX/hunter_shot.tscn": {"default": "HUNTER_SHOT", "hit": "HUNTER_SHOT_HIT"},
    "scenes/FX/enemy_explosion.tscn": {"default": "ENEMY_EXPLOSION"},
    "scenes/Menu/health_bar.tscn": {"default": "HUD_PIP"},
}
EXTRA_ANIMATIONS = {
    "scenes/Enemies/ball_de_voux.tscn": {
        "walking": "BALL_DE_VOUX_WALK", "turning": "BALL_DE_VOUX_TURN",
    },
    "scenes/Enemies/pusher.tscn": {"idle": "PUSHER_WALK"},
    "scenes/Enemies/smasher.tscn": {
        "idle": "SMASHER_IDLE", "smashing": "SMASHER_ATTACK",
        "vulnerable": "SMASHER_VULNERABLE", "dying": "SMASHER_DYING", "dyingSaber": "SMASHER_DYING_SABER",
    },
    "scenes/Enemies/city_stormer.tscn": {
        "idle": "CITY_STORMER_IDLE", "straightLowShot": "CITY_STORMER_LOW_SHOT",
        "straightHighShot": "CITY_STORMER_HIGH_SHOT", "upShot": "CITY_STORMER_UP_SHOT",
        "default": "CITY_STORMER_JET",
    },
    "scenes/Enemies/birdy.tscn": {"idle": "BIRDY_IDLE", "flying": "BIRDY_FLY"},
    "scenes/FX/copter_shot.tscn": {"idle": "COPTER_BOMB_IDLE", "countDown": "COPTER_BOMB_COUNTDOWN"},
}


def sections(scene):
    return re.findall(r"^\[([^\n]+)\]\n([\s\S]*?)(?=^\[|\Z)", scene, re.M)


class Atlas:
    def __init__(self):
        self.image = Image.new("RGBA", (ATLAS_SIZE, ATLAS_SIZE))
        self.rects = []
        self.indices = {}
        self.x = self.y = self.row_height = 0

    def add(self, image):
        w, h = image.size
        key = (image.size, image.tobytes())
        if key in self.indices:
            return self.indices[key]
        if self.x + w > ATLAS_SIZE:
            self.x = 0
            self.y += self.row_height
            self.row_height = 0
        if w > ATLAS_SIZE or self.y + h > ATLAS_SIZE:
            raise ValueError("Gameplay sprites exceed the 512x512 atlas")
        index = len(self.rects)
        self.indices[key] = index
        self.rects.append((self.x, self.y, w, h))
        self.image.paste(image, (self.x, self.y))
        self.x += w
        self.row_height = max(self.row_height, h)
        return index


def health_frame():
    folder = SOURCE / "assets/sprites/Menus/HealthBars"
    with Image.open(folder / "emptyHealthBar.png") as src:
        body = src.convert("RGBA")
    with Image.open(folder / "emptyHealthBarTop.png") as src:
        cap = src.convert("RGBA")

    # Match the relative offsets in health_bar.tscn, including the X emblem
    # built into the bottom of the frame and the dark trough behind the pips.
    frame = Image.new("RGBA", (body.width, body.height + 5))
    frame.paste((24, 24, 24, 255), (10, 5, 20, 38))
    frame.alpha_composite(body, (0, 5))
    frame.alpha_composite(cap, (8, 0))
    frame.paste((248, 248, 248, 255), (19, 34, 20, 37))
    return frame


def pack_animations(atlas, scenes, trim=False, *, ticks_per_second=60, cumulative_timing=(), transform=None,
                    canvas_margins=()):
    images = {}
    steps = []
    animations = []
    for path, wanted in scenes.items():
        resources = {}
        rectangles = {}
        found = set()
        for name, body in sections((SOURCE / path).read_text(encoding="utf-8")):
            if name.startswith('ext_resource type="Texture2D"'):
                asset, key = re.search(r'path="res://([^"]+)" id="([^"]+)"', name).groups()
                resources[key] = asset
            elif name.startswith('sub_resource type="AtlasTexture"'):
                key = re.search(r'id="([^"]+)"', name)[1]
                asset = resources[re.search(r'atlas = ExtResource\("([^"]+)"\)', body)[1]]
                rect = tuple(map(int, re.search(r'region = Rect2\(([^)]+)\)', body)[1].split(", ")))
                margin = re.search(r'^margin = Rect2\(([^)]+)\)', body, re.M) if path in canvas_margins else None
                margins = tuple(map(int, margin[1].split(", "))) if margin else (0, 0, 0, 0)
                rectangles[key] = (asset, rect, margins)
            elif name.startswith('sub_resource type="SpriteFrames"') or name == "resource":
                resource_id = re.search(r'id="([^"]+)"', name)[1] if name != "resource" else ""

                for frames, loop, anim, speed in re.findall(
                    r'"frames": \[(.*?)\],\s*"loop": ([012]),\s*"name": &"([^"]+)",\s*"speed": ([\d.]+)',
                    body, re.S,
                ):
                    # Multiple SpriteFrames resources in a scene can have the same clip name.
                    key = (resource_id, anim) if (resource_id, anim) in wanted else anim
                    if key not in wanted or key in found:
                        continue
                    found.add(key)
                    start = len(steps)
                    elapsed_ticks = emitted_ticks = 0
                    for frame_index, (duration, texture) in enumerate(re.findall(
                        r'"duration": ([\d.]+),\s*"texture": (?:SubResource\("([^"]+)"\)|null)',
                        frames,
                    )):
                        index = -1
                        center_x2 = center_y2 = 0
                        if texture:
                            asset, (x, y, w, h), (mx, my, mw, mh) = rectangles[texture]
                            if asset not in images:
                                with Image.open(SOURCE / asset) as src:
                                    images[asset] = src.convert("RGBA")
                            image = images[asset]
                            if x < 0 or y < 0 or x + w > image.width or y + h > image.height:
                                raise ValueError(f"Sprite region outside {asset}")
                            frame = image.crop((x, y, x + w, y + h))
                            if transform is not None:
                                frame = transform(path, key, frame_index, frame)
                            if trim:
                                bounds = frame.getchannel("A").getbbox()
                                if bounds is not None:
                                    left, top, right, bottom = bounds
                                    center_x2 = left + right - w
                                    center_y2 = top + bottom - h
                                    frame = frame.crop(bounds)
                            center_x2 += 2 * mx - mw
                            center_y2 += 2 * my - mh
                            index = atlas.add(frame)
                        exact_ticks = float(duration) * ticks_per_second / float(speed)
                        if path in cumulative_timing:
                            # Round frame boundaries so long attacks do not accumulate drift.
                            elapsed_ticks += exact_ticks
                            ticks = max(1, round(elapsed_ticks) - emitted_ticks)
                            emitted_ticks += ticks
                        else:
                            ticks = max(1, round(exact_ticks))
                        steps.append((index, ticks, center_x2, center_y2))
                    if len(steps) == start:
                        raise ValueError(f"Animation {anim} in {path} has no frames")
                    animations.append((wanted[key], start, len(steps) - start, int(loop)))
        if found != wanted.keys():
            raise ValueError(f"Missing animations in {path}: {wanted.keys() - found}")
    return steps, animations


def extract_spawns(scene_sections):
    script = (SOURCE / "scripts/Levels/intro_level.gd").read_text(encoding="utf-8")
    spawner = script.split("func _spawner(", 1)[1].split("\nfunc ", 1)[0]
    types = {}
    branches = list(re.finditer(r'^\t\t(\d+(?:, \d+)*):', spawner, re.M))
    for i, branch in enumerate(branches):
        end = branches[i + 1].start() if i + 1 < len(branches) else len(spawner)
        call = re.search(r'Enemies\.spawn_enemy\([^\n]*"([^"]+)", self\)', spawner[branch.end():end])
        if not call:
            continue
        enemy = call[1]
        if enemy in ENEMY_TYPES:
            for index in branch[1].split(", "):
                types[int(index)] = ENEMY_TYPES[enemy]
        # The unused Metall branch has no marker in the scene.
        elif enemy != "metall" or branch[1] != "99":
            raise ValueError(f"Unported Intro Stage enemy {enemy} at markers {branch[1]}")
    if set(types.values()) != set(ENEMY_TYPES.values()):
        raise ValueError("The Intro Stage script is missing a selected enemy type")

    markers = {}
    for name, body in scene_sections:
        node = re.match(r'node name="SpawnPoint(\d+)" type="Marker2D" parent="SpawnPoints"', name)
        if node:
            coords = re.search(r'^position = Vector2\(([-\d]+), ([-\d]+)\)', body, re.M)
            if coords:
                markers[int(node[1])] = tuple(map(int, coords.groups()))
    missing = types.keys() - markers.keys()
    if missing:
        raise ValueError(f"Intro Stage is missing enemy markers: {sorted(missing)}")
    if markers.keys() - types.keys():
        raise ValueError(f"Unmapped Intro Stage markers: {sorted(markers.keys() - types.keys())}")
    opening = re.search(r"^func _spawn_intro_enemies\(\):\s*for i in range\((\d+), (\d+)\):",
                        script, re.M)
    if not opening:
        raise ValueError("Missing the Intro Stage opening spawn range")
    opening_markers = range(*map(int, opening.groups()))
    if any(types.get(index) != ENEMY_TYPES["phunter"] for index in opening_markers):
        raise ValueError("Expected Phunters at all Intro Stage opening markers")
    order = sorted(types, key=lambda index: (types[index] not in EXISTING_ENEMIES, index))
    return [(types[index], *markers[index], int(index in opening_markers)) for index in order]


def spawn_rows(spawns):
    """EnemySpawn rows: type, x, y, dir (0 = face X), opening."""
    return "\n".join(
        f"    {{ {kind}, {x}.0f, {y}.0f, 0, {'true' if opening else 'false'} }},"
        for kind, x, y, opening in spawns)


def scene_vector(body, key, kind, default=None):
    match = re.search(rf"^{key} = {kind}\(([^)]+)\)", body, re.M)
    if match:
        return tuple(map(float, match[1].split(",")))
    if default is not None:
        return default
    raise ValueError(f"Missing {key} in Intro Stage scene data")


def rect_edges(x, y, w, h):
    return x, y, x + w, y + h


def extract_progression(scene_sections):
    zones = []
    highway_zone = None
    hazards = {}
    shapes = {}
    hazard_nodes = []
    for name, body in scene_sections:
        if name.startswith('sub_resource type="RectangleShape2D"'):
            shapes[re.search(r'id="([^"]+)"', name)[1]] = scene_vector(body, "size", "Vector2")

        zone = re.match(r'node name="([^"]+)" type="Node2D" parent="CameraZones"', name)
        if zone and not re.search(r"^enabled = false$", body, re.M):
            x, y = scene_vector(body, "position", "Vector2", (0, 0))
            activation = scene_vector(body, "activation_rect", "Rect2")
            limits = scene_vector(body, "limit_rect", "Rect2")
            if zone[1] == "CameraZoneNode2":
                highway_zone = len(zones)
            zones.append((rect_edges(x + activation[0], y + activation[1], *activation[2:]),
                          rect_edges(x + limits[0], y + limits[1], *limits[2:])))

        hazard = re.match(r'node name="([^"]+)" parent="InstantDeath".*groups=\["instantdeath"\]', name)
        if hazard:
            hazards[hazard[1]] = (
                scene_vector(body, "position", "Vector2", (0, 0)),
                scene_vector(body, "scale", "Vector2", (1, 1)),
            )
        shape_node = re.match(r'node name="[^"]+" parent="InstantDeath/([^/"]+)/Damage"', name)
        if shape_node and 'shape = SubResource("' in body:
            hazard_nodes.append((shape_node[1], body))

    kill_rects = []
    for parent, body in hazard_nodes:
        (x, y), (sx, sy) = hazards[parent]
        dx, dy = scene_vector(body, "position", "Vector2", (0, 0))
        shape_id = re.search(r'^shape = SubResource\("([^"]+)"\)', body, re.M)[1]
        w, h = shapes[shape_id]
        kill_rects.append(rect_edges(x + (dx - w / 2) * sx, y + (dy - h / 2) * sy,
                                     w * sx, h * sy))

    if highway_zone is None or not kill_rects:
        raise ValueError("Missing Intro Stage highway zone or InstantDeath bounds")
    return zones, highway_zone, kill_rects


def enemy_base_debris():
    base = (SOURCE / "scripts/Enemies/enemy_base.gd").read_text(encoding="utf-8")
    burst = base.split("func _create_broken_parts():", 1)[1].split("\nfunc ", 1)[0]
    return re.findall(
        r'_create_broken_part\(global_position \+ Vector2\((-?\d+), (-?\d+)\) '
        r'\+ adjustment_pos, (-?1), (broken_part\d+|"res://[^"]+")\)', burst,
    )


def pack_standard_debris(atlas):
    rows = []
    for x, y, direction, texture in enemy_base_debris():
        if texture.startswith('"res://'):
            with Image.open(SOURCE / texture[7:-1]) as image:
                rect = atlas.add(image.convert("RGBA"))
            rows.append((rect, int(x), int(y), int(direction)))
    assert len(rows) == 6
    return rows


def pack_debris(atlas, enemies, rect_offset=0):
    parts = [part for part in enemy_base_debris() if part[3].startswith("broken_part")]
    sheets = {}
    for enemy in enemies:
        script = (SOURCE / f"scripts/Enemies/{enemy}.gd").read_text(encoding="utf-8")
        textures = dict(re.findall(r'^\s*(broken_part\d+) = "res://([^"]+)"', script, re.M))
        if not textures or not parts:
            raise ValueError(f"Missing debris assets for {enemy}")

        rows = []
        for x, y, direction, source in parts:
            asset = textures.get(source)
            if asset:
                with Image.open(SOURCE / asset) as image:
                    rect = atlas.add(image.convert("RGBA"))
                rows.append((rect + rect_offset, int(x), int(y), int(direction)))
        sheets[enemy] = rows
    return sheets


def pack_health_frames(atlas, steps, animations):
    start, count = next((start, count) for name, start, count, _ in animations if name == "HUD_PIP")
    base = health_frame()
    rows = []
    for index, *_ in steps[start:start + count]:
        x, y, w, _ = atlas.rects[index]
        pip = atlas.image.crop((x, y + 1, x + w, y + 2))
        frame = base.copy()
        row = [atlas.add(frame)]
        for hp in range(1, HUD_MAX_HP + 1):
            frame.alpha_composite(pip, (11, 35 - 2 * (hp - 1)))
            row.append(atlas.add(frame))
        rows.append(row)
    return rows


def table_rows(rows):
    return "\n".join("    { " + ", ".join(map(str, row)) + " }," for row in rows)


def pack_pickup_frames(atlas):
    # Same order as PickupKind. Zero's life is already in zero_fx.t3x.
    rows = []
    for name in ("small_energy", "large_energy", "weapon_small_energy",
                 "weapon_large_energy", "extra_life"):
        path = f"scenes/Items/{name}.tscn"
        _, _, nodes = godot.parse(SOURCE / path)
        sprite = nodes["AnimatedSprite2D"]
        resource = sprite.props["sprite_frames"].split('"')[1]
        clips = {(resource, "flashing"): "flashing"}
        if name != "extra_life":
            clips[(resource, "opening")] = "opening"
        steps, animations = pack_animations(atlas, {path: clips})
        frames = {clip: [step[0] for step in steps[start:start + count]]
                  for clip, start, count, _ in animations}
        flashing = frames["flashing"]
        assert len(flashing) in (2, 3) and all(step[0] >= 0 for step in steps), path
        opening, = frames.get("opening", flashing[:1])
        scene = (SOURCE / path).read_text(encoding="utf-8")
        fps = int(float(re.search(r'"name": &"flashing",\s*"speed": ([\d.]+)', scene)[1]))
        _, y = godot.vec(sprite, "position")
        rows.append((opening, flashing, fps, round(y)))
    return rows


def pack_item_frames(atlas):
    """Heart Tank and Chip: 4 flashing frames of 16x16 each (heart.tscn, chip.tscn, 8 fps)."""
    rows = []
    for name in ("heart", "chips"):
        with Image.open(SOURCE / f"assets/sprites/Items/{name}.png") as src:
            sheet = src.convert("RGBA")
        rows.append([atlas.add(sheet.crop((i * 16, 0, i * 16 + 16, 16))) for i in range(4)])
    with Image.open(SOURCE / "assets/sprites/Items/eTank.png") as src:
        sheet = src.convert("RGBA")
    # etank.tscn: two 20x19 "flashing" frames.
    rows.append([atlas.add(sheet.crop((i * 20, 0, i * 20 + 20, 19))) for i in range(2)])
    return rows


# The colours of the energy pips of every weapon (weapon_bar.gd _update_colors), in the order of
# WeaponId after the buster: the shader swaps the three flat colours of oneAmmoAnimated.png.
WEAPON_BAR_PALETTES = (
    ("air", ("#e200cf", "#f3b4ff", "#f4f0ff")),
    ("fire", ("#a70016", "#ff2f37", "#ffc6c3")),
    ("train", ("#ae8100", "#f6ca00", "#fff4bc")),
    ("water", ("#00a365", "#00f688", "#d6ffe2")),
    ("snow", ("#5c7bff", "#bccdff", "#eef3ff")),
    ("desert", ("#516cff", "#a8a8fc", "#edf3ff")),
    ("space", ("#b840ff", "#e7bbff", "#f4f0ff")),
    ("swamp", ("#699b00", "#a4e800", "#dfffc7")),
)
WEAPON_BAR_TARGETS = ((210, 162, 0), (248, 192, 0), (248, 248, 248))


def colour_swap(image, targets, replacements):
    """The colour_swap_weapon_bar.gdshader of the original, on a flat palette."""
    pixels = image.load()
    for y in range(image.height):
        for x in range(image.width):
            red, green, blue, alpha = pixels[x, y]
            for target, replacement in zip(targets, replacements):
                if (red, green, blue) == target:
                    pixels[x, y] = (*replacement, alpha)
                    break
    return image


def pack_weapon_bar(atlas):
    """The weapon bar of the HUD (weapon_bar.tscn): the empty tube, the four frames of an
    energy pip in the colours of every weapon, and the icon of every weapon."""
    folder = SOURCE / "assets/sprites/Menus/HealthBars"
    with Image.open(folder / "emptyWeaponBar.png") as src:
        tube = atlas.add(src.convert("RGBA"))
    with Image.open(folder / "oneAmmoAnimated.png") as src:
        pips = src.convert("RGBA")
    # oneAmmoAnimated.png holds the four frames of the flash of a pip side by side; the last
    # one (the leftmost) is the steady colour the bar keeps.
    frames = [pips.crop((8 * i, 0, 8 * i + 8, 3)) for i in (3, 2, 1, 0)]
    ammo = [[-1] * 4]
    icons = [-1]
    for name, palette in WEAPON_BAR_PALETTES:
        colours = tuple(tuple(int(value[i:i + 2], 16) for i in (1, 3, 5)) for value in palette)
        ammo.append([atlas.add(colour_swap(frame.copy(), WEAPON_BAR_TARGETS, colours))
                     for frame in frames])
        with Image.open(SOURCE / f"assets/sprites/Player/WeaponWheel/WeaponBar/{name}.png") as src:
            icons.append(atlas.add(src.convert("RGBA")))
    return tube, ammo, icons


# The empty bar is cut at this row; the rows around it are a straight tube that can repeat.
HUD_FILL_ROW = 20


def pack_hud_extras(atlas, steps, animations, hud_frames):
    """What the HUD needs to grow with Heart Tanks and to show the lives: one 8x1 pip per
    animation frame, the ten life digits (healthBarNumbers.png, 4x6 cells)."""
    start, count = next((s, c) for name, s, c, _ in animations if name == "HUD_PIP")
    pips = []
    for index, *_ in steps[start:start + count]:
        x, y, w, _ = atlas.rects[index]
        pips.append(atlas.add(atlas.image.crop((x, y + 1, x + w, y + 2))))
    # The tube must be identical around the cut row, or the stretched row would show a seam.
    x, y, w, h = atlas.rects[hud_frames[0][0]]
    empty = atlas.image.crop((x, y, x + w, y + h))
    rows = {empty.crop((0, r, w, r + 1)).tobytes() for r in range(HUD_FILL_ROW - 4, HUD_FILL_ROW + 5)}
    if len(rows) != 1:
        raise ValueError("The health bar is not a straight tube around the fill row")
    with Image.open(SOURCE / "assets/sprites/Menus/HealthBars/healthBarNumbers.png") as src:
        numbers = src.convert("RGBA")
    digits = [atlas.add(numbers.crop((4 * (n % 4), 6 * (n // 4), 4 * (n % 4) + 4, 6 * (n // 4) + 6)))
              for n in range(10)]
    return pips, digits


def intro_ambient():
    _, _, intro = godot.parse(SOURCE / "scenes/Levels/intro_level.tscn")
    ambient = intro["AmbientLight"]
    assert ambient.props["blend_mode"] == "1"
    darkening = float(ambient.props["energy"])
    menu = (SOURCE / "scripts/Menu/menu_player.gd").read_text(encoding="utf-8")
    ambient_level, = set(map(float, re.findall(
        r'GameManager\.ambient_level = ([\d.]+)\s+TransitionScreen\.transition\("res://scenes/Levels/intro_level\.tscn"',
        menu)))
    return darkening, ambient_level


def intro_ball_lights():
    """Read Intro's ambient and the Ball De Voux lights that reach its sprite."""
    darkening, ambient_level = intro_ambient()
    return (1 - darkening, *ball_lights(ambient_level))


def ball_lights(ambient_level):
    exts, _, nodes = godot.parse(SOURCE / "scenes/Enemies/ball_de_voux.tscn")
    sprite = nodes["AnimatedSprite2D"]
    sprite_mask = int(sprite.props["light_mask"])
    lights = []
    for node in nodes.values():
        if node.type != "PointLight2D" or not int(node.props["range_item_cull_mask"]) & sprite_mask:
            continue
        assert node.props.get("blend_mode", "0") == "0"
        with Image.open(SOURCE / godot.res_path(node.props["texture"], exts)) as image:
            gradient = image.convert("RGBA")
        x, y = godot.vec(node, "position")
        scale = float(node.props["texture_scale"])
        r, g, b, a = map(float, node.props.get("color", "Color(1, 1, 1, 1)")[6:-1].split(","))
        energy = (float(node.props["energy"]) + ambient_level) * a
        lights.append((x, y, scale, gradient, (r * energy, g * energy, b * energy), node.name == "GlowLight"))
    return godot.vec(sprite, "position"), lights


def light_ball_frame(frame, cx2, cy2, flipped, ambient, sprite_origin, lights):
    """Keep the frame unflipped so the existing animation renderer can mirror it."""
    width, height = frame.size
    side = -1 if flipped else 1
    x0 = sprite_origin[0] + (cx2 - width) * 0.5 + 0.5
    y0 = sprite_origin[1] + (cy2 - height) * 0.5 + 0.5
    pixels = []
    for i, (r, g, b, alpha) in enumerate(frame.getdata()):
        if alpha == 0:
            pixels.append((0, 0, 0, 0))
            continue
        px, py = side * (x0 + i % width), y0 + i // width
        gain = [ambient] * 3
        for x, y, scale, gradient, intensities, follows_facing in lights:
            lx = x * side if follows_facing else x
            u = (px - lx) / (gradient.width * scale) + 0.5
            v = (py - y) / (gradient.height * scale) + 0.5
            if 0 <= u < 1 and 0 <= v < 1:
                *rgb, opacity = gradient.getpixel((int(u * gradient.width), int(v * gradient.height)))
                for channel, (value, intensity) in enumerate(zip(rgb, intensities)):
                    gain[channel] += value * opacity * intensity / (255 * 255)
        pixels.append(tuple(min(255, round(value * factor)) for value, factor in zip((r, g, b), gain)) + (alpha,))
    result = Image.new("RGBA", frame.size)
    result.putdata(pixels)
    return result


def append_intro_ball_appearance(extra, boxes, frames, steps, animations):
    """Add Intro's lit facings using the original pixels."""
    ambient, sprite_origin, lights = intro_ball_lights()
    for name, start, count, loop in tuple(animations):
        if name not in ("BALL_DE_VOUX_WALK", "BALL_DE_VOUX_TURN"):
            continue
        for facing, flip in (("LEFT", False), ("RIGHT", True)):
            animations.append((f"INTRO_LIT_{name}_{facing}", len(steps), count, loop))
            for rect, ticks, cx2, cy2 in steps[start:start + count]:
                frame = extra.image.crop(boxes[rect])
                steps.append((len(frames), ticks, cx2, cy2))
                frames.append(light_ball_frame(frame, cx2, cy2, flip, ambient, sprite_origin, lights))


def append_train_bomb_appearance(extra, boxes, frames, steps, animations):
    exts, _, bomb = godot.parse(SOURCE / "scenes/FX/copter_shot.tscn")
    _, _, train = godot.parse(SOURCE / "scenes/Levels/train_level.tscn")
    ambient_light = train["AmbientLight"]
    assert ambient_light.props["blend_mode"] == "1"
    ambient_energy = float(ambient_light.props["energy"])
    menu = (SOURCE / "scripts/Menu/stage_select.gd").read_text(encoding="utf-8")
    ambient_level = float(re.search(r"GameManager\.ambient_level = ([\d.]+)\s+if GameManager\.train_level_complete:", menu)[1])
    script = (SOURCE / "scripts/FX/copter_shot.gd").read_text(encoding="utf-8")
    initial, off, flash = map(float, re.findall(r"glow_light\.energy = ([\d.]+)", script))
    base_glow = float(bomb["GlowLight"].props.get("energy", 1))
    white = scene_light(SOURCE, exts, bomb, "SelfLight", energy_offset=ambient_level)
    for phase, strength in (("DIM", off), ("INITIAL", initial + ambient_level), ("FLASH", flash)):
        red = scene_light(SOURCE, exts, bomb, "GlowLight", energy_offset=strength - base_glow)
        append_train_bomb_frames(extra, boxes, frames, steps, animations, bomb, phase, (white, red), ambient_energy)
    append_train_bomb_frames(extra, boxes, frames, steps, animations, bomb, "UNLIT", (), 0)

    interval = Decimal(bomb["lightFlashTimer"].props["wait_time"])
    threshold = Decimal(re.search(r"light_flash_timer\.wait_time > ([\d.]+)", script)[1])
    decrement = Decimal(re.search(r"light_flash_timer\.wait_time -= ([\d.]+)", script)[1])
    toggles = []
    elapsed = 0
    while interval > threshold:
        elapsed += math.ceil(interval * 60)
        toggles.append(elapsed)
        interval -= decrement
    return toggles, math.ceil(interval * 60)


def append_train_bomb_frames(extra, boxes, frames, steps, animations, bomb, phase, lights, ambient):
    for name, start, count, loop in tuple(animations):
        if name not in ("COPTER_BOMB_IDLE", "COPTER_BOMB_COUNTDOWN"):
            continue
        if name == "COPTER_BOMB_IDLE" and phase in ("DIM", "FLASH"):
            continue
        animations.append((f"TRAIN_{name}_{phase}", len(steps), count, loop))
        for rect, ticks, cx2, cy2 in steps[start:start + count]:
            if rect < 0:
                steps.append((rect, ticks, cx2, cy2))
                continue
            frame = extra.image.crop(boxes[rect])
            lit = next(bake_sprite_frames([frame], bomb, "AnimatedSprite2D", lights,
                                          ambient_energy=ambient, placement=(cx2 / 2, cy2 / 2)))
            steps.append((len(frames), ticks, cx2, cy2))
            frames.append(lit)


def apply_intro_fragment_light(baked, atlas, fragment_rects, ambient_energy, ambient_level):
    rects = sorted(fragment_rects)
    boxes = [(x, y, x + w, y + h) for x, y, w, h in (atlas.rects[i] for i in rects)]
    frames = bake_broken_part_frames(SOURCE, (atlas.image.crop(box) for box in boxes),
                                     ambient_energy=ambient_energy, ambient_level=ambient_level)
    for box, frame in zip(boxes, frames, strict=True):
        baked.paste(frame, box[:2])


def pack_extra_appearance(extra, steps, animations, fragment_rects, ambient_energy, ambient_level):
    # Preserve the original logical indices and colors of the existing extra sprites.
    baked = bake_ambient(extra.image)
    apply_intro_fragment_light(baked, extra, fragment_rects, ambient_energy, ambient_level)
    boxes = [(x, y, x + w, y + h) for x, y, w, h in extra.rects]
    frames = [baked.crop(box) for box in boxes]
    append_intro_ball_appearance(extra, boxes, frames, steps, animations)
    flash_ticks, fast_ticks = append_train_bomb_appearance(extra, boxes, frames, steps, animations)
    # Pack taller sprites first and keep the logical rectangle indices used by existing clips.
    packed = Atlas()
    packed_indices = [0] * len(frames)
    for i in sorted(range(len(frames)), key=lambda i: (frames[i].height, frames[i].width), reverse=True):
        packed_indices[i] = packed.add(frames[i])
    extra.image = packed.image
    extra.rects = [packed.rects[i] for i in packed_indices]
    return flash_ticks, fast_ticks


def main():
    atlas = Atlas()
    steps, anims = pack_animations(atlas, ANIMATIONS)
    hud_frames = pack_health_frames(atlas, steps, anims)
    pickup_frames = pack_pickup_frames(atlas)
    heart_frames, chip_frames, etank_frames = pack_item_frames(atlas)
    weapon_bar, weapon_ammo, weapon_icons = pack_weapon_bar(atlas)
    hud_pips, life_digits = pack_hud_extras(atlas, steps, anims, hud_frames)
    debris = pack_debris(atlas, ("phunter", "spiky"))
    main_fragment_rects = {rect for table in debris.values() for rect, *_ in table}
    standard_debris = pack_standard_debris(atlas)
    debris["standardEnemy"] = standard_debris
    extra = Atlas()
    extra_rect_start = len(atlas.rects)
    extra_steps, extra_anims = pack_animations(extra, EXTRA_ANIMATIONS, trim=True)
    missile = SOURCE / "assets/sprites/Enemies/ganseki_carrier/missle.png"
    with Image.open(missile) as image:
        horizontal = image.convert("RGBA")
        for name, frame in (
            ("CITY_STORMER_MISSILE", horizontal),
            ("CITY_STORMER_MISSILE_DOWN", horizontal.transpose(Image.Transpose.ROTATE_90)),
            ("CITY_STORMER_MISSILE_UP", horizontal.transpose(Image.Transpose.ROTATE_270)),
        ):
            extra_anims.append((name, len(extra_steps), 1, 1))
            extra_steps.append((extra.add(frame), 1, 0, 0))
    extra_enemies = ("ball_de_voux", "pusher", "smasher", "city_stormer", "birdy")
    extra_debris = pack_debris(extra, extra_enemies, extra_rect_start)
    debris.update(extra_debris)
    smasher_claws = []
    for part in (7, 8):
        with Image.open(SOURCE / f"assets/sprites/Enemies/smasher/BrokenPart{part}.png") as image:
            smasher_claws.append(extra.add(image.convert("RGBA")) + extra_rect_start)
    extra_fragment_rects = {rect - extra_rect_start for table in extra_debris.values() for rect, *_ in table}
    extra_fragment_rects.update(rect - extra_rect_start for rect in smasher_claws)
    ambient_energy, ambient_level = intro_ambient()
    bomb_flash_ticks, bomb_fast_ticks = pack_extra_appearance(
        extra, extra_steps, extra_anims, extra_fragment_rects, ambient_energy, ambient_level)
    anims.extend((name, start + len(steps), count, loop) for name, start, count, loop in extra_anims)
    steps.extend((i + extra_rect_start if i >= 0 else -1, ticks, x2, y2)
                 for i, ticks, x2, y2 in extra_steps)
    scene = (SOURCE / "scenes/Levels/intro_level.tscn").read_text(encoding="utf-8")
    scene_sections = sections(scene)
    spawns = extract_spawns(scene_sections)
    zones, highway_zone, kill_rects = extract_progression(scene_sections)
    output = ROOT / "romfs/gameplay_sheet.t3x"
    extra_output = ROOT / "romfs/enemies_extra.t3x"
    generated = ROOT / "generated"
    output.parent.mkdir(parents=True, exist_ok=True)
    generated.mkdir(parents=True, exist_ok=True)

    # HUD and collectible sprites skip the Intro ambient darkening.
    hud_rects = {rect for row in hud_frames for rect in row}
    hud_rects.update(heart_frames + chip_frames + etank_frames + hud_pips + life_digits)
    for opening, flashing, _, _ in pickup_frames:
        hud_rects.update([opening, *flashing])
    hud_rects.update(rect for rect in [weapon_bar] + weapon_icons + [r for row in weapon_ammo for r in row]
                     if rect >= 0)
    for name, start, count, _ in anims:
        if name.startswith("HUD_"):
            hud_rects.update(rect for rect, *_ in steps[start:start + count])

    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory(prefix="intro_gameplay_") as directory:
        for sheet, target in ((atlas, output), (extra, extra_output)):
            png = Path(directory) / f"{target.stem}.png"
            image = bake_ambient(sheet.image) if sheet is atlas else sheet.image
            if sheet is atlas:
                apply_intro_fragment_light(image, atlas, main_fragment_rects, ambient_energy, ambient_level)
                for index in hud_rects | {rect for rect, *_ in standard_debris}:
                    x, y, w, h = atlas.rects[index]
                    image.paste(atlas.image.crop((x, y, x + w, y + h)), (x, y))
            image.save(png)
            subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(target), str(png)],
                           check=True)

    anim_ids = "\n".join(f"    {name}," for name, *_ in anims)
    debris_tables = "\n\n".join(
        f"static const GameplayDebrisPart {name}Debris[] =\n{{\n{table_rows(rows)}\n}};"
        for name, rows in debris.items()
    )
    pickup_rows = "\n".join(
        f"    {{ {opening}, {len(flashing)}, {fps}, {y}, {{ {', '.join(map(str, flashing))} }} }},"
        for opening, flashing, fps, y in pickup_frames
    )
    (generated / "gameplay_anims.h").write_text(f"""// Generated by tools/make_gameplay_assets.py.
#pragma once

#include "../source/game_state.h"

constexpr int GAMEPLAY_ATLAS_SIZE = {ATLAS_SIZE};
constexpr int GAMEPLAY_RECT_COUNT = {len(atlas.rects) + len(extra.rects)};
constexpr int ENEMIES_EXTRA_RECT_START = {extra_rect_start};
constexpr int HUD_MAX_HP = {HUD_MAX_HP};
constexpr int HUD_FILL_ROW = {HUD_FILL_ROW};
constexpr int TRAIN_BOMB_FLASH_TICKS[] = {{ {", ".join(map(str, bomb_flash_ticks))} }};
constexpr int TRAIN_BOMB_FAST_FLASH_TICKS = {bomb_fast_ticks};

struct GameplayRect {{ int x, y, w, h; }};
struct GameplayStep {{ int rect, ticks, centerX2, centerY2; }};
struct GameplayAnim {{ int start, count; bool loop; }};
struct GameplayDebrisPart {{ int rect, offsetX, offsetY, direction; }};

enum GameplayAnimId
{{
{anim_ids}
}};

static const GameplayRect gameplayRects[GAMEPLAY_RECT_COUNT] =
{{
{table_rows(atlas.rects + extra.rects)}
}};

static const GameplayStep gameplaySteps[] =
{{
{table_rows(steps)}
}};

static const GameplayAnim gameplayAnims[] =
{{
{table_rows(row[1:] for row in anims)}
}};

static const int gameplayHealthFrames[][{HUD_MAX_HP + 1}] =
{{
{table_rows(hud_frames)}
}};

struct GameplayPickupArt {{ int opening, count, fps, offsetY, flashing[3]; }};
static constexpr GameplayPickupArt gameplayPickupArt[] =
{{
{pickup_rows}
}};

// The weapon bar of the HUD (weapon_bar.tscn): the empty tube, the four frames of an energy pip
// in the colours of every weapon and the icon of every weapon, indexed by WeaponId.
static const int gameplayWeaponBarFrame = {weapon_bar};
static const int gameplayWeaponAmmoFrames[][4] =
{{
{table_rows(weapon_ammo)}
}};
static const int gameplayWeaponIconFrames[] = {{ {', '.join(map(str, weapon_icons))} }};

// Heart Tank and Chip, 4 flashing frames each.
static const int gameplayHeartFrames[4] = {{ {', '.join(map(str, heart_frames))} }};
static const int gameplayChipFrames[4] = {{ {', '.join(map(str, chip_frames))} }};
static const int gameplayEtankFrames[2] = {{ {', '.join(map(str, etank_frames))} }};

// One 8x1 pip per HUD_PIP frame, and the digits 0..9 of the lives counter.
static const int gameplayHudPips[] = {{ {', '.join(map(str, hud_pips))} }};
static const int gameplayLifeDigits[10] = {{ {', '.join(map(str, life_digits))} }};

{debris_tables}

static const int smasherClawRects[] = {{ {", ".join(map(str, smasher_claws))} }};
""", encoding="utf-8")

    def cpp_rect(rect):
        return "{ " + ", ".join(f"{value:.6f}f" for value in rect) + " }"

    zone_rows = "\n".join(
        f"    {{ {cpp_rect(activation)}, {cpp_rect(limits)} }},"
        for activation, limits in zones
    )
    kill_rows = "\n".join(f"    {cpp_rect(rect)}," for rect in kill_rects)
    (generated / "intro_progression.h").write_text(f"""// Generated by tools/make_gameplay_assets.py.
#pragma once

#include "../source/camera.h"

constexpr int INTRO_HIGHWAY_ZONE = {highway_zone};
static constexpr CameraZone introCameraZones[] =
{{
{zone_rows}
}};

static constexpr WorldRect introKillRects[] =
{{
{kill_rows}
}};
""", encoding="utf-8")

    (generated / "intro_enemies.h").write_text(f"""// Generated by tools/make_gameplay_assets.py.
#pragma once

#include "../source/enemy_types.h"

constexpr int INTRO_ENEMY_COUNT = {len(spawns)};

static const EnemySpawn introEnemySpawns[INTRO_ENEMY_COUNT] =
{{
{spawn_rows(spawns)}
}};
""", encoding="utf-8")
    print(f"Intro gameplay: {ATLAS_SIZE}x{ATLAS_SIZE} RGBA5551, "
          f"{output.stat().st_size:,} bytes packed, {len(spawns)} enemy spawns")
    print(f"Extra enemies: {ATLAS_SIZE}x{ATLAS_SIZE} RGBA5551, "
          f"{extra_output.stat().st_size:,} bytes packed")


if __name__ == "__main__":
    main()
