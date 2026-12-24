"""Export Sigma 1 enemy spawn markers and the RAM atlas for Caterkiller & ExplodingPlatform."""

import re
from PIL import Image

import audit_godot_stage as godot
import make_stage_assets as stage
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import pack_animations, table_rows
from make_snow_stage_assets import pow2
from make_swamp_stage_assets import cpp_float, row, rows
from make_water_stage_assets import export_texture
from sprite_lighting import bake_sprite_frames, scene_light

RES = stage.RESOURCES
AMBIENT_LEVEL = 0.4
CATERKILLER = "scenes/Enemies/caterkiller.tscn"
KILLER_SHOT = "scenes/FX/killer_shot.tscn"
EXPLODING_PLATFORM = "scenes/Objects/exploding_platform.tscn"
SCRIPT = RES / "scripts/Levels/sigma1_level.gd"

TYPE_MAP = {
    "headbanger": "ENEMY_HEAD_BANGER",
    "turncannon": "ENEMY_TURN_CANNON",
    "birdy": "ENEMY_BIRDY",
    "jamminger": "ENEMY_JAMMINGER",
    "cannondriver": "ENEMY_CANNON_DRIVER",
    "victoroid": "ENEMY_VICTOROID",
    "tombort": "ENEMY_TOMBORT",
    "phunter": "ENEMY_PHUNTER",
    "flamehoganmer": "ENEMY_HOGANMER",
    "caterkiller": "ENEMY_CATERKILLER",
    "propfish": "ENEMY_PROP_FISH",
    "clam": "ENEMY_CLAM",
    "explodingplatform": "ENEMY_EXPLODING_PLATFORM",
    "ridearmor": "ENEMY_RIDE_ARMOR",
}

EXPECTED_COUNTS = {
    "ENEMY_HEAD_BANGER": 19,
    "ENEMY_TURN_CANNON": 14,
    "ENEMY_BIRDY": 4,
    "ENEMY_JAMMINGER": 19,
    "ENEMY_CANNON_DRIVER": 1,
    "ENEMY_VICTOROID": 3,
    "ENEMY_TOMBORT": 3,
    "ENEMY_PHUNTER": 8,
    "ENEMY_HOGANMER": 6,
    "ENEMY_CATERKILLER": 9,
    "ENEMY_PROP_FISH": 5,
    "ENEMY_CLAM": 9,
    "ENEMY_EXPLODING_PLATFORM": 18,
    "ENEMY_RIDE_ARMOR": 1,
}


def parse_spawner_entries():
    """Parse _spawner() directly from sigma1_level.gd so spawn IDs and dirs stay exact."""
    text = SCRIPT.read_text(encoding="utf-8")
    body = text.split("func _spawner(", 1)[1].split("\nfunc ", 1)[0]
    entries = {}
    cp7_excluded = set()
    current_ids = []
    in_cp7_guard = False
    for line in body.splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        case_m = re.fullmatch(r"([\d,\s]+):", stripped)
        if case_m:
            current_ids = [int(tok.strip()) for tok in case_m[1].split(",") if tok.strip()]
            in_cp7_guard = False
            continue
        if stripped.startswith("if GameManager.checkpoint != final_checkpoint:"):
            in_cp7_guard = True
            continue
        spawn_m = re.search(
            r'Enemies\.spawn_enemy\(spawnPointPos,\s*enemy_name,\s*(-?\d+),\s*"([^"]+)",\s*self\)',
            stripped,
        )
        if spawn_m:
            direction = int(spawn_m[1])
            enemy_type = TYPE_MAP[spawn_m[2]]
            for sid in current_ids:
                assert sid not in entries, f"Duplicate SpawnPoint id {sid}"
                entries[sid] = (enemy_type, direction)
                if in_cp7_guard:
                    cp7_excluded.add(sid)
    assert cp7_excluded == {95, 96}, f"Unexpected cp7_excluded: {cp7_excluded}"
    counts = {}
    for etype, _ in entries.values():
        counts[etype] = counts.get(etype, 0) + 1
    assert counts == EXPECTED_COUNTS, f"Spawn count mismatch: {counts}"
    return entries, cp7_excluded


def export_spawns(nodes, write_header):
    entries, cp7_excluded = parse_spawner_entries()
    spawns = []
    cp7_indices = []
    for sid in sorted(entries):
        node = nodes[f"SpawnPoints/SpawnPoint{sid}"]
        x, y = godot.world_pos(node, nodes)
        etype, direction = entries[sid]
        if sid in cp7_excluded:
            cp7_indices.append(len(spawns))
        spawns.append(row([etype, cpp_float(x), cpp_float(y), str(direction), "false", "false"]))

    assert len(spawns) == 119 and len(cp7_indices) == 2
    write_header("enemy_spawns", f"""#include "../source/enemy_types.h"

constexpr int SIGMA1_ENEMY_SPAWN_COUNT = {len(spawns)};
constexpr int SIGMA1_SKIP_CP7_A = {cp7_indices[0]};
constexpr int SIGMA1_SKIP_CP7_B = {cp7_indices[1]};
constexpr EnemySpawn sigma1EnemySpawns[] = {{
{rows(spawns)}
}};
""")
    print(f"Sigma 1 enemy spawns: {len(spawns)} markers (skip CP7 indices {cp7_indices})")


def export_enemy_art(tex3ds, write_header):
    atlas = BossAtlas(256, 256)
    clips = {
        CATERKILLER: {
            ("SpriteFrames_l4rbq", "idle"): "CATER_IDLE",
            ("SpriteFrames_l4rbq", "moving"): "CATER_MOVING",
            ("SpriteFrames_l4rbq", "shoot"): "CATER_SHOOT",
            ("SpriteFrames_w8hbt", "default"): "CATER_EYE_IDLE",
            ("SpriteFrames_w8hbt", "moving"): "CATER_EYE_MOVING",
            ("SpriteFrames_w8hbt", "shoot"): "CATER_EYE_SHOOT",
        },
        KILLER_SHOT: {
            "default": "KILLER_SHOT_FLY",
            "hit": "KILLER_SHOT_HIT",
        },
        EXPLODING_PLATFORM: {
            ("SpriteFrames_e41nt", "default"): "EXPLODING_PLATFORM_DEFAULT",
            ("SpriteFrames_e41nt", "countdown"): "EXPLODING_PLATFORM_COUNTDOWN",
            ("SpriteFrames_f574c", "default"): "EXPLODING_PLATFORM_JET",
        },
    }
    steps, anims = pack_animations(atlas, clips, ticks_per_second=60, cumulative_timing=clips)

    # Lit frames for ExplodingPlatform body (SelfLight + GlowLight + ambient_level).
    ep_exts, _, ep_base = godot.parse(RES / EXPLODING_PLATFORM)
    ep_lights = [scene_light(RES, ep_exts, ep_base, name, energy_offset=AMBIENT_LEVEL)
                 for name in ("SelfLight", "GlowLight")]
    lit_tables = []
    for clip_name, out_name in (("EXPLODING_PLATFORM_DEFAULT", "explodingPlatformDefaultLitRects"),
                                ("EXPLODING_PLATFORM_COUNTDOWN", "explodingPlatformCountdownLitRects")):
        _, st, cnt, _ = next(c for c in anims if c[0] == clip_name)
        raw_frames = [atlas.images[r] for r, *_ in steps[st:st + cnt]]
        lit_frames = list(bake_sprite_frames(raw_frames, ep_base, "Platform", ep_lights,
                                             ambient_energy=AMBIENT_LEVEL))
        lit_tables.append(f"constexpr int {out_name}[] = {row(str(atlas.add(f)) for f in lit_frames)};\n")

    # Caterkiller broken parts (turn_cannon/brokenPart1..5.png) & ExplodingPlatform broken parts (1..4).
    cater_debris = []
    for idx, (ox, oy, d) in enumerate(((0, -4, 1), (4, 2, -1), (-4, -8, 1), (2, 6, -1), (-2, 0, 1)), 1):
        with Image.open(RES / f"assets/sprites/Enemies/turn_cannon/brokenPart{idx}.png") as im:
            cater_debris.append(row(map(str, (atlas.add(im.convert("RGBA")), ox, oy, d))))

    ep_debris = []
    for idx, d in ((1, -1), (2, 1), (3, -1), (4, 1)):
        with Image.open(RES / f"assets/sprites/Objects/ExplodingPlatform/ExplodingPlatformBrokenPart{idx}.png") as im:
            ep_debris.append(row(map(str, (atlas.add(im.convert("RGBA")), 0, 0, d))))

    atlas.layout(bounds=(atlas.image.width - 1, atlas.image.height - 1))
    width = pow2(max(x + w + 1 for x, _, w, _ in atlas.rects))
    height = pow2(max(y + h + 1 for _, y, _, h in atlas.rects))
    assert width <= atlas.image.width and height <= atlas.image.height
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "sigma1_enemies", atlas.image.crop((0, 0, width, height)))

    write_header("enemy_art", f"""constexpr int ENEMY_ART_WIDTH = {width}, ENEMY_ART_HEIGHT = {height};
struct ArtRect {{ int x, y, w, h; }};
struct ArtStep {{ int rect, ticks, centerX2, centerY2; }};
struct ArtClip {{ int start, count, loop; }};
struct DebrisPart {{ int rect, offsetX, offsetY, direction; }};
enum EnemyClipId {{ {", ".join(name for name, *_ in anims)} }};
constexpr ArtRect rects[] = {{
{table_rows(atlas.rects)}
}};
constexpr ArtStep steps[] = {{
{table_rows(steps)}
}};
constexpr ArtClip clips[] = {{
{rows(row(map(str, clip[1:])) for clip in anims)}
}};
{"".join(lit_tables)}constexpr DebrisPart caterkillerDebris[] = {{
{rows(cater_debris)}
}};
constexpr DebrisPart explodingPlatformDebris[] = {{
{rows(ep_debris)}
}};
""")
    print(f"Sigma 1 enemies: {len(atlas.rects)} sprites, {width}x{height} RGBA5551 "
          f"({width * height * 2 // 1024} KiB in RAM)")


def export_enemies(tex3ds, nodes, write_header):
    export_spawns(nodes, write_header)
    export_enemy_art(tex3ds, write_header)
