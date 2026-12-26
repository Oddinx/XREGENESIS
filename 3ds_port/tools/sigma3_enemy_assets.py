"""Export Sigma 3 enemy spawn markers (normal mode) and RAM atlas for BreakingUnderwaterEarth."""

import re
from PIL import Image

import audit_godot_stage as godot
import make_stage_assets as stage
from make_desert_stage_assets import shape_rect
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import pack_animations, table_rows
from make_snow_stage_assets import pow2, rect_sizes
from make_swamp_stage_assets import cpp_float, float_row, row, rows
from make_water_stage_assets import export_texture

RES = stage.RESOURCES
SCRIPT = RES / "scripts/Levels/sigma3_level.gd"
BREAKING_EARTH = "scenes/Objects/breaking_underwater_earth.tscn"

HARD_ONLY_IDS = {45, 49, 50, 51, 52}

TYPE_MAP = {
    "hoppersr": "ENEMY_HOPPER_SR",
    "smasher": "ENEMY_SMASHER",
    "wallcannon": "ENEMY_WALL_CANNON",
    "headbanger": "ENEMY_HEAD_BANGER",
    "propfish": "ENEMY_PROP_FISH",
    "jellyfish": "ENEMY_JELLY_FISH",
    "clam": "ENEMY_CLAM",
    "phunter": "ENEMY_PHUNTER",
    "telly": "ENEMY_TELLY",
    "battonbone": "ENEMY_BATTON_BONE",
    "breakingunderwaterearth": "ENEMY_BREAKING_EARTH",
    "citystormer": "ENEMY_CITY_STORMER",
}

EXPECTED_COUNTS = {
    "ENEMY_HOPPER_SR": 2,
    "ENEMY_SMASHER": 3,
    "ENEMY_WALL_CANNON": 3,
    "ENEMY_HEAD_BANGER": 2,
    "ENEMY_PROP_FISH": 5,
    "ENEMY_JELLY_FISH": 3,
    "ENEMY_CLAM": 4,
    "ENEMY_PHUNTER": 6,
    "ENEMY_TELLY": 7,
    "ENEMY_BATTON_BONE": 4,
    "ENEMY_BREAKING_EARTH": 8,
    "ENEMY_CITY_STORMER": 1,
}


def parse_spawner_entries():
    """Parse _spawner() from sigma3_level.gd for normal mode (omitting hard-only spawns)."""
    text = SCRIPT.read_text(encoding="utf-8")
    body = text.split("func _spawner(", 1)[1].split("\nfunc ", 1)[0]
    entries = {}
    hard_skipped = set()
    current_ids = []
    in_hard_only = False
    for line in body.splitlines():
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        case_m = re.fullmatch(r"([\d,\s]+):", stripped)
        if case_m:
            current_ids = [int(tok.strip()) for tok in case_m[1].split(",") if tok.strip()]
            in_hard_only = False
            continue
        if stripped.startswith('if GameManager.difficulty == "hard":'):
            in_hard_only = True
            continue
        if stripped.startswith('if GameManager.difficulty != "hard":'):
            in_hard_only = False
            continue
        spawn_m = re.search(
            r'Enemies\.spawn_enemy\(spawnPointPos,\s*enemy_name,\s*(-?\d+),\s*"([^"]+)",\s*self\)',
            stripped,
        )
        if spawn_m:
            if in_hard_only:
                hard_skipped.update(current_ids)
                continue
            direction = int(spawn_m[1])
            enemy_type = TYPE_MAP[spawn_m[2]]
            for sid in current_ids:
                assert sid not in entries, f"Duplicate SpawnPoint id {sid}"
                entries[sid] = (enemy_type, direction)

    assert hard_skipped == HARD_ONLY_IDS, f"Unexpected hard-only ids: {sorted(hard_skipped)}"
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

    assert len(spawns) == 48, f"Expected 48 Sigma 3 normal spawns, got {len(spawns)}"
    write_header("enemy_spawns", f"""#include "../source/enemy_types.h"

constexpr int SIGMA3_ENEMY_SPAWN_COUNT = {len(spawns)};
constexpr EnemySpawn sigma3EnemySpawns[] = {{
{rows(spawns)}
}};
""")
    print(f"Sigma 3 enemy spawns: {len(spawns)} normal markers (omitted hard IDs {sorted(HARD_ONLY_IDS)})")


def _earth_enabler_rect(scene):
    node = scene["VisibleOnScreenEnabler2D"]
    px, py = godot.world_pos(node, scene)
    rx, ry, rw, rh = map(float, re.fullmatch(r"Rect2\(([^)]+)\)", node.props["rect"])[1].split(","))
    return (px + rx, py + ry, px + rx + rw, py + ry + rh)


def export_enemy_art(tex3ds, write_header):
    # Only BreakingUnderwaterEarth needs a Sigma 3 enemy atlas; all other 11 types reuse existing atlases.
    atlas = BossAtlas(256, 256)
    clips = {
        BREAKING_EARTH: {"default": "EARTH_CRUMBLE"},
    }
    steps, anims = pack_animations(atlas, clips, ticks_per_second=60, cumulative_timing=clips)

    _, _, scene = godot.parse(RES / BREAKING_EARTH)
    sizes = rect_sizes(RES / BREAKING_EARTH)
    shadow = scene["AnimatedSprite2D/Shadow"]
    debris_paths = (
        "Objects/BreakingUnderwaterEarth/earthParticle.png",
        "Enemies/water_boss/rocksBrokenPart1.png",
        "Enemies/water_boss/rocksBrokenPart4.png",
    )
    debris = []
    for path in debris_paths:
        with Image.open(RES / "assets/sprites" / path) as image:
            debris.append(atlas.add(image.convert("RGBA")))

    script = (RES / "scripts/Objects/breaking_underwater_earth.gd").read_text(encoding="utf-8")
    commit = int(re.search(r"animated_sprite_2d\.frame < (\d+)", script)[1])
    shadow_rgba = [round(float(c) * 255) for c in shadow.props["modulate"][6:-1].split(",")]
    solid = shape_rect(scene["."], "CollisionShape2D", scene, sizes, scene, sizes)
    trigger = shape_rect(scene["."], "ShapeCast2D", scene, sizes, scene, sizes)
    enabler = _earth_enabler_rect(scene)
    shadow_offset = godot.vec(shadow, "position")

    atlas.layout(bounds=(atlas.image.width - 1, atlas.image.height - 1))
    width = pow2(max(x + w + 1 for x, _, w, _ in atlas.rects))
    height = pow2(max(y + h + 1 for _, y, _, h in atlas.rects))
    assert width <= atlas.image.width and height <= atlas.image.height
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "sigma3_enemies", atlas.image.crop((0, 0, width, height)))

    write_header("enemy_art", f"""constexpr int ENEMY_ART_WIDTH = {width}, ENEMY_ART_HEIGHT = {height};
struct ArtRect {{ int x, y, w, h; }};
struct ArtStep {{ int rect, ticks, centerX2, centerY2; }};
struct ArtClip {{ int start, count, loop; }};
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
constexpr collision::Rect EARTH_SOLID = {float_row(solid)};
constexpr collision::Rect EARTH_TRIGGER = {float_row(trigger)};
constexpr collision::Rect EARTH_ENABLER = {float_row(enabler)};
constexpr float EARTH_SHADOW_OFFSET_X = {cpp_float(shadow_offset[0])};
constexpr float EARTH_SHADOW_OFFSET_Y = {cpp_float(shadow_offset[1])};
constexpr unsigned char earthShadowRgba[] = {row(map(str, shadow_rgba))};
constexpr int EARTH_COMMIT_FRAME = {commit};
constexpr int earthDebris[] = {{ {", ".join(map(str, debris))} }};
""")
    print(f"Sigma 3 enemies: {len(atlas.rects)} sprites (BreakingUnderwaterEarth only), "
          f"{width}x{height} RGBA5551 ({width * height * 2 // 1024} KiB in RAM)")


def export_enemies(tex3ds, nodes, write_header):
    export_spawns(nodes, write_header)
    export_enemy_art(tex3ds, write_header)
