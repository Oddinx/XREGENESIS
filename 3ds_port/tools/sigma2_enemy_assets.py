"""Export Sigma 2 enemy spawn markers and RAM atlas for FallingSpike & IceSpikePlatform."""

import re
from PIL import Image

import audit_godot_stage as godot
import make_stage_assets as stage
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import pack_animations, table_rows
from make_snow_stage_assets import pow2
from make_swamp_stage_assets import cpp_float, row, rows
from make_water_stage_assets import export_texture

RES = stage.RESOURCES
SCRIPT = RES / "scripts/Levels/sigma2_level.gd"
ICE_PLATFORM = "scenes/Enemies/ice_spike_platform.tscn"
FALLING_SPIKE_SPRITE = "assets/sprites/Enemies/falling_spike/iceSpike.png"

TYPE_MAP = {
    "spikeroller": "ENEMY_SPIKE_ROLLER",
    "pusher": "ENEMY_PUSHER",
    "smasher": "ENEMY_SMASHER",
    "frosthoganmer": "ENEMY_FROST_HOGANMER",
    "spiky": "ENEMY_SPIKY",
    "aircannon": "ENEMY_AIR_CANNON",
    "icejumper": "ENEMY_ICE_JUMPER",
    "fallingspike": "ENEMY_FALLING_SPIKE",
    "wallcannon": "ENEMY_WALL_CANNON",
    "spine": "ENEMY_SPINE",
    "icespikeplatform": "ENEMY_ICE_SPIKE_PLATFORM",
    "jamminger": "ENEMY_JAMMINGER",
    "wolf": "ENEMY_WOLF",
}

EXPECTED_COUNTS = {
    "ENEMY_SPIKE_ROLLER": 2,
    "ENEMY_PUSHER": 1,
    "ENEMY_SMASHER": 3,
    "ENEMY_FROST_HOGANMER": 1,
    "ENEMY_SPIKY": 2,
    "ENEMY_AIR_CANNON": 28,
    "ENEMY_ICE_JUMPER": 5,
    "ENEMY_FALLING_SPIKE": 20,
    "ENEMY_WALL_CANNON": 2,
    "ENEMY_SPINE": 6,
    "ENEMY_ICE_SPIKE_PLATFORM": 4,
    "ENEMY_JAMMINGER": 9,
    "ENEMY_WOLF": 1,
}


def parse_spawner_entries():
    """Parse _spawner() directly from sigma2_level.gd so spawn IDs and dirs stay exact."""
    text = SCRIPT.read_text(encoding="utf-8")
    body = text.split("func _spawner(", 1)[1].split("\nfunc ", 1)[0]
    entries = {}
    current_ids = []
    for line in body.splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        case_m = re.fullmatch(r"([\d,\s]+):", stripped)
        if case_m:
            current_ids = [int(tok.strip()) for tok in case_m[1].split(",") if tok.strip()]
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
    counts = {}
    for etype, _ in entries.values():
        counts[etype] = counts.get(etype, 0) + 1
    assert counts == EXPECTED_COUNTS, f"Spawn count mismatch: {counts}"
    return entries


def export_spawns(nodes, write_header):
    entries = parse_spawner_entries()
    spawns = []
    for sid in sorted(entries):
        node = nodes[f"SpawnPoints/SpawnPoint{sid}"]
        x, y = godot.world_pos(node, nodes)
        etype, direction = entries[sid]
        spawns.append(row([etype, cpp_float(x), cpp_float(y), str(direction), "false", "false"]))

    assert len(spawns) == 84, f"Expected 84 Sigma 2 spawns, got {len(spawns)}"
    write_header("enemy_spawns", f"""#include "../source/enemy_types.h"

constexpr int SIGMA2_ENEMY_SPAWN_COUNT = {len(spawns)};
constexpr EnemySpawn sigma2EnemySpawns[] = {{
{rows(spawns)}
}};
""")
    print(f"Sigma 2 enemy spawns: {len(spawns)} markers")


def export_enemy_art(tex3ds, write_header):
    atlas = BossAtlas(256, 256)
    clips = {
        ICE_PLATFORM: {"default": "ICE_PLATFORM_DEFAULT"},
    }
    steps, anims = pack_animations(atlas, clips, ticks_per_second=60, cumulative_timing=clips)

    with Image.open(RES / FALLING_SPIKE_SPRITE) as im:
        spike_rect = atlas.add(im.convert("RGBA"))

    spike_debris = []
    for idx in range(1, 6):
        with Image.open(RES / f"assets/sprites/Enemies/falling_spike/brokenPart{idx}.png") as im:
            spike_debris.append(atlas.add(im.convert("RGBA")))

    platform_debris = []
    for idx in range(1, 6):
        with Image.open(RES / f"assets/sprites/Enemies/birdy/brokenPart{idx}.png") as im:
            platform_debris.append(atlas.add(im.convert("RGBA")))

    atlas.layout(bounds=(atlas.image.width - 1, atlas.image.height - 1))
    width = pow2(max(x + w + 1 for x, _, w, _ in atlas.rects))
    height = pow2(max(y + h + 1 for _, y, _, h in atlas.rects))
    assert width <= atlas.image.width and height <= atlas.image.height
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "sigma2_enemies", atlas.image.crop((0, 0, width, height)))

    write_header("enemy_art", f"""constexpr int ENEMY_ART_WIDTH = {width}, ENEMY_ART_HEIGHT = {height};
struct ArtRect {{ int x, y, w, h; }};
struct ArtStep {{ int rect, ticks, centerX2, centerY2; }};
struct ArtClip {{ int start, count, loop; }};
enum EnemyClipId {{ {", ".join(name for name, *_ in anims)} }};
constexpr int FALLING_SPIKE_RECT = {spike_rect};
constexpr ArtRect rects[] = {{
{table_rows(atlas.rects)}
}};
constexpr ArtStep steps[] = {{
{table_rows(steps)}
}};
constexpr ArtClip clips[] = {{
{rows(row(map(str, clip[1:])) for clip in anims)}
}};
constexpr int fallingSpikeDebris[] = {{ {", ".join(map(str, spike_debris))} }};
constexpr int icePlatformDebris[] = {{ {", ".join(map(str, platform_debris))} }};
""")
    print(f"Sigma 2 enemies: {len(atlas.rects)} sprites, {width}x{height} RGBA5551 "
          f"({width * height * 2 // 1024} KiB in RAM)")


def export_enemies(tex3ds, nodes, write_header):
    export_spawns(nodes, write_header)
    export_enemy_art(tex3ds, write_header)
