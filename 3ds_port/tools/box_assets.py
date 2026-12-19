"""Bake the lighting and damage appearance of Godot's boxes."""

from PIL import Image

import audit_godot_stage as godot
from sprite_lighting import light_profile


def bake_box_frames(frames, resources, box_nodes, sprite_name, *, ambient_energy, ambient_level):
    """Shade untrimmed, centered sprites using the box scene and stage's ambient settings."""
    light_exts, _, light_scene = godot.parse(resources / "scenes/FX/small_light.tscn")
    gradient = resources / godot.res_path(light_scene["."].props["texture"], light_exts)
    sprite = box_nodes[sprite_name]
    assert sprite.props.get("centered", "true") == "true"
    mask = int(sprite.props["light_mask"])
    sx, sy = godot.vec(sprite, "scale", (1, 1))
    x, y = godot.world_pos(sprite, box_nodes)
    ox, oy = godot.vec(sprite, "offset")
    lights = []
    # box.gd and large_box.gd add ambient_level to both lights.
    for name, adjustment in (("SelfLight", -0.2), ("GlowLight", 0.0)):
        light = box_nodes[name]
        assert int(light.props["range_item_cull_mask"]) & mask
        _, _, sample = light_profile(light, gradient, energy_offset=ambient_level + adjustment)
        lx, ly = godot.world_pos(light, box_nodes)
        lights.append((lx, ly, sample))

    for frame in frames:
        lit = frame.copy()
        pixels = lit.load()
        for py in range(lit.height):
            for px in range(lit.width):
                r, g, b, a = pixels[px, py]
                if a == 0:
                    continue
                wx = x + (ox + px + 0.5 - lit.width / 2) * sx
                wy = y + (oy + py + 0.5 - lit.height / 2) * sy
                samples = [sample(wx - lx, wy - ly) for lx, ly, sample in lights]
                # Godot's Compatibility renderer adds the local lights and subtracts
                # the ambient directional light, multiplying both by the source texel.
                pixels[px, py] = tuple(
                    min(255, round(c * (1 - ambient_energy + sum(light) / 255)))
                    for c, light in zip((r, g, b), zip(*samples))
                ) + (a,)
        yield lit


def bake_box_hit(sprite, brightness=1.0):
    rgba = sprite.split()
    # Godot's Color(5, 5, 100) multiplies the art before the framebuffer clamps it.
    rgb = [channel.point([min(255, round(value * multiplier * brightness)) for value in range(256)])
           for channel, multiplier in zip(rgba, (5, 5, 100))]
    return Image.merge("RGBA", (*rgb, rgba[3]))


def pack_box_hit_clip(atlas, source_image, steps, clips, name, hit_name, brightness):
    _, start, count, loop = next(clip for clip in clips if clip[0] == name)
    hit_steps = [(atlas.add(bake_box_hit(source_image(rect), brightness)), *placement)
                 for rect, *placement in steps[start:start + count]]
    clips.append((hit_name, len(steps), count, loop))
    steps.extend(hit_steps)
    return [step[0] for step in hit_steps]
