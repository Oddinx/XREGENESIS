"""Sample an additive Godot PointLight2D during asset export."""

from PIL import Image

import audit_godot_stage as godot


def light_profile(light, texture, *, energy_offset=0.0, color=None):
    """Return half extents and an RGB sampler in pixels relative to the light center."""
    assert light.props.get("blend_mode", "0") == "0"
    with Image.open(texture) as image:
        gradient = image.convert("RGBA")
    sx, sy = godot.vec(light, "scale", (1, 1))
    scale = float(light.props.get("texture_scale", 1))
    energy = float(light.props["energy"]) + energy_offset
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
