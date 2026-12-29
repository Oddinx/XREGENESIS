"""Pack the Fire Stage entities (gimmicks, hazards, doors, enemies) into one 512x512 sheet
and extract their placements from fire_level.tscn."""

import math
import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))

import audit_godot_stage as godot
from ambient_palette import bake_fire_display_curve
from box_assets import pack_box_hit_clip
from make_gameplay_assets import (ATLAS_SIZE, ROOT, SOURCE, Atlas, find_devkitpro, find_tex3ds,
                                  pack_animations, sections, table_rows)
from sprite_lighting import bake_broken_part_frames

SPRITES = SOURCE / "assets/sprites"
LEVEL = SOURCE / "scenes/Levels/fire_level.tscn"


def light_enemy_fragments(frames, ambient_energy):
    menu = (SOURCE / "scripts/Menu/stage_select.gd").read_text(encoding="utf-8")
    entry, = re.findall(r"ambient_level = ([\d.]+)\s+if GameManager\.fire_level_complete:", menu)
    return bake_broken_part_frames(SOURCE, frames, ambient_energy=ambient_energy, ambient_level=float(entry))


ANIMATIONS = {
    "scenes/Objects/disappearing_block_1type.tscn": {
        "appear": "FE_BLOCK_APPEAR", "disappear": "FE_BLOCK_DISAPPEAR",
        "idle": "FE_BLOCK_IDLE", "outOfTime": "FE_BLOCK_OUT",
    },
    "scenes/Objects/door.tscn": {
        ("SpriteFrames_rysus", "closed"): "FE_DOOR_CLOSE",
        ("SpriteFrames_rysus", "default"): "FE_DOOR_IDLE",
        ("SpriteFrames_rysus", "open"): "FE_DOOR_OPEN",
    },
    "scenes/Objects/large_box.tscn": {"default": "FE_BOX"},
    "scenes/Objects/destroyable_fire_platform.tscn": {"default": "FE_PLATFORM"},
    "scenes/Objects/moving_wall_right.tscn": {
        ("SpriteFrames_2r6d6", "default"): "FE_BIG_LIGHT",
        ("SpriteFrames_f8ebk", "default"): "FE_SMALL_LIGHT",
        ("SpriteFrames_v0hcf", "default"): "FE_SPRING",
    },
    "scenes/Enemies/metall.tscn": {
        ("SpriteFrames_i35wb", "exposed"): "FE_METALL_EXPOSED",
        ("SpriteFrames_i35wb", "hiding"): "FE_METALL_HIDING",
        ("SpriteFrames_i35wb", "unhiding"): "FE_METALL_UNHIDING",
        ("SpriteFrames_i35wb", "walking"): "FE_METALL_WALKING",
        ("SpriteFrames_g5pmp", "exposed"): "FE_METALL_BURNT_EXPOSED",
        ("SpriteFrames_g5pmp", "hiding"): "FE_METALL_BURNT_HIDING",
        ("SpriteFrames_g5pmp", "unhiding"): "FE_METALL_BURNT_UNHIDING",
        ("SpriteFrames_g5pmp", "walking"): "FE_METALL_BURNT_WALKING",
    },
    "scenes/Enemies/bar_waying.tscn": {
        "drop": "FE_BAR_DROP", "idleEnd": "FE_BAR_END", "idleStart": "FE_BAR_START",
    },
    "scenes/Enemies/flame_hoganmer.tscn": {
        "flame": "FE_HOGAN_FLAME", "idle": "FE_HOGAN_IDLE", "transition": "FE_HOGAN_TRANSITION",
    },
    "scenes/Enemies/ball_de_voux.tscn": {"turning": "FE_BALL_TURN", "walking": "FE_BALL_WALK"},
    "scenes/Enemies/wall_cannon.tscn": {"idle": "FE_CANNON_IDLE", "shooting": "FE_CANNON_SHOOT"},
    "scenes/FX/small_enemy_shot2.tscn": {"default": "FE_SHOT_CANNON", "hitWall": "FE_SHOT_CANNON_HIT"},
    "scenes/FX/small_enemy_shot.tscn": {"default": "FE_SHOT_METALL"},
    "scenes/Items/extra_life.tscn": {"flashing": "FE_EXTRA_LIFE"},
    "scenes/FX/fire_level/wall_light.tscn": {"default": "FE_WALL_LIGHT"},
}

ENEMY_TYPES = {"metall": "ENEMY_METALL", "cannon": "ENEMY_WALL_CANNON", "bar": "ENEMY_BAR_WAYING",
               "ball": "ENEMY_BALL_DE_VOUX", "spiky": "ENEMY_SPIKY", "hogan": "ENEMY_HOGANMER"}
SPAWN_MAP = {}
for index in (0, 1, 2, 30, 33):
    SPAWN_MAP[index] = ("metall", -1)
for index in (3, 4, 5, 6, 7, 8, 10, 37, 41):
    SPAWN_MAP[index] = ("cannon", -1)
for index in range(11, 20):
    SPAWN_MAP[index] = ("bar", -1)
for index in (22, 24, 25, 27, 28, 29, 32, 34, 35, 36):
    SPAWN_MAP[index] = ("ball", -1)
for index in (38, 39, 40):
    SPAWN_MAP[index] = ("spiky", 1)
for index in (20, 21, 31, 53):
    SPAWN_MAP[index] = ("hogan", -1)
for index in (9, 23, 26, 44, 45):
    SPAWN_MAP[index] = ("hogan", 1)

PERIOD = 16

# fire_level.gd: chip_spawn._spawn_chips(20, 40) and _spawn_heartpowerup_fire at SpawnPoint42.
CHIP_FIRST, CHIP_END = 20, 40
HEART_SPAWN = 42
HEART_MAVERICK = 1


class FitAtlas(Atlas):
    """Collects the sprites, then lays them out tallest first on shelves."""

    def __init__(self, width=ATLAS_SIZE, height=ATLAS_SIZE):
        super().__init__()
        self.width, self.height = width, height
        if self.image.size != (width, height):
            self.image = Image.new("RGBA", (width, height))
        self.images = []

    def add(self, image):
        key = (image.size, image.tobytes())
        if key in self.indices:
            return self.indices[key]
        index = len(self.images)
        self.indices[key] = index
        self.images.append(image)
        self.rects.append(None)
        return index

    def layout(self, padding=0):
        order = sorted(range(len(self.images)), key=lambda i: (-self.images[i].height, -self.images[i].width))
        x = y = padding
        row = 0
        for i in order:
            w, h = self.images[i].size
            if x + w + padding > self.width:
                x = padding
                y += row + padding
                row = 0
            if x + w + padding > self.width or y + h + padding > self.height:
                raise ValueError(f"Sprites exceed the {self.width}x{self.height} atlas")
            self.rects[i] = (x, y, w, h)
            self.image.paste(self.images[i], (x, y))
            x += w + padding
            row = max(row, h)
        self.y, self.row_height = y, row


def slice_periodic(atlas, path):
    """Split a wall sprite into a head, a repeated 16 px tile and a tail (verified lossless)."""
    with Image.open(SPRITES / path) as src:
        image = src.convert("RGBA")
    w, h = image.size
    columns = [image.crop((x, 0, x + 1, h)).tobytes() for x in range(w)]
    equal = [x + PERIOD < w and columns[x] == columns[x + PERIOD] for x in range(w)]
    best = (0, 0)
    start = None
    for x in range(w + 1):
        if x < w and equal[x]:
            if start is None:
                start = x
        elif start is not None:
            if x - start > best[1] - best[0]:
                best = (start, x)
            start = None
    a, e = best
    repeats = (e - a) // PERIOD
    if repeats < 2:
        raise ValueError(f"{path} has no periodic part")
    tile_end = a + repeats * PERIOD
    slices = []
    if a > 0:
        slices.append((atlas.add(image.crop((0, 0, a, h))), 0, 1))
    slices.append((atlas.add(image.crop((a, 0, a + PERIOD, h))), a, repeats))
    if tile_end < w:
        slices.append((atlas.add(image.crop((tile_end, 0, w, h))), tile_end, 1))
    rebuilt = Image.new("RGBA", (w, h))
    for rect, src_x, count in slices:
        piece = atlas.images[rect]
        rw = piece.width
        for i in range(count):
            rebuilt.paste(piece, (src_x + i * rw, 0))
    if rebuilt.tobytes() != image.tobytes():
        raise ValueError(f"{path} was not rebuilt exactly")
    return w, h, slices


def number(text):
    return float(text)


def vec(body, key):
    match = re.search(rf"^{key} = Vector2\(([^,]+), ([^)]+)\)", body, re.M)
    return (number(match[1]), number(match[2])) if match else None


# Node types that carry no transform: a child of one of them keeps its own position as its
# global position.  ChipsPoints and SpawnPoints are plain Nodes, so their children are already
# global, but the resolver below does not rely on that.
PLAIN_NODES = {"Node", "CanvasLayer", "Control"}


def node_table(secs):
    """Every node of the scene by its path: (type, position, body)."""
    table = {}
    for header, body in secs:
        if not header.startswith("node name="):
            continue
        name = re.match(r'node name="([^"]+)"', header)[1]
        parent = re.search(r'parent="([^"]+)"', header)
        parent = parent[1] if parent else ""
        kind = re.search(r'type="([^"]+)"', header)
        table[f"{parent}/{name}" if parent else name] = (
            kind[1] if kind else "instance", vec(body, "position") or (0.0, 0.0), body)
    return table


def global_position(table, path):
    """Godot's global_position of a node: the sum of the position of every ancestor that is a
    CanvasItem.  An ancestor with a scale or a rotation would need a real transform, so the
    tool refuses to guess."""
    total = [0.0, 0.0]
    parts = path.split("/")
    for depth in range(1, len(parts) + 1):
        node = table.get("/".join(parts[:depth]))
        if node is None:
            continue
        kind, position, body = node
        if kind in PLAIN_NODES:
            continue
        if re.search(r"^(scale|rotation|skew) = ", body, re.M):
            raise ValueError(f"{path}: an ancestor transforms its children, resolve it by hand")
        total[0] += position[0]
        total[1] += position[1]
    return (total[0], total[1])


def parse_level():
    scene = LEVEL.read_text(encoding="utf-8")
    secs = sections(scene)
    table = node_table(secs)
    sizes = {}
    for header, body in secs:
        match = re.match(r'sub_resource type="RectangleShape2D" id="([^"]+)"', header)
        if match:
            sizes[match[1]] = vec(body, "size")
    nodes = []
    spawns = {}
    spikes = []
    flow_parents = {}
    flow_lava = []
    chips = {}
    for header, body in secs:
        if not header.startswith("node name="):
            continue
        name = re.match(r'node name="([^"]+)"', header)[1]
        parent = re.search(r'parent="([^"]+)"', header)
        parent = parent[1] if parent else ""
        position = vec(body, "position") or (0.0, 0.0)
        instance = re.search(r'instance=ExtResource\("([^"]+)"\)', header)
        if parent == "FX/FlowingWallLava":
            flow_parents[name] = position
        elif name == "ColorRect" and parent.startswith("FX/FlowingWallLava/"):
            pname = parent.split("/", 2)[2]
            px, py = flow_parents.get(pname, (0.0, 0.0))
            def off(key):
                m = re.search(rf"^{key} = ([-\d.e]+)", body, re.M)
                return float(m[1]) if m else 0.0
            flow_lava.append((px + off("offset_left"), py + off("offset_top"),
                              px + off("offset_right"), py + off("offset_bottom")))
        elif parent == "SpawnPoints":
            spawns[int(re.search(r"(\d+)$", name)[1])] = global_position(table, f"{parent}/{name}")
        elif parent == "ChipsPoints":
            chips[int(name)] = global_position(table, f"{parent}/{name}")
        elif parent == "InstantDeath/Spikes/Damage" and "shape = " in body:
            shape = re.search(r'shape = SubResource\("([^"]+)"\)', body)[1]
            scale = vec(body, "scale") or (1.0, 1.0)
            rotation = re.search(r"^rotation = ([-\d.e]+)", body, re.M)
            width, height = sizes[shape]
            width *= scale[0]
            height *= scale[1]
            if rotation and round(abs(math.sin(float(rotation[1]))), 2) == 1.0:
                width, height = height, width
            cx = -534.0 + position[0] * 1.485
            cy = 2035.0 + position[1]
            spikes.append((cx - width * 1.485 / 2, cy - height / 2,
                           cx + width * 1.485 / 2, cy + height / 2))
        elif instance:
            wall_type = re.search(r"^wall_type = (\d+)", body, re.M)
            door_type = re.search(r"^door_type = (\d+)", body, re.M)
            nodes.append({
                "res": instance[1], "name": name, "parent": parent, "pos": position,
                "springs": bool(wall_type and wall_type[1] == "1"),
                "spikes": bool(re.search(r"^spikes = true", body, re.M)),
                "door": int(door_type[1]) if door_type else 0,
            })
    return nodes, spawns, spikes, flow_lava, chips


def main():
    atlas = FitAtlas()
    big_w, big_h, big_slices = slice_periodic(atlas, "Objects/MovingWalls/WallRight.png")
    small_w, small_h, small_slices = slice_periodic(atlas, "Objects/MovingWalls/SmallWallRight.png")
    steps, anims = pack_animations(atlas, ANIMATIONS, trim=True)
    extras = {}
    for key, path in (("FE_RECT_WALL_SPIKES", "Objects/MovingWalls/MovingWallSpikes.png"),
                      ("FE_RECT_CANNON_MOUNT", "Enemies/wall_cannon/wallGun.png")):
        with Image.open(SPRITES / path) as src:
            extras[key] = atlas.add(src.convert("RGBA"))
    flame_rects = []
    with Image.open(SPRITES / "Enemies/flame_hoganmer/flameParticle.png") as src:
        fp = src.convert("RGBA")
        for i in range(9):
            flame_rects.append(atlas.add(fp.crop((i * 16, 0, (i + 1) * 16, 16))))
    flow_lava_rects = []
    # Normalize each lavaParticle sprite per-channel to max=255 (no clipping) so C2D_TintMult
    # can reproduce Godot's SmallLight (energy 2.0 -> up to 3.0x overbright) at full 5-bit precision.
    for path in ("Map/FireLevel/lavaParticle2.png",
                 "Map/FireLevel/lavaParticle.png",
                 "Map/FireLevel/lavaParticle3.png"):
        with Image.open(SPRITES / path) as src:
            im = src.convert("RGBA")
            px = list(im.getdata())
            mr = max((p[0] for p in px if p[3] > 0), default=0)
            mg = max((p[1] for p in px if p[3] > 0), default=0)
            mb = max((p[2] for p in px if p[3] > 0), default=0)
            norm = []
            for r, g, b, a in px:
                if a == 0:
                    norm.append((0, 0, 0, 0))
                else:
                    nr = min(255, round(r * 255.0 / mr)) if mr > 0 else 0
                    ng = min(255, round(g * 255.0 / mg)) if mg > 0 else 0
                    nb = min(255, round(b * 255.0 / mb)) if mb > 0 else 0
                    norm.append((nr, ng, nb, a))
            im.putdata(norm)
            flow_lava_rects.append(atlas.add(im))

    # Pack Fire Stage enemy/box/platform death debris fragments (1.0x un-darkened).
    debris_paths = [
        "Enemies/metall/BrokenPart1.png",
        "Enemies/metall/BrokenPart2.png",
        "Enemies/metall/BrokenPart3.png",
        "Enemies/wall_cannon/BrokenPart1.png",
        "Enemies/wall_cannon/BrokenPart2.png",
        "Enemies/wall_cannon/BrokenPart3.png",
        "Enemies/wall_cannon/BrokenPart4.png",
        "Enemies/bar_waying/brokenPart1.png",
        "Enemies/bar_waying/brokenPart2.png",
        "Enemies/bar_waying/brokenPart3.png",
        "Enemies/bar_waying/brokenPart4.png",
        "Enemies/ball_de_voux/BrokenPart1.png",
        "Enemies/ball_de_voux/BrokenPart2.png",
        "Enemies/ball_de_voux/BrokenPart3.png",
        "Enemies/ball_de_voux/BrokenPart4.png",
        "Enemies/flame_hoganmer/hoganmerBrokenPart1.png",
        "Enemies/flame_hoganmer/hoganmerBrokenPart2.png",
        "Enemies/flame_hoganmer/hoganmerBrokenPart3.png",
        "Enemies/flame_hoganmer/hoganmerBrokenPart4.png",
        "Enemies/flame_hoganmer/hoganmerBrokenPart5.png",
        "Enemies/flame_hoganmer/hoganmerBrokenPart6.png",
        "Enemies/flame_hoganmer/hoganmerBrokenPart7.png",
        "Enemies/flame_hoganmer/hoganmerBrokenPart8.png",
        "Objects/Box/LBbrokenPart1.png",
        "Objects/Box/LBbrokenPart2.png",
        "Objects/Box/LBbrokenPart3.png",
        "Objects/Box/LBbrokenPart4.png",
        "Objects/Box/LBbrokenPart5.png",
        "Map/FireLevel/destroyableFirePlatformBrokenPart1.png",
        "Map/FireLevel/destroyableFirePlatformBrokenPart2.png",
        "Map/FireLevel/destroyableFirePlatformBrokenPart3.png",
    ]
    debris_rect = {}
    for path in debris_paths:
        with Image.open(SPRITES / path) as src:
            debris_rect[path] = atlas.add(src.convert("RGBA"))

    def enemy_debris_rows(parts, adj_y=0):
        # EnemyBase's common fragments are spawned by enemyKill.
        dirs = (1, -1, 1, -1, 1, -1, -1, -1)
        oy = -10 + adj_y
        return [(debris_rect[p], 0, oy, dirs[i]) for i, p in enumerate(parts)]

    fe_debris_tables = {
        "feMetallDebris": enemy_debris_rows([
            "Enemies/metall/BrokenPart1.png",
            "Enemies/metall/BrokenPart2.png",
            "Enemies/metall/BrokenPart2.png",
            "Enemies/metall/BrokenPart3.png",
        ]),
        "feCannonDebris": enemy_debris_rows([
            "Enemies/wall_cannon/BrokenPart1.png",
            "Enemies/wall_cannon/BrokenPart2.png",
            "Enemies/wall_cannon/BrokenPart3.png",
            "Enemies/wall_cannon/BrokenPart4.png",
        ], adj_y=11),
        "feBarDebris": enemy_debris_rows([
            "Enemies/bar_waying/brokenPart1.png",
            "Enemies/bar_waying/brokenPart2.png",
            "Enemies/bar_waying/brokenPart3.png",
            "Enemies/bar_waying/brokenPart4.png",
        ]),
        "feBallDebris": enemy_debris_rows([
            "Enemies/ball_de_voux/BrokenPart1.png",
            "Enemies/ball_de_voux/BrokenPart2.png",
            "Enemies/ball_de_voux/BrokenPart3.png",
            "Enemies/ball_de_voux/BrokenPart4.png",
        ]),
        "feHoganDebris": enemy_debris_rows([
            f"Enemies/flame_hoganmer/hoganmerBrokenPart{i}.png" for i in range(1, 9)
        ]),
        "feBoxDebris": [
            (debris_rect["Objects/Box/LBbrokenPart1.png"], 10,   5,  1),
            (debris_rect["Objects/Box/LBbrokenPart2.png"],  5, -10, -1),
            (debris_rect["Objects/Box/LBbrokenPart3.png"], 15, -15,  1),
            (debris_rect["Objects/Box/LBbrokenPart1.png"], 10,   0, -1),
            (debris_rect["Objects/Box/LBbrokenPart5.png"],  3, -20,  1),
            (debris_rect["Objects/Box/LBbrokenPart4.png"], 14,  -5, -1),
        ],
        "fePlatformDebris": [
            (debris_rect["Map/FireLevel/destroyableFirePlatformBrokenPart1.png"], 0, 0, -1),
            (debris_rect["Map/FireLevel/destroyableFirePlatformBrokenPart2.png"], 0, 0,  1),
            (debris_rect["Map/FireLevel/destroyableFirePlatformBrokenPart3.png"], 0, 0,  1),
        ],
    }

    # AmbientLight subtracts 0.5 in fire_level.tscn. Pack the flash separately
    # from the normal FE_BOX frames that receive the palette grade below.
    pack_box_hit_clip(atlas, atlas.images.__getitem__, steps, anims, "FE_BOX", "FE_HIT_BOX", 0.5)
    atlas.layout()
    nodes, spawns, spikes, flow_lava, chips = parse_level()
    by_res = {}
    for node in nodes:
        by_res.setdefault(node["res"], []).append(node)
    for res, label in (("14", "boxes"), ("15", "doors"), ("16", "right walls"), ("17", "left walls"),
                       ("18", "small walls"), ("20", "block1"), ("21", "block2"),
                       ("31", "platforms"), ("36", "extra life"), ("37", "large energy")):
        parents = {n["parent"] for n in by_res.get(res, [])}
        print(f"{label}: {len(by_res.get(res, []))} parents={parents}")

    def points(res):
        return sorted(by_res.get(res, []), key=lambda n: n["name"])

    boxes = [n["pos"] for n in points("14")]
    platforms = [n["pos"] for n in points("31")]
    _, _, level_nodes = godot.parse(LEVEL)
    _, _, platform_nodes = godot.parse(SOURCE / "scenes/Objects/destroyable_fire_platform.tscn")
    ray_rows = []
    for platform in points("31"):
        ray = level_nodes.get(f'Platforms/{platform["name"]}/RayCast2D')
        props = platform_nodes["RayCast2D"].props.copy()
        if ray:
            props.update(ray.props)
        assert int(props.get("collision_mask", 1)) == 1
        start = godot.vec(platform_nodes["RayCast2D"], "position")
        if ray and "position" in ray.props:
            start = godot.vec(ray, "position")
        target = godot.vec(ray if ray and "target_position" in ray.props else platform_nodes["RayCast2D"],
                           "target_position")
        assert target[0] != 0, "Platform ray must have a horizontal component"
        ray_rows.append("    { " + ", ".join(f"{v:.4f}f" for v in (*start, *target)) + " }")
    platform_ray_rows = ",\n".join(ray_rows)
    doors = [(n["pos"], n["door"]) for n in points("15")]
    doors.sort(key=lambda d: d[0][0], reverse=True)  # first door is the right-most (-712 is the second)
    doors = sorted(doors, key=lambda d: d[1])
    walls = []
    for res, direction in (("16", 1), ("17", -1)):
        for n in points(res):
            walls.append((n["pos"], direction, int(n["springs"]) | int(n["spikes"]) << 1))
    small = [(n["pos"], 1, 0) for n in points("18")]
    blocks = [(n["pos"], 1) for n in points("20")] + [(n["pos"], 2) for n in points("21")]
    pickups = [(n["pos"], 1) for n in points("37")]
    pickups += [(n["pos"], 2) for n in points("36") if n["pos"] == (-1034.0, 1978.0)]
    wall_lights = [(n["pos"], 0) for n in points("24")]
    # chip_spawn._spawn_chips(20, 40): one chip per ChipsPoints/<number>, spawned at the
    # global position of the marker (chip.gd _ready: global_position = spawnPos).
    chip_rows = [(chips[i], i) for i in range(CHIP_FIRST, CHIP_END)]
    # fire_level.gd _spawner(): SpawnPoint42 is the Heart Tank (Maverick FIRE).
    heart_rows = [(spawns[HEART_SPAWN], HEART_MAVERICK)]
    print("chips (global):", ", ".join(f"{n}:({p[0]:.0f},{p[1]:.0f})" for p, n in chip_rows))
    print(f"heart tank (global): ({heart_rows[0][0][0]:.0f},{heart_rows[0][0][1]:.0f})")
    enemy_rows = []
    for index in sorted(SPAWN_MAP):
        kind, direction = SPAWN_MAP[index]
        x, y = spawns[index]
        enemy_rows.append((x, y, ENEMY_TYPES[kind], direction))

    counts = {"boxes": len(boxes), "platforms": len(platforms), "doors": len(doors),
              "walls": len(walls), "small": len(small), "blocks": len(blocks),
              "pickups": len(pickups), "enemies": len(enemy_rows), "spikes": len(spikes),
              "chips": len(chip_rows), "hearts": len(heart_rows)}
    print(counts)
    expected = {"boxes": 20, "platforms": 2, "doors": 2, "walls": 29, "small": 1, "blocks": 39,
                "enemies": 45, "spikes": 27, "pickups": 2, "chips": 20, "hearts": 1}
    if counts != expected:
        raise ValueError(f"unexpected entity counts {counts} vs {expected}")

    tex3ds = find_tex3ds(find_devkitpro())
    output = ROOT / "romfs/fire_entities.t3x"
    output.parent.mkdir(parents=True, exist_ok=True)
    for x, y, w, h in atlas.rects:
        if x < 0 or y < 0 or x + w > ATLAS_SIZE or y + h > ATLAS_SIZE:
            raise ValueError("rect clipped")
    # Stage-lit objects (walls, boxes, platforms, doors, blocks, springs, spikes) use the scene's ambient
    # to match Mid/Front AmbientLight; enemies (SelfLight), lights, shots, and fire particles stay 1.0x.
    dark_anim_prefixes = ("FE_BLOCK_", "FE_BOX", "FE_PLATFORM", "FE_DOOR_", "FE_SPRING")
    dark_rects = {r for r, _, _ in big_slices} | {r for r, _, _ in small_slices} | {extras["FE_RECT_WALL_SPIKES"]}
    for name, start, count, _ in anims:
        if name.startswith(dark_anim_prefixes):
            for s in steps[start:start + count]:
                if s[0] >= 0:
                    dark_rects.add(s[0])
    enemy_fragment_rects = sorted({rect for path, rect in debris_rect.items() if path.startswith("Enemies/")})
    dark_rects.update(rect for rect in debris_rect.values() if rect not in enemy_fragment_rects)
    _, _, light_nodes = godot.parse(SOURCE / "scenes/FX/fire_level/wall_light.tscn")
    fixture_color = light_nodes["AnimatedSprite2D"].props["modulate"]
    fixture_modulate = tuple(float(v) for v in fixture_color[6:-1].split(","))[:3]
    _, fixture_start, fixture_count, _ = next(anim for anim in anims if anim[0] == "FE_WALL_LIGHT")
    fixture_steps = steps[fixture_start:fixture_start + fixture_count]
    fixture_rects = {step[0] for step in fixture_steps}
    fixture_script = (SOURCE / "scripts/FX/fire_level/wall_light.gd").read_text(encoding="utf-8")
    fixture_targets = [float(target) for target in re.findall(
        r"lerp\(large_light\.energy, ([\d.]+), 0\.1\)", fixture_script)]
    assert len(fixture_targets) == fixture_count
    energy = float(light_nodes["LargeLight"].props["energy"])
    fixture_energies = []
    # Resolve one steady cycle of Godot's 60 Hz light interpolation.
    for _ in range(2):
        fixture_energies.clear()
        for step, target in zip(fixture_steps, fixture_targets):
            for _ in range(step[1]):
                energy += (target - energy) * 0.1
                fixture_energies.append(energy)
    ambient_energy = float(level_nodes["AmbientLight"].props["energy"])
    ambient = 1.0 - ambient_energy

    with TemporaryDirectory(prefix="fire_entities_") as directory:
        png = Path(directory) / "fire_entities.png"
        baked = atlas.image.copy()
        lit_fragments = light_enemy_fragments((atlas.images[idx] for idx in enemy_fragment_rects), ambient_energy)
        for idx, frame in zip(enemy_fragment_rects, lit_fragments, strict=True):
            baked.paste(frame, atlas.rects[idx][:2])
        for idx in dark_rects | fixture_rects:
            rx, ry, _, _ = atlas.rects[idx]
            r, g, b, a = bake_fire_display_curve(atlas.images[idx]).split()
            grade = fixture_modulate if idx in fixture_rects else (ambient,) * 3
            rgb = [channel.point([round(v * gain) for v in range(256)])
                   for channel, gain in zip((r, g, b), grade)]
            baked.paste(Image.merge("RGBA", (*rgb, a)), (rx, ry))
        baked.save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)

    anim_ids = "\n".join(f"    {name}," for name, *_ in anims)

    def slice_table(name, slices):
        rows = ",\n".join(f"    {{ {r}, {s}, {c} }}" for r, s, c in slices)
        return f"static const FeSlice {name}[] =\n{{\n{rows}\n}};\n"

    def placement(name, rows, extra=False):
        text = ",\n".join(
            f"    {{ {r[0][0]:.4f}f, {r[0][1]:.4f}f, {r[1]}, {r[2] if len(r) > 2 else 0} }}" for r in rows)
        return f"static const FePlacement {name}[] =\n{{\n{text}\n}};\n"

    spike_rows = ",\n".join(f"    {{ {l:.3f}f, {t:.3f}f, {r:.3f}f, {b:.3f}f }}" for l, t, r, b in spikes)
    flow_lava_rows = ",\n".join(f"    {{ {l:.1f}f, {t:.1f}f, {r:.1f}f, {b:.1f}f }}" for l, t, r, b in flow_lava)
    spawn_rows = ",\n".join(f"    {{ {t}, {x:.1f}f, {y:.1f}f, {d}, false }}" for x, y, t, d in enemy_rows)
    (ROOT / "generated").mkdir(exist_ok=True)
    (ROOT / "generated/fire_entities_data.h").write_text(f"""// Generated by tools/make_fire_entities_assets.py.
#pragma once

#include "../source/enemy_types.h"

constexpr int FE_ATLAS_SIZE = {ATLAS_SIZE};
constexpr int FE_RECT_COUNT = {len(atlas.rects)};
constexpr int FE_RECT_WALL_SPIKES = {extras['FE_RECT_WALL_SPIKES']};
constexpr int FE_RECT_CANNON_MOUNT = {extras['FE_RECT_CANNON_MOUNT']};
constexpr float feWallLightEnergies[] = {{ {", ".join(f"{energy:.4f}f" for energy in fixture_energies)} }};
constexpr int FE_FLAME_FRAME_COUNT = {len(flame_rects)};
static const int feFlameRects[FE_FLAME_FRAME_COUNT] = {{ {', '.join(str(i) for i in flame_rects)} }};
static const int feFlowLavaRects[3] = {{ {', '.join(str(i) for i in flow_lava_rects)} }};
constexpr int FE_BIG_WALL_W = {big_w};
constexpr int FE_BIG_WALL_H = {big_h};
constexpr int FE_SMALL_WALL_W = {small_w};
constexpr int FE_SMALL_WALL_H = {small_h};

struct FeRect {{ int x, y, w, h; }};
struct FeStep {{ int rect, ticks, centerX2, centerY2; }};
struct FeAnim {{ int start, count; bool loop; }};
struct FeSlice {{ int rect, srcX, repeat; }};
struct FePlacement {{ float x, y; int a, b; }};
struct FePlatformRay {{ float x, y, dx, dy; }};
struct FeRectF {{ float left, top, right, bottom; }};
struct FeDebrisPart {{ int rect, offsetX, offsetY, direction; }};

enum FeAnimId
{{
{anim_ids}
    FE_ANIM_COUNT
}};

static const FeRect feRects[FE_RECT_COUNT] =
{{
{table_rows(atlas.rects)}
}};

static const FeStep feSteps[] =
{{
{table_rows(steps)}
}};

static const FeAnim feAnims[] =
{{
{table_rows(row[1:] for row in anims)}
}};

{slice_table("feBigWall", big_slices)}
{slice_table("feSmallWall", small_slices)}
// a is the type of the door: 0 first, 1 second.
{placement("feDoors", doors)}
{placement("feBoxes", [(p, 0) for p in boxes])}
{placement("fePlatforms", [(p, 0) for p in platforms])}
static const FePlatformRay fePlatformRays[] =
{{
{platform_ray_rows}
}};
// a is the direction, b has bit 0 for springs and bit 1 for spikes.
{placement("feWalls", walls)}
{placement("feSmallWalls", small)}
// a is the type of the block: 1 starts visible, 2 starts hidden.
{placement("feBlocks", blocks)}
// a is the kind: 1 large energy, 2 extra life.
{placement("fePickups", pickups)}
// a is the chip number (GameManager.chips index).
{placement("feChips", chip_rows)}
// a is the Maverick whose Heart Tank it is (game_state.h: MAV_FIRE = 1).
{placement("feHearts", heart_rows)}
{placement("feWallLights", wall_lights)}

static const EnemySpawn feSpawns[] =
{{
{spawn_rows}
}};

static const FeRectF feSpikes[] =
{{
{spike_rows}
}};

static const FeRectF feFlowLava[] =
{{
{flow_lava_rows}
}};

""" + "\n".join(
        f"static const FeDebrisPart {name}[] =\n{{\n"
        + ",\n".join(f"    {{ {r}, {ox}, {oy}, {d} }}" for r, ox, oy, d in rows)
        + "\n};\n"
        for name, rows in fe_debris_tables.items()
    ), encoding="utf-8")
    used = sum(w * h for x, y, w, h in atlas.rects)
    print(f"fire_entities: {len(atlas.rects)} rects, {used} px used of {ATLAS_SIZE * ATLAS_SIZE}, "
          f"atlas height used {atlas.y + atlas.row_height}")


if __name__ == "__main__":
    main()
