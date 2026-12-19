"""Pack Subterra Scorpion (desert_boss), his babies, projectiles and arena dialogue."""

import csv
import json
import math
import re
from pathlib import Path

from PIL import Image

import audit_godot_stage as godot
from make_desert_stage_assets import particle_ramp, particle_resource, particle_values
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_snow_boss_assets import TallAtlas, write_atlas
from make_stage_assets import find_devkitpro, find_tex3ds
from make_swamp_stage_assets import cpp_float, row, rows
from sprite_lighting import light_profile

BOSS = "scenes/Enemies/Desert_Boss/"
BODY = BOSS + "desert_boss.tscn"
BABY = BOSS + "desert_boss_baby.tscn"
ANIMATIONS = {
    BODY: {
        ("SpriteFrames_uyk1s", "blastAttack"): "BLAST_ATTACK",
        ("SpriteFrames_uyk1s", "bury"): "BURY",
        ("SpriteFrames_uyk1s", "dying"): "DYING",
        ("SpriteFrames_uyk1s", "dyingSaber"): "DYING_SABER",
        ("SpriteFrames_uyk1s", "idle"): "IDLE",
        ("SpriteFrames_uyk1s", "intro"): "INTRO",
        ("SpriteFrames_uyk1s", "tailAttack"): "TAIL_ATTACK",
        ("SpriteFrames_uyk1s", "tailAttackBig"): "TAIL_ATTACK_BIG",
        ("SpriteFrames_uyk1s", "unbury"): "UNBURY",
        ("SpriteFrames_btg6u", "default"): "MOUTH",
    },
    BABY: {
        ("SpriteFrames_l4rbq", "attack"): "BABY_ATTACK",
        ("SpriteFrames_l4rbq", "idle"): "BABY_IDLE",
        ("SpriteFrames_l4rbq", "unbury"): "BABY_UNBURY",
    },
    BOSS + "desert_boss_shot.tscn": {
        ("SpriteFrames_8jdip", "hit"): "SHOT_HIT",
        ("SpriteFrames_8jdip", "shoot"): "SHOT_SHOOT",
    },
    BOSS + "desert_boss_shot_big.tscn": {
        ("SpriteFrames_8jdip", "hit"): "SHOT_BIG_HIT",
        ("SpriteFrames_8jdip", "shoot"): "SHOT_BIG_SHOOT",
    },
    BOSS + "desert_boss_shot_flash.tscn": {
        ("SpriteFrames_a6rtk", "default"): "BLAST_FLASH",
    },
    "scenes/FX/boss_shot_flash.tscn": {"default": "FLASH"},
    "scenes/Menu/warning_label.tscn": {"default": "WARNING"},
}


def dialogue_rows():
    path = SOURCE / "scripts/Cutscenes/Dialogs/Desert_Level/boss.tres"
    blocks = dict(sections(path.read_text(encoding="utf-8")))
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        translations = {row[0]: row[1] for row in csv.reader(source) if len(row) > 1}
    rows = []
    for key in re.findall(r'SubResource\("([^"]+)"\)', blocks["resource"]):
        body = blocks[f'sub_resource type="Resource" id="{key}"']
        speaker = re.search(r'^speaker = "([^"]+)"', body, re.M)[1]
        text = re.search(r'^text = "([^"]+)"', body, re.M)[1]
        rows.append(({"subterra": "DLG_SUBTERRA", "x": "DLG_X"}[speaker], json.dumps(translations[text])))
    return table_rows(rows)


def blast_shapes():
    def floats(values):
        return "{ " + ", ".join(f"{v:.6f}f" for v in values) + " }"

    _, _, nodes = godot.parse(SOURCE / BODY)
    shapes = []
    for side in ("Left", "Right"):
        shape = nodes[f"DamageBlast/CollisionBlast{side}"]
        coordinates = tuple(map(float, shape.props["polygon"].partition("(")[2][:-1].split(",")))
        assert len(coordinates) == 12
        x, y = godot.vec(shape, "position")
        sx, sy = godot.vec(shape, "scale")
        angle = float(shape.props["rotation"])
        c, s = math.cos(angle), math.sin(angle)
        points = [(x + u * sx * c - v * sy * s, y + u * sx * s + v * sy * c)
                  for u, v in zip(coordinates[::2], coordinates[1::2])]
        xs, ys = zip(*points)
        bounds = min(xs), min(ys), max(xs), max(ys)
        center_x, center_y = sum(xs) / len(xs), sum(ys) / len(ys)
        edges = []
        for (x0, y0), (x1, y1) in zip(points, points[1:] + points[:1]):
            nx, ny = y1 - y0, x0 - x1
            length = math.hypot(nx, ny)
            nx, ny = nx / length, ny / length
            if nx * (center_x - x0) + ny * (center_y - y0) > 0:
                nx, ny = -nx, -ny
            limit = nx * x0 + ny * y0
            assert all(nx * px + ny * py <= limit + 1e-5 for px, py in points)
            edges.append((nx, ny, limit))
        shapes.append("\t{ " + floats(bounds) + ", {\n\t\t" + ",\n\t\t".join(map(floats, edges)) + "\n\t} },")
    return "\n".join(shapes)


def baby_lighting(atlas, frames, clips):
    exts, _, nodes = godot.parse(SOURCE / BABY)
    _, _, level = godot.parse(SOURCE / "scenes/Levels/desert_level.tscn")
    ambient = float(level["AmbientLight"].props["energy"])
    sprite = nodes["AnimatedSprite2D"]
    self_light, glow = (nodes[name] for name in ("SelfLight", "GlowLight"))
    sprite_x, sprite_y = godot.vec(sprite, "position")
    self_x, self_y = godot.vec(self_light, "position")
    script = (SOURCE / godot.res_path(nodes["."].props["script"], exts)).read_text(encoding="utf-8")
    # EnemyBase adds the stage energy after the baby's own SelfLight adjustment.
    adjustment = float(re.search(r"self_light\.energy -= ([\d.]+)", script)[1])
    flipped_self_x = -float(re.search(r"self_light\.position\.x = (-?[\d.]+)", script)[1])
    _, _, sample_self = light_profile(self_light, SOURCE / godot.res_path(self_light.props["texture"], exts),
                                     energy_offset=ambient - adjustment)
    _, _, sample_glow = light_profile(glow, SOURCE / godot.res_path(glow.props["texture"], exts),
                                     energy_offset=ambient)

    # Positions from desert_boss_baby.gd, in unflipped sprite space. GlowLight
    # stays off during emergence and follows the head in the other two clips.
    glow_positions = {
        "BABY_IDLE": [(0, -26), (3, -26), (7, -25), (3, -26)],
        "BABY_ATTACK": [(0, -26), (3, -26), (5, -27), (7, -25), (3, -26), (0, -26),
                        (-3, -28), (0, -28), (5, -27), (0, -28), (-3, -28), (5, -27),
                        (7, -25), (3, -26)],
    }
    variants = {}
    lit_steps = []
    baby_clips = [(name, start, count) for name, start, count, _ in clips if name.startswith("BABY_")]
    first_step = baby_clips[0][1]
    for name, start, count in baby_clips:
        positions = glow_positions.get(name, [None] * count)
        assert len(positions) == count and start == first_step + len(lit_steps)
        for (rect, _, cx2, cy2), glow_pos in zip(frames[start:start + count], positions):
            lit_rects = []
            for sx in (self_x, flipped_self_x):
                key = (rect, sx, glow_pos)
                if rect >= 0 and key not in variants:
                    frame = atlas.images[rect].copy()
                    left = sprite_x + (cx2 - frame.width + 1) * 0.5
                    top = sprite_y + (cy2 - frame.height + 1) * 0.5
                    pixels = frame.load()
                    for y in range(frame.height):
                        for x in range(frame.width):
                            *rgb, alpha = pixels[x, y]
                            if not alpha:
                                continue
                            px, py = left + x, top + y
                            fill = sample_self(px - sx, py - self_y)
                            eye = sample_glow(px - glow_pos[0], py - glow_pos[1]) if glow_pos else (0, 0, 0)
                            pixels[x, y] = tuple(min(255, round(c * (1 - ambient + (f + e) / 255)))
                                                 for c, f, e in zip(rgb, fill, eye)) + (alpha,)
                    variants[key] = atlas.add(frame)
                lit_rects.append(str(variants.get(key, -1)))
            lit_steps.append(row(lit_rects))

    return f"""constexpr float DSB_BABY_SPRITE_Y = {cpp_float(sprite_y)};
constexpr int DSB_BABY_FIRST_STEP = {first_step};
constexpr int desertBabyLitRects[][2] = {{
{rows(lit_steps)}
}};"""


def bake_blast_flash(atlas, frames, flash_nodes):
    flash = flash_nodes["."]
    offset = godot.vec(flash, "offset")
    opacity = particle_values(flash.props["modulate"])[3]
    light = flash_nodes["SelfLight"]
    light_x, light_y = godot.vec(light, "position")
    light_scale = float(light.props["texture_scale"])
    energy = float(light.props["energy"])
    with Image.open(SOURCE / "assets/sprites/Gradients/roundGradient.png") as source:
        gradient = source.convert("L")

    # Approximate SelfLight's local falloff in the opacity mask. RGB preserves it
    # across the RGBA5551 conversion and the GPU composites it over the world.
    flash_gray = 224
    for rect, _, center_x2, center_y2 in frames:
        if rect < 0:
            continue
        image = atlas.images[rect].convert("RGBA")
        assert all(r == g == b == flash_gray for r, g, b, a in image.getdata() if a)
        left = offset[0] + (center_x2 - image.width) * 0.5
        top = offset[1] + (center_y2 - image.height) * 0.5
        light_map = gradient.transform(image.size, Image.Transform.AFFINE, (
            1 / light_scale, 0, gradient.width / 2 + (left - light_x) / light_scale,
            0, 1 / light_scale, gradient.height / 2 + (top - light_y) / light_scale,
        ), resample=Image.Resampling.BILINEAR)
        mask = Image.new("L", image.size)
        mask.putdata([round(a * opacity * (0.45 + 0.55 * min(1, energy * l / 255)))
                      for a, l in zip(image.getchannel("A").getdata(), light_map.getdata())])
        atlas.images[rect] = Image.merge("RGBA", (mask, mask, mask, Image.new("L", image.size, 255)))
    return offset, flash_gray


def blast_visuals(atlas, frames, clips):
    _, _, flash_nodes = godot.parse(SOURCE / BOSS / "desert_boss_shot_flash.tscn")
    _, _, nodes = godot.parse(SOURCE / BODY)
    origin = godot.vec(nodes["GlowLight"], "position")
    _, start, count, _ = next(clip for clip in clips if clip[0] == "BLAST_FLASH")
    offset, flash_gray = bake_blast_flash(atlas, frames[start:start + count], flash_nodes)

    blocks = dict(sections((SOURCE / BODY).read_text(encoding="utf-8")))
    emitters = []
    tail_time = 0.0
    color_ramp = None
    for kind, budget, path in ((1, 112, "Shots/desertParticles.png"),
                              (2, 40, "ChargedShots/chargedDesertParticle.png")):
        left, right = (nodes[f"Particles{kind}{side}"] for side in ("Left", "Right"))
        props = right.props
        lx, ly = godot.vec(left, "position")
        rx, ry = godot.vec(right, "position")
        assert lx == -rx and budget <= int(props["amount"])
        for key in ("amount", "lifetime", "preprocess", "speed_scale"):
            assert left.props.get(key) == props.get(key)
        material = particle_resource(blocks, "ParticleProcessMaterial", props["process_material"])
        left_material = particle_resource(blocks, "ParticleProcessMaterial", left.props["process_material"])
        dx, dy, _ = particle_values(material["direction"])
        assert particle_values(left_material["direction"])[:2] == (-dx, dy)
        assert all(left_material[k] == v for k, v in material.items() if k != "direction")
        assert particle_values(material["gravity"]) == (0, 0, 0) and "emission_shape" not in material
        assert color_ramp is None or color_ramp == material["color_ramp"]
        color_ramp = material["color_ramp"]
        texture = particle_resource(blocks, "CompressedTexture2D", props["texture"])["load_path"]
        assert Path(texture.strip('"')).name.startswith(Path(path).name + "-")
        with Image.open(SOURCE / "assets/sprites/Player" / path) as sprite:
            sprite = sprite.convert("RGBA")
            if kind == 1:
                # SelfLight bleaches the fine grains near the claw. The age ramp
                # colours them gold once they travel out of the lit cloud.
                alpha = sprite.getchannel("A")
                sprite = Image.new("RGBA", sprite.size, (255, 255, 255, 0))
                sprite.putalpha(alpha)
            rect = atlas.add(sprite)
        lifetime, speed_scale = float(props["lifetime"]), float(props.get("speed_scale", 1))
        tail_time = max(tail_time, lifetime / speed_scale)
        angle = math.atan2(dy, dx)
        spread = math.radians(float(material.get("spread", 45)))
        headings = [angle + spread * (2 * i / 31 - 1) for i in range(32)]
        angle_rows = rows(row(map(cpp_float, (math.cos(a), math.sin(a)))) for a in headings)
        values = (rx, ly, ry,
                  float(material["initial_velocity_min"]), float(material["initial_velocity_max"]),
                  float(material["scale_min"]), float(material.get("scale_max", 1)),
                  lifetime, float(props.get("preprocess", 0)), speed_scale)
        emitters.append(row([str(rect), str(budget), *map(cpp_float, values), "{\n" + angle_rows + "\n}"]))

    ramp = particle_ramp(blocks, color_ramp, (1, 1, 1, 1))
    return f"""constexpr float DSB_BLAST_FLASH_X = {cpp_float(origin[0])};
constexpr float DSB_BLAST_FLASH_Y = {cpp_float(origin[1])};
constexpr float DSB_BLAST_FLASH_OFFSET_X = {cpp_float(offset[0])};
constexpr float DSB_BLAST_FLASH_OFFSET_Y = {cpp_float(offset[1])};
constexpr unsigned char DSB_BLAST_FLASH_GRAY = {flash_gray};
constexpr float DSB_BLAST_TAIL_TIME = {cpp_float(tail_time)};
struct DesertBlastHeading {{ float x, y; }};
struct DesertBlastEmitter {{
    int rect, count;
    float originX, leftY, rightY, minSpeed, maxSpeed;
    float minScale, maxScale, lifetime, preprocess, speedScale;
    DesertBlastHeading headings[32];
}};
constexpr DesertBlastEmitter desertBlastEmitters[] = {{
{rows(emitters)}
}};
constexpr unsigned char desertBlastRamp[][4] = {{
{rows(ramp)}
}};"""


def main():
    tex3ds = find_tex3ds(find_devkitpro())
    body = TallAtlas()
    frames, clips = pack_animations(body, ANIMATIONS, trim=True)
    blast = blast_visuals(body, frames, clips)
    baby_lights = baby_lighting(body, frames, clips)

    rect_ids = {}
    boss = SOURCE / "assets/sprites/Enemies/desert_boss"
    bars = SOURCE / "assets/sprites/Menus/HealthBars"
    statics = [
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
        ("TAIL_RIGHT", boss / "tail.png", None),
        ("TAIL_LEFT", boss / "tail2.png", None),
    ] + [(f"BABY_PART{i}", boss / f"babyBrokenPart{i}.png", None) for i in range(1, 5)]
    for name, path, crop in statics:
        with Image.open(path) as src:
            image = src.convert("RGBA")
            rect_ids[name] = body.add(image.crop(crop) if crop else image)

    write_atlas(body, tex3ds, "boss_desert")

    names = "\n".join(f"\tDSB_{name}," for name, *_ in clips)
    ids = "\n".join(f"constexpr int DSB_{name}_RECT = {rect};" for name, rect in rect_ids.items())
    header = f"""// Generated by tools/make_desert_boss_assets.py.
#pragma once

#include "../source/collision_rect.h"
#include "../source/dialog.h"

enum DesertBossClip
{{
{names}
}};

struct DesertBossRect {{ int x, y, w, h; }};
struct DesertBossStep {{ int rect, ticks, centerX2, centerY2; }};
struct DesertBossAnim {{ int start, count, loop; }};
struct DesertBossBlastEdge {{ float nx, ny, limit; }};
struct DesertBossBlast {{ collision::Rect bounds; DesertBossBlastEdge edges[6]; }};
constexpr DesertBossBlast desertBossBlasts[] = {{
{blast_shapes()}
}};
{blast}
{baby_lights}
{ids}

constexpr DesertBossRect desertBossRects[] = {{
{table_rows(body.rects)}
}};
constexpr DesertBossStep desertBossSteps[] = {{
{table_rows(frames)}
}};
constexpr DesertBossAnim desertBossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};

constexpr DialogLine desertBossDialog[] = {{
{dialogue_rows()}
}};
"""
    (ROOT / "generated/desert_boss_data.h").write_text(header, encoding="ascii")
    print(f"desert_boss_data.h: {len(clips)} clips, {len(frames)} steps, {len(body.rects)} rects")


if __name__ == "__main__":
    main()
