"""Export Sigma 1 enemy spawn markers and stage-specific sprites."""

import re
from PIL import Image, ImageOps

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
HEAD_BANGER = "scenes/Enemies/head_banger.tscn"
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


def export_caterkiller_lighting(atlas, steps, anims, ambient):
    exts, _, nodes = godot.parse(RES / CATERKILLER)
    body, eye = "AnimatedSprite2D", "AnimatedSprite2D/Eye"
    sprite_for_rect = {
        rect: (eye if name.startswith("CATER_EYE_") else body)
        for name, start, count, _ in anims if name.startswith("CATER_")
        for rect, *_ in steps[start:start + count]
    }
    lights = [scene_light(RES, exts, nodes, name, energy_offset=AMBIENT_LEVEL)
              for name in ("SelfLight", "GlowLight")]
    origins = [godot.world_pos(nodes[sprite], nodes) for sprite in (body, eye)]
    # caterkiller.gd _ready() positions the mirrored body, eye and lights individually.
    flipped_body_x = 11
    flipped_eye_x = flipped_body_x - 5
    flipped = [(flipped_body_x, origins[0][1]), (flipped_eye_x, origins[1][1])]
    flipped_lights = [(mask, (x, y), sample)
                      for (mask, (_, y), sample), x in zip(lights, (7, 8))]
    rect_count = max(sprite_for_rect) + 1
    lit_by_facing = []
    for mirror, positions, profiles in ((False, origins, lights), (True, flipped, flipped_lights)):
        lit = [-1] * rect_count
        for rect, sprite in sprite_for_rect.items():
            frame = atlas.images[rect]
            if mirror:
                frame = ImageOps.mirror(frame)
            lit[rect] = atlas.add(next(bake_sprite_frames(
                [frame], nodes, sprite, profiles, ambient_energy=ambient,
                origin=positions[1 if sprite == eye else 0],
            )))
        lit_by_facing.append(row(map(str, lit)))
    positions = [row(cpp_float(value) for point in facing for value in point)
                 for facing in (origins, flipped)]
    return f"""constexpr float caterkillerOrigins[][4] = {{
{rows(positions)}
}};
constexpr int caterkillerLitRects[][{rect_count}] = {{
{rows(lit_by_facing)}
}};
"""


def export_enemy_art(tex3ds, nodes, write_header):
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
    ambient = float(nodes["AmbientLight"].props["energy"])
    cater_lighting = export_caterkiller_lighting(atlas, steps, anims, ambient)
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

    # Odd-sized projectile frames can sample an adjacent texel at a subpixel edge.
    atlas.layout(bounds=atlas.image.size, padding=1)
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
{cater_lighting}{"".join(lit_tables)}constexpr DebrisPart caterkillerDebris[] = {{
{rows(cater_debris)}
}};
constexpr DebrisPart explodingPlatformDebris[] = {{
{rows(ep_debris)}
}};
""")
    print(f"Sigma 1 enemies: {len(atlas.rects)} sprites, {width}x{height} RGBA5551 "
          f"({width * height * 2 // 1024} KiB in RAM)")


def export_head_banger_lighting(tex3ds, nodes, write_header):
    ambient = float(nodes["AmbientLight"].props["energy"])
    _, _, sigma3 = godot.parse(RES / "scenes/Levels/sigma3_level.tscn")
    assert float(sigma3["AmbientLight"].props["energy"]) == ambient
    exts, _, enemy = godot.parse(RES / HEAD_BANGER)
    origin = godot.world_pos(enemy["AnimatedSprite2D"], enemy)
    # Both EnemyBase and HeadBanger apply the fortress entry energy.
    self_light, glow = [scene_light(RES, exts, enemy, name, energy_offset=2 * AMBIENT_LEVEL)
                        for name in ("SelfLight", "GlowLight")]
    glow_mask, (glow_x, glow_y), glow_sample = glow
    atlas = BossAtlas(256, 256)
    steps, clips = [], []
    for facing in ("LEFT", "RIGHT"):
        mirror = facing == "RIGHT"
        lights = (self_light, (glow_mask, (-glow_x if mirror else glow_x, glow_y), glow_sample))

        def light_frame(_path, _clip, _index, frame):
            if mirror:
                frame = ImageOps.mirror(frame)
            return next(bake_sprite_frames([frame], enemy, "AnimatedSprite2D", lights,
                                           ambient_energy=ambient))

        poses = {name: f"LIT_{name.upper()}_{facing}" for name in ("idle", "shoot")}
        facing_steps, facing_clips = pack_animations(
            atlas, {HEAD_BANGER: poses}, trim=True, cumulative_timing=(HEAD_BANGER,), transform=light_frame,
        )
        clips.extend((clip, start + len(steps)) for clip, start, _, _ in facing_clips)
        steps.extend((rect, center_x2, center_y2) for rect, _, center_x2, center_y2 in facing_steps)

    atlas.layout(bounds=(atlas.image.width - 1, atlas.image.height - 1))
    assert all(0 <= x < x + w < atlas.image.width and 0 <= y < y + h < atlas.image.height
               for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "sigma_head_banger", atlas.image)
    write_header("head_banger_lighting", f"""constexpr float HEAD_BANGER_SPRITE_X = {cpp_float(origin[0])};
constexpr float HEAD_BANGER_SPRITE_Y = {cpp_float(origin[1])};
struct LitHeadBangerRect {{ int x, y, w, h; }};
struct LitHeadBangerStep {{ int rect, centerX2, centerY2; }};
enum LitHeadBangerClip {{
{rows(f"{name} = {start}" for name, start in clips)}
}};
constexpr LitHeadBangerRect litHeadBangerRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr LitHeadBangerStep litHeadBangerSteps[] = {{
{table_rows(steps)}
}};
""")


def export_enemies(tex3ds, nodes, write_header):
    export_spawns(nodes, write_header)
    export_enemy_art(tex3ds, nodes, write_header)
    export_head_banger_lighting(tex3ds, nodes, write_header)
