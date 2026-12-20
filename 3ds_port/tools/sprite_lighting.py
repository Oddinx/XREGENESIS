"""Sample an additive Godot PointLight2D during asset export."""

from PIL import Image

import audit_godot_stage as godot


def scene_light(resources, exts, nodes, name, *, energy_offset=0.0):
    """Resolve a direct or instanced point light and keep its item mask and position."""
    light = nodes[name]
    texture = godot.res_path(light.props.get("texture"), exts)
    if texture is None:
        scene = godot.instance_path(light, exts).removeprefix("res://")
        template_exts, _, template = godot.parse(resources / scene)
        texture = godot.res_path(template["."].props["texture"], template_exts)
    _, _, sample = light_profile(light, resources / texture, energy_offset=energy_offset)
    return int(light.props.get("range_item_cull_mask", 1)), godot.world_pos(light, nodes), sample


def bake_sprite_frames(frames, nodes, name, lights, *, ambient_energy, placement=(0, 0),
                       modulate=None, origin=None):
    """Bake a subtractive directional light and additive point lights into sprite art."""
    sprite = nodes[name]
    centered = sprite.props.get("centered", "true") == "true"
    mask = int(sprite.props.get("light_mask", 1))
    lights = [(pos, sample) for light_mask, pos, sample in lights if mask & light_mask]
    sx, sy = godot.vec(sprite, "scale", (1, 1))
    x, y = godot.world_pos(sprite, nodes) if origin is None else origin
    ox, oy = godot.vec(sprite, "offset")
    if modulate is None:
        color = sprite.props.get("modulate", "Color(1, 1, 1, 1)")
        modulate = tuple(map(float, color[6:-1].split(",")))
    if "self_modulate" in sprite.props:
        color = sprite.props["self_modulate"]
        modulate = tuple(a * float(b) for a, b in zip(modulate, color[6:-1].split(",")))
    for frame in frames:
        lit = frame.copy()
        pixels = lit.load()
        left = x + placement[0] + (ox + 0.5 - (lit.width / 2 if centered else 0)) * sx
        top = y + placement[1] + (oy + 0.5 - (lit.height / 2 if centered else 0)) * sy
        for py in range(lit.height):
            for px in range(lit.width):
                r, g, b, a = pixels[px, py]
                if a == 0:
                    continue
                wx, wy = left + px * sx, top + py * sy
                summed = [0, 0, 0]
                for (lx, ly), sample in lights:
                    for i, strength in enumerate(sample(wx - lx, wy - ly)):
                        summed[i] += strength
                rgb = tuple(min(255, round(c * k * (1 - ambient_energy + strength / 255)))
                            for c, k, strength in zip((r, g, b), modulate, summed))
                pixels[px, py] = (*rgb, round(a * modulate[3]))
        yield lit


def light_profile(light, texture, *, energy_offset=0.0, color=None):
    """Return half extents and an RGB sampler in pixels relative to the light center."""
    assert light.props.get("blend_mode", "0") == "0"
    with Image.open(texture) as image:
        gradient = image.convert("RGBA")
    sx, sy = godot.vec(light, "scale", (1, 1))
    scale = float(light.props.get("texture_scale", 1))
    energy = float(light.props.get("energy", 1)) + energy_offset
    r, g, b, a = color or tuple(map(float, light.props.get("color", "Color(1, 1, 1, 1)")[6:-1].split(",")))
    light_w, light_h = gradient.width * sx * scale, gradient.height * sy * scale
    samples = gradient.resize((gradient.width * 8, gradient.height * 8), Image.Resampling.BILINEAR)

    def sample(x, y):
        u, v = x / light_w + 0.5, y / light_h + 0.5
        if not (0 <= u < 1 and 0 <= v < 1):
            return (0, 0, 0)
        pixel = samples.getpixel((int(u * samples.width), int(v * samples.height)))
        return tuple(round(v * color * a * energy * pixel[3] / 255) for v, color in zip(pixel[:3], (r, g, b)))

    return light_w * 0.5, light_h * 0.5, sample
