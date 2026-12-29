"""Export Water's normal-mode markers and new enemy artwork."""

import re

from PIL import Image

import audit_godot_stage as godot
import make_stage_assets as stage
from ambient_palette import bake_display_curve
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import pack_animations, table_rows
from make_lighting_assets import world_matrix
from make_snow_stage_assets import pow2
from make_swamp_stage_assets import cpp_float, float_row, row, rows
from sprite_lighting import bake_sprite_frames, scene_light

RES = stage.RESOURCES
TYPES = {
    "hoppersr": ("ENEMY_HOPPER_SR", 2),
    "battonbone": ("ENEMY_BATTON_BONE", 7),
    "clam": ("ENEMY_CLAM", 9),
    "propfish": ("ENEMY_PROP_FISH", 22),
    "victoroid": ("ENEMY_VICTOROID", 3),
    "telly": ("ENEMY_TELLY", 10),
    "tombort": ("ENEMY_TOMBORT", 5),
    "jellyfish": ("ENEMY_JELLY_FISH", 14),
    "utuborita": ("ENEMY_UTUBORITA", 8),
}


def export_spawns(nodes, write_header):
    script = (RES / "scripts/Levels/water_level.gd").read_text(encoding="utf-8")
    spawner = script.split("func _spawner(", 1)[1].split("\nfunc ", 1)[0]
    final = int(re.search(r"^\s*final_checkpoint = (\d+)", script, re.M)[1])
    assert final == 4
    # LevelBase passes the index in the Marker2D child list.
    markers = [n for n in nodes.values() if n.parent == "SpawnPoints" and n.type == "Marker2D"]
    spawns = {}
    hard = set()
    for ids, body in re.findall(r"^\t\t([0-9, ]+):\n((?:\t\t\t[^\n]*\n)+)", spawner, re.M):
        indices = list(map(int, ids.split(",")))
        if 'if GameManager.difficulty == "hard"' in body:
            hard.update(indices)
            continue
        tank = re.search(r"_spawn_(etank|heartpowerup)_water\(spawnPointPos\)", body)
        direction, kind = ("0", tank[1]) if tank else re.search(
            r'Enemies\.spawn_enemy\(spawnPointPos, enemy_name, (-?\d+), "(\w+)", self\)', body
        ).groups()
        for i in indices:
            assert markers[i].name == f"SpawnPoint{i}"
            # GDScript match takes the first branch when #14 matches twice.
            spawns.setdefault(i, (kind, int(direction), world_matrix(markers[i], nodes).point(0, 0)))
    assert hard == set(range(104, 112)) and set(spawns) == set(range(117)) - hard
    assert spawns[14][:2] == ("propfish", -1)
    assert spawns[43][0] == "etank" and spawns[44][0] == "heartpowerup"
    spawns = dict(sorted(spawns.items()))
    counts = {kind: count for kind, (_, count) in TYPES.items()}
    counts["breakingunderwaterearth"] = 27
    for kind, count in counts.items():
        assert sum(spawn[0] == kind for spawn in spawns.values()) == count, kind

    entries = [
        f"    {row([TYPES[kind][0], *map(cpp_float, pos), str(direction), 'false', 'false'])}, // #{i}"
        for i, (kind, direction, pos) in spawns.items() if kind in TYPES
    ]
    write_header("enemy_spawns", f'''#include "../source/enemy_types.h"

constexpr int WATER_FINAL_ENEMY_CHECKPOINT = {final};
constexpr EnemySpawn waterEnemySpawns[] = {{
{chr(10).join(entries)}
}};
constexpr float waterEtankSpawn[] = {float_row(spawns[43][2])};
constexpr float waterHeartSpawn[] = {float_row(spawns[44][2])};
''')
    return spawns


ANIMATIONS = {
    "scenes/Enemies/clam.tscn": {
        "idle": "CLAM_IDLE", "open": "CLAM_OPEN", "attack": "CLAM_ATTACK", "close": "CLAM_CLOSE",
    },
    "scenes/Enemies/prop_fish.tscn": {
        ("SpriteFrames_je88h", "default"): "PROP_FISH_BODY",
        ("SpriteFrames_1lcrj", "default"): "PROP_FISH_FIN",
    },
    "scenes/Enemies/victoroid.tscn": {
        "idle": "VICTOROID_IDLE", "idleHurt": "VICTOROID_HURT",
        "shootStraight": "VICTOROID_STRAIGHT", "shootDown": "VICTOROID_DOWN",
        "shootStraightHurt": "VICTOROID_STRAIGHT_HURT", "shootDownHurt": "VICTOROID_DOWN_HURT",
        "saber": "VICTOROID_DYING_SABER",
    },
    "scenes/Enemies/jelly_fish.tscn": {
        "default": "JELLY_RISE", "fall": "JELLY_FALL",
        "transitionToDefault": "JELLY_START_RISE", "transitionToFall": "JELLY_START_FALL",
    },
    "scenes/Enemies/utuborita.tscn": {
        "appear": "UTUBORITA_APPEAR", "disappear": "UTUBORITA_HIDE",
        "idle": "UTUBORITA_IDLE", "attack": "UTUBORITA_ATTACK",
    },
}

DEBRIS = {
    "clam": ("brokenPart", (1, 2, 3, 4)),
    "prop_fish": ("brokenParts", (1, 2, 3, 4)),
    "victoroid": ("brokenPart", (1, 2, 3, 4)),
    "jelly_fish": ("jellyFishBrokenPart", (1, 3, 2, 4)),
    "utuborita": ("UtuboritaBrokenPart", (1, 2, 2, 2)),
}


def add_image(atlas, path):
    with Image.open(RES / "assets/sprites" / path) as image:
        return atlas.add(image.convert("RGBA"))


def prop_fish_lighting(atlas, ambient):
    scene = "scenes/Enemies/prop_fish.tscn"
    exts, _, nodes = godot.parse(RES / scene)
    source = (RES / godot.res_path(nodes["."].props["script"], exts)).read_text(encoding="utf-8")
    energies = tuple(map(float, re.findall(r"glow_light\.energy = ([\d.]+) \+ GameManager\.ambient_level", source)))
    assert len(energies) == 6
    glow_energy = float(nodes["GlowLight"].props["energy"])
    self_light = scene_light(RES, exts, nodes, "SelfLight", energy_offset=ambient)
    glow = [scene_light(RES, exts, nodes, "GlowLight", energy_offset=ambient + energy - glow_energy)
            for energy in energies]

    def light_frame(_, key, frame_index, frame):
        body = ANIMATIONS[scene][key] == "PROP_FISH_BODY"
        sprite = "AnimatedSprite2D" if body else "AnimatedSprite2D/finSprite"
        lights = (self_light, glow[frame_index]) if body else (self_light,)
        return next(bake_sprite_frames((frame,), nodes, sprite, lights, ambient_energy=ambient))

    clips = {key: name + "_LIT" for key, name in ANIMATIONS[scene].items()}
    return pack_animations(atlas, {scene: clips}, trim=True, cumulative_timing=(scene,), transform=light_frame)


def export_enemy_lights(write_header, ambient):
    gradients = {}
    definitions = []
    parsed = {}
    scenes = {
        "jelly": ("jelly_fish", ("SelfLight", "BackLight", "WorldLight", "GlowLight")),
        "utuborita": ("utuborita", ("SelfLight", "GlowLight")),
    }
    for label, (filename, lights) in scenes.items():
        exts, _, nodes = godot.parse(RES / f"scenes/Enemies/{filename}.tscn")
        parsed[label] = exts, nodes
        definitions.append(f'constexpr unsigned {label}SpriteMask = {nodes["AnimatedSprite2D"].props["light_mask"]};')
        for name in lights:
            light = nodes[name]
            template_path = godot.instance_path(light, exts)
            template_props = {}
            if template_path:
                template_exts, _, template = godot.parse(RES / template_path.removeprefix("res://"))
                template_props = template["."].props
            props = template_props | light.props
            path = godot.res_path(light.props["texture"], exts) if "texture" in light.props else godot.res_path(template_props["texture"], template_exts)
            if path not in gradients:
                with Image.open(RES / path) as source:
                    assert source.width == source.height
                    image = source.convert("RGBA").resize((32, 32), Image.Resampling.BILINEAR)
                    samples = [round((r + g + b) * a / (3 * 255)) for r, g, b, a in image.getdata()]
                    gradients[path] = f"enemyLightGradient{len(gradients)}", source.width, samples
            gradient, width, _ = gradients[path]
            assert godot.vec(light, "scale", (1, 1)) == (1, 1)
            radius = width * 0.5 * float(props.get("texture_scale", "1"))
            # EnemyBase._ready updates SelfLight, WorldLight and GlowLight. BackLight keeps its scene energy.
            energy = float(props.get("energy", "1")) + (0 if name == "BackLight" else ambient)
            rgb = tuple(map(float, props.get("color", "Color(1, 1, 1, 1)")[6:-1].split(",")))
            values = row([*map(cpp_float, (*godot.vec(light, "position"), radius)),
                          float_row(c * energy * rgb[3] for c in rgb[:3]), props["range_item_cull_mask"], gradient])
            definitions.append(f"constexpr EnemyLight {label}{name} = {values};")

    exts, nodes = parsed["utuborita"]
    script = (RES / godot.res_path(nodes["."].props["script"], exts)).read_text(encoding="utf-8")
    for animation, count in (("attack", 11), ("idle", 4)):
        block = re.search(rf'animation == "{animation}":\s+match animated_sprite_2d\.frame:(.*?)glow_light\.light_on\(\)',
                          script, re.S)[1]
        positions = [None] * count
        for frames, x, y in re.findall(r"([\d, ]+):\s+glow_light\.position = Vector2\((-?\d+) \* - direction, (-?\d+)\)", block):
            for frame in map(int, frames.split(",")):
                positions[frame] = float_row((-int(x), int(y)))
        assert all(positions)
        definitions.append(f"constexpr float utuborita{animation.title()}Glow[][2] = {row(positions)};")

    arrays = [f'constexpr unsigned char {name}[] = {{\n{rows(", ".join(map(str, values[i:i + 32])) for i in range(0, len(values), 32))}\n}};'
              for name, _, values in gradients.values()]
    write_header("enemy_lights", f'''namespace water::enemies {{
struct EnemyLight {{ float x, y, radius; float rgb[3]; unsigned mask; const unsigned char* gradient; }};
constexpr int ENEMY_LIGHT_GRADIENT_SIZE = 32;
{chr(10).join(arrays)}
{chr(10).join(definitions)}
}}
''')


def export_enemies(tex3ds, export_texture, write_header, ambient):
    export_enemy_lights(write_header, ambient)
    atlas = BossAtlas()
    steps, animations = pack_animations(atlas, ANIMATIONS, trim=True, cumulative_timing=ANIMATIONS)
    lit_steps, lit_clips = prop_fish_lighting(atlas, ambient)
    animations.extend((name, start + len(steps), count, loop) for name, start, count, loop in lit_clips)
    steps.extend(lit_steps)
    debris = [
        f"constexpr int {stem}Debris[] = {row(str(add_image(atlas, f'Enemies/{stem}/{prefix}{i}.png')) for i in ids)};"
        for stem, (prefix, ids) in DEBRIS.items()
    ]
    fin = add_image(atlas, "Enemies/prop_fish/brokenFin.png")
    arm = add_image(atlas, "Enemies/victoroid/brokenArm.png")
    laser = add_image(atlas, "FX/laserShot.png")
    atlas.layout(bounds=(512, 512))
    width, height = (max(8, pow2(max(r[i] + r[i + 2] for r in atlas.rects))) for i in range(2))
    assert all(0 <= x < x + w <= width and 0 <= y < y + h <= height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "water_enemies", bake_display_curve(atlas.image.crop((0, 0, width, height))))
    write_header("enemy_art", f'''namespace water::enemies {{
struct ArtRect {{ int x, y, w, h; }};
struct ArtStep {{ int rect, ticks, centerX2, centerY2; }};
struct ArtClip {{ int start, count, loop; }};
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
{chr(10).join(debris)}
constexpr int BROKEN_FIN = {fin}, BROKEN_ARM = {arm}, LASER_RECT = {laser};
}}
''')
