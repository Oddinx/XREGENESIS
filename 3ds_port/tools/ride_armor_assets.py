"""Shared Ride Armor clips and optional stage-specific body lighting."""

import re

from PIL import Image

import audit_godot_stage as godot
from make_fire_entities_assets import FitAtlas
from make_gameplay_assets import pack_animations, table_rows
from sprite_lighting import bake_sprite_frames, scene_light


RIDE_ARMOR_SCENE = "scenes/Player/ride_armor.tscn"
RIDE_ARMOR_CLIPS = {
    ("SpriteFrames_v2tdq", "sittingEmpty"): "RIDE_ARMOR_PARKED",
    ("SpriteFrames_v2tdq", "idle"): "RIDE_ARMOR_IDLE",
    ("SpriteFrames_v2tdq", "walking"): "RIDE_ARMOR_WALK",
    ("SpriteFrames_v2tdq", "dash"): "RIDE_ARMOR_DASH",
    ("SpriteFrames_v2tdq", "endDash"): "RIDE_ARMOR_END_DASH",
    ("SpriteFrames_v2tdq", "jump"): "RIDE_ARMOR_JUMP",
    ("SpriteFrames_v2tdq", "landing"): "RIDE_ARMOR_LANDING",
    ("SpriteFrames_v2tdq", "punch"): "RIDE_ARMOR_PUNCH",
    ("SpriteFrames_v2tdq", "dashPunch"): "RIDE_ARMOR_DASH_PUNCH",
    ("SpriteFrames_v2tdq", "jumpPunch"): "RIDE_ARMOR_JUMP_PUNCH",
    ("SpriteFrames_v2tdq", "sitUp"): "RIDE_ARMOR_SIT_UP",
    ("SpriteFrames_v2tdq", "sitDown"): "RIDE_ARMOR_SIT_DOWN",
}


def pack_ride_pilot(atlas, resources, scene, body_clips, animations):
    """Pack the synchronized cockpit overlays in the order of the body steps."""
    exts, _, nodes = godot.parse(resources / scene)
    names = {name: clip for (_, clip), name in body_clips.items()}
    body = [(names[name], start, count) for name, start, count, _ in animations if name in names]
    start = body[0][1]
    count = sum(size for _, _, size in body)
    assert body[-1][1] + body[-1][2] == start + count
    rows = [[] for _ in range(count)]
    for layer in ("Helmet", "Arms", "Chest", "Chest2", "Ribbon"):
        node = nodes["RideArmorSprite/" + layer]
        resource = node.props["sprite_frames"].split('"')[1]
        raw = FitAtlas()
        steps, clips = pack_animations(raw, {scene: {(resource, clip): clip for clip in names.values()}},
                                       trim=True)
        by_clip = {name: steps[first:first + size] for name, first, size, _ in clips}
        dx, dy = godot.vec(node, "position")
        for clip, first, size in body:
            cels = by_clip[clip]
            for i in range(size):
                # Godot clamps set_frame_and_progress to the layer's last cel.
                rect, _, cx2, cy2 = cels[min(i, len(cels) - 1)]
                index = -1
                if rect >= 0 and raw.images[rect].getchannel("A").getbbox():
                    index = atlas.add(raw.images[rect])
                rows[first - start + i].append((index, cx2 + round(dx * 2), cy2 + round(dy * 2)))

    hint = nodes["Hint"]
    with Image.open(resources / godot.res_path(hint.props["texture"], exts)) as src:
        hint_index = atlas.add(src.convert("RGBA"))
    hx, hy = godot.vec(hint, "position")
    bx, by = godot.vec(nodes["RideArmorSprite"], "position")
    table = "\n".join("    { " + ", ".join("{ %d, %d, %d }" % cel for cel in cels) + " },"
                      for cels in rows)
    return f"""constexpr int rideArmorStepStart = {start};
constexpr rideArmor::Cel rideArmorPilot[][rideArmor::PILOT_LAYERS] = {{
{table}
}};
constexpr rideArmor::Cel rideArmorHint = {{ {hint_index}, {round(2 * (hx - bx))}, {round(2 * (hy - by))} }};
"""


def pack_lit_ride_armor(atlas, resources, *, ambient_energy, ambient_level):
    """Return the lit rect for either facing, in the shared Ride Armor step order."""
    raw = FitAtlas()
    steps, _ = pack_animations(raw, {RIDE_ARMOR_SCENE: RIDE_ARMOR_CLIPS}, trim=True)
    exts, _, nodes = godot.parse(resources / RIDE_ARMOR_SCENE)
    sprite_name = "RideArmorSprite"
    center_x, _ = godot.world_pos(nodes[sprite_name], nodes)
    script = (resources / "scripts/Player/ride_armor.gd").read_text(encoding="utf-8")
    glow_left_x = float(re.search(
        r"if direction == -1 and glow_light\.position\.x == [\d.]+:\s*glow_light\.position\.x = ([\d.]+)",
        script)[1])
    white, glow = (scene_light(resources, exts, nodes, name, energy_offset=ambient_level)
                   for name in ("SelfLight", "GlowLight"))
    # The renderer still flips the art. Mirror the light positions back into the raw frame.
    def mirror(light, world_x):
        mask, (_, y), sample = light
        return mask, (2 * center_x - world_x, y), lambda dx, dy: sample(-dx, dy)

    facing_lights = ((white, glow), (mirror(white, white[1][0]), mirror(glow, glow_left_x)))
    frames = {}
    for rect, _, cx2, cy2 in steps:
        key = rect, cx2, cy2
        if rect >= 0 and key not in frames:
            frames[key] = tuple(atlas.add(next(bake_sprite_frames(
                [raw.images[rect]], nodes, sprite_name, lights,
                ambient_energy=ambient_energy, placement=(cx2 / 2, cy2 / 2))))
                for lights in facing_lights)
    return [frames.get((rect, cx2, cy2), (-1, -1)) for rect, _, cx2, cy2 in steps]
