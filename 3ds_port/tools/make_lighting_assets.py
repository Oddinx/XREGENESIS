#!/usr/bin/env python3
"""Export the 2D lights of the Intro, Fire and Swamp levels for the 3DS.

``romfs/light_radial.t3x``
    One 64x64 RGB565 radial falloff (quadratic, in R, G and B) that
    every light of every level shares.

``generated/lighting_data.h``
    Per level: the DirectionalLight2D ("AmbientLight": color, energy,
    blend_mode) and a static table of PointLight2D (world position, radius in
    pixels, color, energy, blend_mode).  Positions add the position, rotation
    and scale of every ancestor present in the level scene, and the lights that
    live inside instanced sub-scenes (small/large light, spinning/swinging
    light, Fire wall light) are expanded here.

Triangle and spot masks are approximated with one round light placed at the
middle of the beam.  Lights that are moved by scripts at run time (moving
walls, bridge parts, boss death flashes) are not exported.

Nothing inside ``Regenesisresources/`` is written to.
"""
from __future__ import annotations

import math
import os
import re
import sys
from pathlib import Path

from PIL import Image

SCRIPT_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPT_DIR))

import audit_godot_stage as godot  # noqa: E402
from make_fx_assets import find_devkitpro, find_tex3ds, pack_texture  # noqa: E402

ROOT = SCRIPT_DIR.parent
RESOURCES = ROOT.parent / "Regenesisresources"
LEVELS = RESOURCES / "scenes" / "Levels"
GRADIENTS = RESOURCES / "assets" / "sprites" / "Gradients"
ROMFS_DIR = ROOT / "romfs"
GENERATED_DIR = ROOT / "generated"
HEADER = GENERATED_DIR / "lighting_data.h"
RADIAL_PNG = GENERATED_DIR / "light_radial_a8.png"
RADIAL_T3X = ROMFS_DIR / "light_radial.t3x"

LEVEL_NAMES = ("intro", "fire", "swamp")
ROUND_TEXTURES = {
    "roundGradient": 64.0,
    "roundMediumGradient": 256.0,
    "roundLargeGradient": 512.0,
    "roundGradient16": 16.0,
    "roundGradientPixel": 16.0,
}
BEAM_TEXTURES = {"triangleGradientSoft": 1100.0, "triangleGradient": 1100.0}
BEAM_ENERGY_SCALE = 0.6
BEAM_RADIUS_SCALE = 0.45
FIRE_WALL_LIGHT_ENERGY = 0.65  # wall_light.gd animates 0.3..1.0
INTRO_BRIDGE_LIGHT_GROUPS = ("FX/BridgeLights", "FX/LampLights")
INTRO_BRIDGE_BEAM_GROUP = "Landscape/BridgeLights"
FIRE_SPIKE_LIGHT_GROUP = "FX/SpikeLights"

COLOR_RE = re.compile(r"Color\(\s*([-\d.e]+)\s*,\s*([-\d.e]+)\s*,\s*([-\d.e]+)")
FLOAT_RE = re.compile(r"^\s*([-\d.e]+)\s*$")


def number(node, key, default):
    match = FLOAT_RE.match(node.props.get(key, ""))
    return float(match.group(1)) if match else default


def color(node):
    match = COLOR_RE.search(node.props.get("color", ""))
    if not match:
        return (1.0, 1.0, 1.0)
    return tuple(max(0.0, min(1.0, float(v))) for v in match.groups())


class Matrix:
    """2x3 affine matrix: x' = a*x + c*y + tx, y' = b*x + d*y + ty."""

    def __init__(self, a=1.0, b=0.0, c=0.0, d=1.0, tx=0.0, ty=0.0):
        self.a, self.b, self.c, self.d, self.tx, self.ty = a, b, c, d, tx, ty

    @staticmethod
    def local(position, rotation, scale):
        cs, sn = math.cos(rotation), math.sin(rotation)
        return Matrix(cs * scale[0], sn * scale[0], -sn * scale[1], cs * scale[1],
                      position[0], position[1])

    def __mul__(self, o):
        return Matrix(
            self.a * o.a + self.c * o.b, self.b * o.a + self.d * o.b,
            self.a * o.c + self.c * o.d, self.b * o.c + self.d * o.d,
            self.a * o.tx + self.c * o.ty + self.tx, self.b * o.tx + self.d * o.ty + self.ty)

    def point(self, x, y):
        return (self.a * x + self.c * y + self.tx, self.b * x + self.d * y + self.ty)

    def scale(self):
        return max(math.hypot(self.a, self.b), math.hypot(self.c, self.d))


def local_matrix(node):
    scale = godot.vec(node, "scale", (1.0, 1.0))
    return Matrix.local(godot.vec(node, "position"), number(node, "rotation", 0.0), scale)


def world_matrix(node, by_path):
    matrix = local_matrix(node)
    parent = node.parent
    while parent is not None:
        found = by_path.get(parent)
        if found is None:
            parent = parent.rsplit("/", 1)[0] if "/" in parent else (None if parent == "." else ".")
            continue
        matrix = local_matrix(found) * matrix
        parent = found.parent
    return matrix


def hidden(node, by_path):
    cur = node
    while cur is not None:
        if cur.props.get("visible") == "false" or cur.props.get("enabled") == "false":
            return True
        cur = by_path.get(cur.parent) if cur.parent is not None else None
    return False


def light(matrix, offset, radius, col, energy, blend):
    x, y = matrix.point(offset[0], offset[1])
    return {"x": round(x), "y": round(y), "radius": max(1, round(radius)),
            "color": tuple(round(c * 255) for c in col), "energy": round(energy, 3),
            "blend": blend}


def point_light(node, by_path, texture_name, extra=None, energy=None):
    """One PointLight2D (or an instance of small/large light) as a table row."""
    matrix = world_matrix(node, by_path)
    if extra is not None:
        matrix = matrix * extra
    scale = number(node, "texture_scale", 1.0) * matrix.scale()
    offset = godot.vec(node, "offset")
    blend = int(number(node, "blend_mode", 0))
    value = number(node, "energy", 1.0) if energy is None else energy
    if texture_name in BEAM_TEXTURES:
        size = BEAM_TEXTURES[texture_name]
        return light(matrix, offset, size * scale * BEAM_RADIUS_SCALE, color(node),
                     value * BEAM_ENERGY_SCALE, blend)
    size = ROUND_TEXTURES.get(texture_name, 64.0)
    return light(matrix, offset, size * 0.5 * scale, color(node), value, blend)


def intro_bridge_light(node):
    return node.parent in INTRO_BRIDGE_LIGHT_GROUPS or (
        node.type == "PointLight2D" and (node.parent or "").startswith(f"{INTRO_BRIDGE_BEAM_GROUP}/"))


def intro_baked_light(node):
    return node.parent in ("FX/SpotLight", "FX/RedLights", "FX/GreenLights", "FX/OrangeLights")


def collect(level):
    exts, nodes, by_path = godot.parse(LEVELS / f"{level}_level.tscn")
    ambient = None
    lights = []
    skipped = 0
    for node in nodes:
        if hidden(node, by_path) or (level == "intro" and (intro_bridge_light(node) or intro_baked_light(node))):
            continue
        if level == "fire" and node.parent == FIRE_SPIKE_LIGHT_GROUP:
            continue  # The spike glow is packed with the tiles its mask affects.
        if node.type == "DirectionalLight2D" and ambient is None:
            col = color(node)
            ambient = {"color": tuple(round(c * 255) for c in col),
                       "energy": number(node, "energy", 1.0),
                       "blend": int(number(node, "blend_mode", 0))}
            continue
        instance = godot.instance_path(node, exts)
        name = Path(instance).stem if instance else ""
        if node.type == "PointLight2D":
            texture = godot.res_path(node.props.get("texture"), exts)
            if not texture or "Gradients/" not in texture:
                skipped += 1  # GradientTexture1D: boss death flashes
                continue
            lights.append(point_light(node, by_path, Path(texture).stem))
        elif name == "small_light":
            lights.append(point_light(node, by_path, "roundGradient"))
        elif name == "large_light":
            lights.append(point_light(node, by_path, "roundMediumGradient"))
        elif name == "spinning_light":
            # The two rotating beams stay out, only the two round lamps remain.
            base = world_matrix(node, by_path)
            for dx in (17.0, -17.0):
                lights.append(light(base, (dx, 0.0), 32.0 * 0.5 * base.scale(),
                                    (1.0, 1.0, 1.0), 0.1, 0))
        elif name == "swinging_light":
            base = world_matrix(node, by_path)
            lights.append(light(base, (0.0, 5.0 + 122.76),
                                1100.0 * 0.2 * base.scale() * BEAM_RADIUS_SCALE,
                                (1.0, 1.0, 1.0), 0.8 * BEAM_ENERGY_SCALE, 0))
            lights.append(light(base, (0.0, 19.0), 32.0 * 0.7 * base.scale(),
                                (1.0, 1.0, 1.0), 0.4, 0))
        elif name == "wall_light" and "fire_level" in instance:
            base = world_matrix(node, by_path)
            lights.append(light(base, (0.0, 0.0), 128.0 * base.scale(),
                                (1.0, 1.0, 1.0), FIRE_WALL_LIGHT_ENERGY, 0))
    lights = [item for item in lights if item["blend"] != 1 and item["energy"] > 0.0]
    return ambient or {"color": (255, 255, 255), "energy": 0.0, "blend": 1}, lights, skipped


def write_header(data):
    out = ["/* Generated by tools/make_lighting_assets.py -- do not edit. */",
           "#pragma once", "", "#include <stdint.h>", "", "namespace lightdata {", "",
           "struct LightDef", "{", "\tint16_t x, y;", "\tuint16_t radius;",
           "\tuint8_t r, g, b;", "\tuint8_t blend;  /* 0 add, 2 mix */", "\tfloat energy;", "};", "",
           "struct AmbientDef", "{", "\tuint8_t r, g, b;",
           "\tuint8_t blend;  /* DirectionalLight2D.blend_mode: 0 add, 1 sub, 2 mix */",
           "\tfloat energy;", "};", ""]
    for level, (ambient, lights, _) in data.items():
        up = level.upper()
        out.append(f"static constexpr AmbientDef {up}_AMBIENT = {{ {ambient['color'][0]}, "
                   f"{ambient['color'][1]}, {ambient['color'][2]}, {ambient['blend']}, "
                   f"{ambient['energy']}f }};")
        out.append(f"static constexpr int {up}_LIGHT_COUNT = {len(lights)};")
        out.append(f"static constexpr LightDef {up}_LIGHTS[{max(1, len(lights))}] = {{")
        for item in lights:
            out.append(f"\t{{ {item['x']}, {item['y']}, {item['radius']}, {item['color'][0]}, "
                       f"{item['color'][1]}, {item['color'][2]}, {item['blend']}, "
                       f"{item['energy']}f }},")
        if not lights:
            out.append("\t{ 0, 0, 0, 0, 0, 0, 0, 0.0f },")
        out.append("};")
        out.append("")
    out.extend(intro_projectile_lights())
    out.extend(fire_scene_lights())
    out.append("} // namespace lightdata")
    GENERATED_DIR.mkdir(parents=True, exist_ok=True)
    HEADER.write_text("\n".join(out) + "\n", encoding="utf-8")


def intro_projectile_lights():
    from intro_bridge_lights import intro_entry_ambient
    from make_stage_assets import STAGE_LAYERS

    _, _, intro = godot.parse(LEVELS / "intro_level.tscn")
    entry_ambient = intro_entry_ambient(RESOURCES)
    masks = [intro[f"TileMap/{name}"].props["light_mask"] for name, *_ in STAGE_LAYERS]
    out = [f"constexpr float INTRO_SHOT_AMBIENT = {entry_ambient}f;",
           "constexpr unsigned introTileMasks[] = { " + ", ".join(masks) + " };",
           f'constexpr unsigned INTRO_DECORATION_MASK = {intro["TileMap/Back2"].props["light_mask"]};',
           "struct IntroEnemyShotLight { float x, y, radius, energy; unsigned mask; };",
           "constexpr IntroEnemyShotLight introEnemyShotLights[] = {"]
    for name in ("hunter_shot", "carrier_missle"):
        exts, _, nodes = godot.parse(RESOURCES / f"scenes/FX/{name}.tscn")
        light = nodes["WorldLight"]
        texture = godot.res_path(light.props["texture"], exts)
        assert Path(texture).stem == "roundGradient" and color(light) == (1, 1, 1)
        x, y = godot.vec(light, "position")
        radius = ROUND_TEXTURES["roundGradient"] * number(light, "texture_scale", 1.0) * 0.5
        energy = number(light, "energy", 1.0) + entry_ambient
        out.append(f'    {{ {x:g}, {y:g}, {radius:g}, {energy:.6f}f, {light.props["range_item_cull_mask"]} }},')
    out.extend(["};", ""])

    _, _, teleport = godot.parse(RESOURCES / "scenes/FX/teleport.tscn")
    back_light = teleport["Sprite2D/BackLight"]
    script = (RESOURCES / "scripts/FX/teleport.gd").read_text(encoding="utf-8")
    zero_color = tuple(float(channel) for channel in
                       re.search(r"back_light\.color = Color\(([^)]+)\)", script)[1].split(",")[:3])
    radius = ROUND_TEXTURES["roundGradient"] * number(back_light, "texture_scale", 1.0) * 0.5
    energy = number(back_light, "energy", 1.0) + entry_ambient
    out.extend([f'constexpr unsigned INTRO_TELEPORT_LIGHT_MASK = {back_light.props["range_item_cull_mask"]};',
                f"constexpr float INTRO_TELEPORT_LIGHT_RADIUS = {radius:.6f}f;",
                "constexpr float introTeleportLightRgb[][3] = {"])
    for rgb in (color(back_light), zero_color):
        out.append("    { " + ", ".join(f"{channel * energy:.6f}f" for channel in rgb) + " },")
    return out + ["};", ""]


def fire_scene_lights():
    from make_fire_stage_assets import FIRE_LAYERS

    exts, _, nodes = godot.parse(LEVELS / "fire_level.tscn")
    masks = [str(nodes[f"Tileset/{name}"].props.get("light_mask", 1)) for name in FIRE_LAYERS]
    fixture_scene = "res://scenes/FX/fire_level/wall_light.tscn"
    _, _, fixture_nodes = godot.parse(RESOURCES / fixture_scene.removeprefix("res://"))
    rows = []
    for node in nodes.values():
        if hidden(node, nodes):
            continue
        fixture = godot.instance_path(node, exts) == fixture_scene
        if node.parent in ("FX/WorldLights", "FX/TankLight", "FX/BlueWallLights"):
            light = node
            size = ROUND_TEXTURES["roundGradient"]
        elif fixture:
            light = fixture_nodes["LargeLight"]
            size = ROUND_TEXTURES["roundMediumGradient"]
        else:
            continue
        x, y = godot.world_pos(node, nodes)
        sx, sy = godot.vec(light, "scale", (1, 1))
        radius = size * number(light, "texture_scale", 1.0) * 0.5
        energy = 1.0 if fixture else number(light, "energy", 1.0)
        rgb = ", ".join(f"{c * energy:.6f}f" for c in color(light))
        rows.append(f'    {{ {x:.4f}f, {y:.4f}f, {radius * sx:.4f}f, {radius * sy:.4f}f, '
                    f'{{ {rgb} }}, {light.props["range_item_cull_mask"]}, {int(fixture)} }},')
    return [
        "constexpr unsigned fireTileMasks[] = { " + ", ".join(masks) + " };",
        "struct FireSceneLight { float x, y, rx, ry; float rgb[3]; unsigned mask; bool flickers; };",
        "constexpr FireSceneLight fireSceneLights[] = {", *rows, "};", "",
    ]


def write_radial(tex3ds):
    """64x64 RGB565: the falloff lives in R, G and B (quadratic, exactly 0 at the edge)."""
    pixels = Image.new("RGB", (64, 64))
    px = pixels.load()
    for y in range(64):
        for x in range(64):
            d = min(1.0, math.hypot(x - 31.5, y - 31.5) / 32.0)
            v = round(255 * (1.0 - d) ** 2)
            px[x, y] = (v, v, v)
    GENERATED_DIR.mkdir(parents=True, exist_ok=True)
    pixels.save(RADIAL_PNG)
    pack_texture(RADIAL_PNG, tex3ds, RADIAL_T3X, "rgb565")


def main():
    tex3ds = find_tex3ds(find_devkitpro())
    data = {level: collect(level) for level in LEVEL_NAMES}
    for level, (ambient, lights, skipped) in data.items():
        print(f"{level}: ambient {ambient}, {len(lights)} PointLight2D "
              f"({skipped} gradient-1D flashes skipped)")
    write_header(data)
    write_radial(tex3ds)
    print(f"wrote {HEADER} and {RADIAL_T3X}")


if __name__ == "__main__":
    main()
