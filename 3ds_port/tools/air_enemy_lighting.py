"""Bake the Air Stage's enemy sprite lighting in the stage atlas."""

import re

from PIL import ImageOps

import audit_godot_stage as godot
from make_gameplay_assets import ANIMATIONS, EXTRA_ANIMATIONS, pack_animations, table_rows
from make_swamp_stage_assets import rows, row
from sprite_lighting import bake_sprite_frames, scene_light

PHUNTER = "scenes/Enemies/phunter.tscn"
BIRDY = "scenes/Enemies/birdy.tscn"
PUSHER = "scenes/Enemies/pusher.tscn"
COPTER = "scenes/Enemies/copter.tscn"
DRIVER = "scenes/Enemies/cannon_driver.tscn"
GROUND_CANNON = "scenes/Enemies/ground_cannon.tscn"
STORK = "scenes/Enemies/stork.tscn"
AIR_CANNON = "scenes/Enemies/air_cannon.tscn"
JAMMINGER = "scenes/Enemies/jamminger.tscn"

REUSED_CLIPS = {
    PHUNTER: {name: id_ for name, id_ in ANIMATIONS[PHUNTER].items() if id_.startswith("PHUNTER_")},
    BIRDY: EXTRA_ANIMATIONS[BIRDY],
    PUSHER: EXTRA_ANIMATIONS[PUSHER],
    COPTER: {"idle": "COPTER_IDLE"},
    DRIVER: {"idle": "DRIVER_IDLE", "shooting": "DRIVER_SHOOT", "damaged": "DRIVER_DAMAGED"},
    GROUND_CANNON: {"idle": "GROUND_IDLE", "shooting": "GROUND_SHOOT"},
    STORK: {("SpriteFrames_uith3", "default"): "STORK_BODY", ("SpriteFrames_j5ufl", "default"): "STORK_JETS"},
}
MIRRORED = (PHUNTER, BIRDY, PUSHER, DRIVER, STORK)
BODY = "AnimatedSprite2D"


def read_enemy_lights(resources, path, level_energy):
    exts, _, nodes = godot.parse(resources / path)
    lights = {}
    for n in nodes.values():
        if n.name not in ("SelfLight", "GlowLight", "GlowLight2"):
            continue
        if n.props.get("enabled") == "false" and path != AIR_CANNON:
            continue
        energy_offset = level_energy
        if path == PHUNTER and n.name == "SelfLight":
            energy_offset -= 0.05  # phunter.gd _ready
        if path == PUSHER:
            energy_offset += level_energy  # pusher.gd adds the stage value after EnemyBase.
        if path == AIR_CANNON and n.name == "GlowLight":
            # This light is a child of the rotating sprite, outside EnemyBase's lookup.
            energy_offset = 0.0
        lights[n.name] = scene_light(resources, exts, nodes, n.path, energy_offset=energy_offset)
    return nodes, lights


def sprite_profile(path, clip, frame, direction):
    """The sprite position and the light changes driven by each Godot animation."""
    sprite, origin, moving, hidden = BODY, None, {}, ()
    if path == PHUNTER:
        origin = (6 * direction, -4)
        if clip == "idle":
            moving["GlowLight"] = (0, -15)
        elif clip == "run":
            moving["GlowLight"] = (4 * direction, -13)
        elif clip == "shoot":
            early_or_late = frame <= 2 or frame >= 16
            moving["GlowLight"] = (2 * direction, -13) if early_or_late else (4 * direction, -11)
    elif path == BIRDY and clip == "flying":
        moving["GlowLight"] = (8 * direction, -4)
    elif path == DRIVER:
        damaged = clip == "damaged"
        dy = 40 if damaged else 0
        moving["GlowLight"] = (10 * direction, -50 + dy)
        moving["GlowLight2"] = (3 * direction, -33 + dy)
        if damaged:
            origin = (0, 9)
            moving["SelfLight"] = (6, 0)
    elif path == GROUND_CANNON and (clip != "shooting" or frame == 0):
        hidden = ("GlowLight2",)
    elif path == STORK and clip == "STORK_JETS":
        sprite = BODY + "/Jets"
        origin = (-22 * direction, 4)
    elif path == JAMMINGER and clip == "default":
        sprite = BODY + "/Prop"
    elif path == AIR_CANNON:
        if clip == "CANNON_JET":
            sprite = "Jet"
        elif (clip == "CANNON_IDLE" or (clip == "CANNON_CLOSE" and frame == 4) or
              (clip == "CANNON_OPEN" and frame < 2) or (clip == "CANNON_SHOOTING" and frame > 9)):
            hidden = ("GlowLight",)
    return sprite, origin, moving, hidden


def bake_enemy_frame(path, clip, frame_index, frame, mirror, nodes, lighting, ambient):
    sprite, origin, moving, hidden = sprite_profile(path, clip, frame_index, 1 if mirror else -1)
    lights = [(mask, moving.get(name, pos), sample)
              for name, (mask, pos, sample) in lighting.items() if name not in hidden]
    if mirror:
        frame = ImageOps.mirror(frame)
    # The renderer applies Jet's authored opacity.
    rgba = (1, 1, 1, 1) if sprite == "Jet" else None
    return next(bake_sprite_frames([frame], nodes, sprite, lights, ambient_energy=ambient,
                                   modulate=rgba, origin=origin))


def pack_lighting(atlas, resources, level, native_clips, native_animations):
    clips = {**native_clips, **REUSED_CLIPS}
    directional = level["AmbientLight"]
    assert directional.props["blend_mode"] == "1"
    ambient = float(directional.props["energy"])
    select = (resources / "scripts/Menu/stage_select.gd").read_text(encoding="utf-8")
    level_energy = float(re.search(r'ambient_level = ([\d.]+)\s+if GameManager\.air_level_complete:', select)[1])
    scenes = {path: read_enemy_lights(resources, path, level_energy) for path in clips}

    def bake(path, key, frame_index, frame, mirror):
        clip = clips[path][key] if isinstance(key, tuple) else key
        return bake_enemy_frame(path, clip, frame_index, frame, mirror, *scenes[path], ambient)

    steps = []
    starts = [{}, {}, {}]
    for variant, selected in enumerate((clips, {path: clips[path] for path in MIRRORED},
                                       {PHUNTER: clips[PHUNTER]})):
        transform = None if variant == 2 else (
            lambda path, key, frame_index, frame: bake(path, key, frame_index, frame, variant == 1))
        frames, animations = pack_animations(atlas, selected, trim=True, transform=transform)
        starts[variant].update((name, len(steps) + start) for name, start, _, _ in animations)
        steps.extend(frames)
    names = ["LIT_" + name for name in starts[0]]
    entries = [row(map(str, (left, starts[1].get(name, left), starts[2].get(name, -1))))
               for name, left in starts[0].items()]
    return f'''enum LitClip {{ {", ".join(names)} }};
constexpr int litStarts[][3] = {{
{rows(entries)}
}};
constexpr AnimStep litSteps[] = {{
{table_rows(steps)}
}};
constexpr LitClip nativeLitClips[] = {{
{rows("LIT_" + name for name, *_ in native_animations)}
}};
'''
