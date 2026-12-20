"""Pack the boss warning sprites and their Godot AnimationPlayer tracks."""

import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image, ImageChops, ImageOps

import audit_godot_stage as godot
from make_fire_entities_assets import FitAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds

SCENE = "scenes/Menu/warning_label.tscn"

# Endpoints in the original 291x63 cel, before trimming. These spans still
# contain the original red RGB pixels, but their alpha is zero in the PNG.
# Restore just the missing spans, including when they are visible in the reveal.
STROKE_GAPS = (
    ((23, 18), (22, 22)), ((33, 43), (34, 47)),  # W, left strokes
    ((44, 20), (45, 24)), ((57, 6), (56, 10)),   # W, right strokes
    ((68, 16), (67, 19)), ((57, 41), (56, 44)),  # A
    ((112, 15), (113, 17)), ((112, 43), (113, 45)),  # R
    ((249, 9), (248, 12)), ((248, 43), (249, 45)), ((271, 40), (270, 44)),  # G
)


def restore_outline(_scene, _clip, _frame, image):
    pixels = image.load()
    for (x0, y0), (x1, y1) in STROKE_GAPS:
        start, end = pixels[x0, y0], pixels[x1, y1]
        if not start[3] or not end[3]:
            continue
        assert start == end
        for y in range(y0 + 1, y1):
            x = int(x0 + (x1 - x0) * (y - y0) / (y1 - y0) + 0.5)
            r, g, b, alpha = pixels[x, y]
            assert (r, g, b) == start[:3], (x, y)
            if not alpha:
                pixels[x, y] = (r, g, b, 255)
    return image


def timeline():
    path = SOURCE / SCENE
    scene = path.read_text(encoding="utf-8")
    animation, = (body for name, body in sections(scene)
                  if name.startswith('sub_resource type="Animation" ') and 'resource_name = "warning"' in body)
    tracks = {}
    for body in re.split(r'^tracks/\d+/type = "[^"]+"\n', animation, flags=re.M)[1:]:
        node = re.search(r'NodePath\("([^"]+)"\)', body)[1]
        times = re.search(r'"times": PackedFloat32Array\(([^)]+)\)', body)[1]
        ticks = [round(float(value) * 60) for value in times.split(", ")]
        values = re.search(r'"values": \[([\s\S]+?)\]\n}', body)[1]
        assert all(a < b for a, b in zip(ticks, ticks[1:])), node
        tracks[node] = ticks, values

    def keys(symbol, node, prop, read):
        ticks, raw = tracks[f"{node}:{prop}"]
        values = read(raw)
        assert len(ticks) == len(values), (node, prop)
        return f"constexpr BossWarningKey {symbol}[] = {{\n{table_rows(zip(ticks, values))}\n}};"

    def alpha(raw):
        return [round(float(color.split(", ")[3]) * 255) for color in re.findall(r'Color\(([^)]+)\)', raw)]

    face, shadow = "AnimatedSprite2D", "AnimatedSprite2D/Shadow"
    clip = []
    for symbol, node in (("warningFace", face), ("warningShadow", shadow)):
        clip.append(keys(symbol + "Frames", node, "frame", lambda values: list(map(int, values.split(", ")))))
        clip.append(keys(symbol + "Alpha", node, "self_modulate", alpha))
    ticks, raw = tracks["."]
    methods = re.findall(r'"method": &"([^"]+)"', raw)
    assert len(ticks) == len(methods)
    pulse_ticks = [tick for tick, method in zip(ticks, methods) if method == "_play_warning_sound"]
    spawn_tick, = (tick for tick, method in zip(ticks, methods) if method == "_start_boss_fight")
    end_ticks, face_visibility = tracks[f"{face}:visible"]
    assert face_visibility == "true, false" and end_ticks == [0, 232]
    assert tracks[f"{shadow}:visible"][0][-1] == end_ticks[-1]
    _, _, nodes = godot.parse(path)
    fx, fy = godot.vec(nodes[face], "position")
    sx, sy = godot.vec(nodes[shadow], "position")
    params = [
        f"constexpr int WARNING_END_TICK = {end_ticks[-1]};",
        f"constexpr int WARNING_SPAWN_TICK = {spawn_tick};",
        f"constexpr int warningPulseTicks[] = {{ {', '.join(map(str, pulse_ticks))} }};",
        f"constexpr float WARNING_FACE_X = {fx - 192:.6f}f, WARNING_FACE_Y = {fy - 108:.6f}f;",
        f"constexpr float WARNING_SHADOW_X = {sx:.6f}f, WARNING_SHADOW_Y = {sy:.6f}f;",
    ]
    return "\n".join(params + clip)


def main():
    source = FitAtlas()
    frames, _ = pack_animations(source, {SCENE: {"default": "WARNING"}}, trim=True,
                                transform=restore_outline)
    assert len(frames) == 7 and frames[0][0] < 0
    assert all(index >= 0 for index, *_ in frames[1:])

    atlas = FitAtlas(512, 256)
    padding = 1
    packed = []
    for index, _, x2, y2 in frames[1:]:
        # Keep adjacent cels outside the sampled rectangle, even at an edge.
        cell = atlas.add(ImageOps.expand(source.images[index], border=padding))
        packed.append((cell, x2, y2))
    atlas.layout()
    assert all(x + w < atlas.width and y + h < atlas.height for x, y, w, h in atlas.rects)

    rows = ["    { 0, 0, 0, 0, 0, 0 },"]
    for (cell, x2, y2), (source_index, *_) in zip(packed, frames[1:]):
        x, y, w, h = atlas.rects[cell]
        rect = (x + padding, y + padding, x + w - padding, y + h - padding)
        assert atlas.image.crop(rect).tobytes() == source.images[source_index].tobytes()
        rows.append("    { %d, %d, %d, %d, %d, %d }," %
                    (rect[0], rect[1], w - 2 * padding, h - 2 * padding, x2, y2))

    output = ROOT / "romfs/boss_warning.t3x"
    output.parent.mkdir(exist_ok=True)
    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as folder:
        png = Path(folder) / "boss_warning.png"
        preview = Path(folder) / "quantized.png"
        atlas.image.save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-p", str(preview), "-o", str(output), str(png)],
                       check=True)
        # Verify the converter preserves the restored strokes and the remaining transparent pixels.
        with Image.open(preview) as converted:
            mask = converted.convert("RGBA").getchannel("A")
        assert ImageChops.difference(mask, atlas.image.getchannel("A")).getbbox() is None

    header = ROOT / "generated/boss_warning_data.h"
    header.parent.mkdir(exist_ok=True)
    header.write_text(
        "// Generated by tools/make_boss_warning_assets.py.\n#pragma once\n\n"
        "struct BossWarningFrame { int x, y, w, h, centerX2, centerY2; };\n"
        "struct BossWarningKey { int tick, value; };\n"
        "constexpr BossWarningFrame bossWarningFrames[] = {\n" + "\n".join(rows) + "\n};\n" +
        timeline() + "\n",
        encoding="utf-8",
    )
    print(f"Boss warning: {atlas.width}x{atlas.height} RGBA5551, {output.stat().st_size:,} bytes packed")


if __name__ == "__main__":
    main()
