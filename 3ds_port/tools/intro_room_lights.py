"""Bake Intro's room and rail fixtures into its existing atlases."""

from PIL import Image

import audit_godot_stage as godot
from ambient_palette import INTRO_FOREGROUND_GAIN, display_luminance_rgb
from make_lighting_assets import color, hidden, intro_baked_light, number, world_matrix


def load_room_lights(scene, resources, layers, *, select=intro_baked_light):
    exts, _, nodes = godot.parse(scene)
    ambient = nodes["AmbientLight"]
    assert ambient.props["blend_mode"] == "1" and color(ambient) == (1.0, 1.0, 1.0)
    base = 1.0 - float(ambient.props["energy"])
    walls = (nodes["Objects/BreakableIntroWall"], nodes["Objects/BreakableIntroWall4"])
    bounds = tuple(godot.world_pos(wall, nodes)[0] for wall in walls)
    gradients, lights = {}, []
    for node in nodes.values():
        if not select(node) or hidden(node, nodes):
            continue
        texture = godot.res_path(node.props.get("texture"), exts)
        if texture is None:
            template_path = godot.instance_path(node, exts).removeprefix("res://")
            template_exts, _, template = godot.parse(resources / template_path)
            texture = godot.res_path(template["."].props["texture"], template_exts)
        if texture not in gradients:
            with Image.open(resources / texture) as image:
                gradients[texture] = image.convert("RGBA")
        gradient = gradients[texture]
        matrix = world_matrix(node, nodes)
        scale = number(node, "texture_scale", 1.0)
        size_x, size_y = gradient.width * scale, gradient.height * scale
        x, y = matrix.point(*godot.vec(node, "offset"))
        rx = (abs(matrix.a) * size_x + abs(matrix.c) * size_y) * 0.5
        ry = (abs(matrix.b) * size_x + abs(matrix.d) * size_y) * 0.5
        determinant = matrix.a * matrix.d - matrix.b * matrix.c
        assert number(node, "blend_mode", 0) == 0
        energy = number(node, "energy", 1.0)
        axes = (matrix.d / (determinant * size_x), -matrix.c / (determinant * size_x),
                -matrix.b / (determinant * size_y), matrix.a / (determinant * size_y))
        rgb = tuple(c * energy / 255**2 for c in color(node))
        area = x - rx, y - ry, x + rx, y + ry
        lights.append((int(node.props["range_item_cull_mask"]), area, (x, y, axes, rgb, gradient)))
    return bounds, base, {layer: [(area, source) for mask, area, source in lights
                                   if mask & int(nodes[f"TileMap/{layer}"].props["light_mask"])]
                          for layer in layers}


def overlapping_sources(lights, x, y, width, height):
    return [source for (left, top, right, bottom), source in lights
            if x < right and x + width > left and y < bottom and y + height > top]


def bake_room_image(image, x, y, base, sources, tint=(255, 255, 255)):
    lit = image.copy()
    pixels = lit.load()
    for py in range(image.height):
        for px in range(image.width):
            r, g, b, alpha = pixels[px, py]
            if not alpha:
                continue
            gains = [base, base, base]
            for lx, ly, (du_dx, du_dy, dv_dx, dv_dy), rgb, gradient in sources:
                dx, dy = x + px + 0.5 - lx, y + py + 0.5 - ly
                u, v = 0.5 + du_dx * dx + du_dy * dy, 0.5 + dv_dx * dx + dv_dy * dy
                if 0 <= u < 1 and 0 <= v < 1:
                    cr, cg, cb, ca = gradient.getpixel((int(u * gradient.width), int(v * gradient.height)))
                    for channel, value in enumerate((cr, cg, cb)):
                        gains[channel] += value * ca * rgb[channel]
            rgb = tuple(max(0.0, min(255.0, channel * grade * gain / 255))
                        for channel, grade, gain in zip((r, g, b), tint, gains))
            pixels[px, py] = (*display_luminance_rgb(rgb), alpha)
    return lit


def bake_room_tiles(scene, resources, layers, cells, size, canvas, pictures, numbers, animated, frames, animations):
    (left, right), base, light_layers = load_room_lights(scene, resources, [layer[0] for layer in layers])
    slots = {slot: (start, count, phase) for slot, start, count, phase in animations}
    columns = canvas.width // size
    packed = {}
    foreground_curve = tuple(min(255, round(value * INTRO_FOREGROUND_GAIN)) for value in range(256))
    foreground_lut = foreground_curve * 3 + tuple(range(256))

    def append(tile, reuse=True):
        digest = tile.tobytes()
        if reuse and digest in packed:
            return packed[digest]
        index = len(pictures)
        x, y = index % columns * size, index // columns * size
        assert y + size <= canvas.height, "Intro room lights exceed the existing tile atlas"
        canvas.paste(tile, (x, y))
        pictures.append(tile)
        if reuse:
            packed[digest] = index
        return index

    overrides = []
    for layer, *tint in layers:
        entries = []
        for x, y, *key in cells[layer]:
            wx, wy = x * size, y * size
            sources = overlapping_sources(light_layers[layer], wx, wy, size, size)
            if not sources and not left <= wx + size * 0.5 < right:
                continue
            slot = animated.get((layer, x, y))
            if slot is None:
                clip = ((numbers[tuple(key)], 0),)
            else:
                start, count, phase = slots[slot]
                clip = frames[start:start + count]
            lit_frames = [(bake_room_image(pictures[index], wx, wy, base, sources, tint), ticks)
                          for index, ticks in clip]
            if layer in ("Mid", "Front"):
                lit_frames = [(tile.point(foreground_lut), ticks) for tile, ticks in lit_frames]
            if slot is None:
                index = append(lit_frames[0][0])
            else:
                first = len(frames)
                frames.extend((append(tile), ticks) for tile, ticks in lit_frames)
                index = append(lit_frames[0][0], reuse=False)
                animations.append((index, first, count, phase))
            entries.append((x, y, index))
        overrides.append(entries)
    return (left, right), overrides


def write_room_tiles(path, report, bounds, overrides):
    arrays, layers = [], []
    for layer, entries in enumerate(overrides):
        if not entries:
            layers.append("    { nullptr, 0 },")
            continue
        keys = sorted(((y - report["min_y"]) * report["width"] + x - report["min_x"], tile)
                      for x, y, tile in entries)
        name = f"introRoomLayer{layer}"
        rows = "\n".join(f"    {{ {cell}, {tile} }}," for cell, tile in keys)
        arrays.append(f"constexpr IntroRoomTile {name}[] = {{\n{rows}\n}};")
        layers.append(f"    {{ {name}, {len(entries)} }},")
    path.write_text("\n".join([
        "// Generated by tools/intro_room_lights.py.", "#pragma once", "",
        f"constexpr float INTRO_ROOM_LEFT = {bounds[0]:.3f}f, INTRO_ROOM_RIGHT = {bounds[1]:.3f}f;",
        "struct IntroRoomTile { unsigned cell; unsigned short tile; };",
        "struct IntroRoomLayer { const IntroRoomTile* tiles; unsigned count; };", *arrays,
        "constexpr IntroRoomLayer introRoomLayers[] = {", *layers, "};", "",
    ]), encoding="utf-8")
