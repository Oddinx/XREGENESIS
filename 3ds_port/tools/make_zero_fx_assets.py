#!/usr/bin/env python3
"""Pack the Zero-only effects and read the authored saber hitboxes."""
import re

from PIL import Image

import audit_godot_stage as godot
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import HUD_FILL_ROW, ROOT, SOURCE, pack_animations, table_rows
from make_x_assets import read_texture_header, TEX3DS_FORMAT_RGBA5551, has_mipmaps
from sigma4_boss_assets import atlas_output
from sprite_lighting import bake_sprite_frames, scene_light

CHARGE_SHOT_SCENE = "scenes/FX/Shots/charge_shot_lvl2.tscn"
EXTRA_LIFE_SCENE = "scenes/Items/extra_life.tscn"

SCENES = {
    "scenes/FX/saber_hit.tscn": {"default": "Hit", "default2": "HitAlt"},
    "scenes/FX/saber_down_wave.tscn": {"default": "Wave"},
    CHARGE_SHOT_SCENE: {"startingShotZero": "ChargeStart", "defaultZero": "ChargeFly"},
}


def saber_boxes():
    scene = (SOURCE / "scenes/Player/player_zero.tscn").read_text(encoding="utf-8")
    sizes = dict(re.findall(r'type="RectangleShape2D" id="([^"]+)"\]\s*size = Vector2\(([^)]+)\)', scene))
    parent = re.search(r'\[node name="PlayerSaberArea"[^\n]+\]\s*position = Vector2\(([^)]+)\)', scene)[1]
    _, origin_y = map(float, parent.split(", "))
    for suffix in ("", "2", "3", "Air", "Dash", "Wall", "Up", "Down"):
        block = re.search(rf'\[node name="SaberCollision{suffix}"[^\n]+\](.*?)(?=\n\[node)',
                          scene, re.S)[1]
        x, y = map(float, re.search(r"position = Vector2\(([^)]+)\)", block)[1].split(", "))
        w, h = map(float, sizes[re.search(r'shape = SubResource\("([^"]+)"\)', block)[1]].split(", "))
        yield (x, y + origin_y, w / 2, h / 2)


def add_particle_clips(atlas, frames, clips, scene):
    particle = scene.split('[sub_resource type="CanvasItemMaterial" id="CanvasItemMaterial_cwb4t"]', 1)[1]
    columns = int(re.search(r"particles_anim_h_frames = (\d+)", particle)[1])
    for path, name, count, ticks, loop in (
        ("FX/saberParticle.png", "Spark", 1, 1000, 0),
        ("Player/ChargedShots/zeroShotParticles.png", "Grain", columns, 3000, 0),
        ("FX/explosionParticleAnim.png", "LandParticle", 3, 4200, 1),
    ):
        with Image.open(SOURCE / "assets/sprites" / path) as source:
            image = source.convert("RGBA")
        assert image.width % count == 0
        width = image.width // count
        clips.append((name, len(frames), count, loop))
        for i in range(count):
            cel = image.crop((i * width, 0, (i + 1) * width, image.height))
            frames.append((atlas.add(cel), ticks, 0, 0))


def add_bright_shot(atlas, frames, clips):
    exts, _, nodes = godot.parse(SOURCE / CHARGE_SHOT_SCENE)
    # charge_shot_lvl_2.gd flickers SelfLight from 0.2 to 1.7.
    light = scene_light(SOURCE, exts, nodes, "SelfLight", energy_offset=1.5)
    _, start, count, loop = next(clip for clip in clips if clip[0] == "ChargeFly")
    x, y = godot.world_pos(nodes["AnimatedSprite2D"], nodes)
    clips.append(("ChargeBright", len(frames), count, loop))
    for rect, ticks, x2, y2 in frames[start:start + count]:
        lit, = bake_sprite_frames([atlas.images[rect]], nodes, "AnimatedSprite2D", [light],
                                  ambient_energy=0.0, origin=(x + x2 / 2, y + y2 / 2))
        frames.append((atlas.add(lit), ticks, x2, y2))


def add_hud(atlas):
    folder = SOURCE / "assets/sprites/Menus/HealthBars"
    with Image.open(folder / "emptyHealthBarZero.png") as image:
        body = image.convert("RGBA")
    with Image.open(folder / "emptyHealthBarTop.png") as image:
        cap = image.convert("RGBA")
    # Relative to the top-left of the large bar in health_bar_zero.tscn.
    frame = Image.new("RGBA", (body.width, body.height + 5))
    frame.paste((24, 24, 24, 255), (9, 4, 19, 37))
    frame.paste((24, 24, 24, 255), (10, 5, 20, 37))
    frame.alpha_composite(body, (0, 5))
    frame.alpha_composite(cap, (8, 0))
    frame.paste((248, 248, 248, 255), (19, 34, 20, 37))
    w, h = frame.size
    row = HUD_FILL_ROW
    assert frame.crop((0, row - 1, w, row)).tobytes() == frame.crop((0, row, w, row + 1)).tobytes()
    slices = [atlas.add(frame.crop((0, y0, w, y1)))
              for y0, y1 in ((0, row), (row, row + 1), (row, h))]
    with Image.open(folder / "healthBarNumbersZero.png") as image:
        numbers = image.convert("RGBA")
    digits = [atlas.add(numbers.crop((4 * (n % 4), 6 * (n // 4), 4 * (n % 4) + 4, 6 * (n // 4) + 6)))
              for n in range(10)]
    return slices, digits


def add_zero_teleport(atlas):
    scene = SOURCE / "scenes/FX/teleport.tscn"
    exts, _, nodes = godot.parse(scene)
    texture = godot.res_path(nodes["Sprite2D"].props["texture"], exts)
    material = scene.read_text(encoding="utf-8")

    def colors(name):
        rows = re.findall(rf"shader_parameter/{name}_color\d = Color\(([^)]+)\)", material)
        return [tuple(round(float(v) * 255) for v in row.split(", ")[:3]) for row in rows]

    palette = tuple(zip(colors("target"), colors("replace")))
    with Image.open(SOURCE / texture) as image:
        beam = image.convert("RGBA")
    assert beam.size == (8, 48) and len(palette) == 7
    pixels = []
    for r, g, b, a in beam.getdata():
        rgb = (r, g, b)
        color = next((red for blue, red in palette
                      if sum((p - q) ** 2 for p, q in zip(rgb, blue)) < (255 * 0.1) ** 2), rgb)
        pixels.append((*color, a))
    beam.putdata(pixels)
    return atlas.add(beam)


def main():
    atlas = BossAtlas(1024, 512)
    frames, clips = pack_animations(atlas, SCENES, trim=True, ticks_per_second=60000)
    add_bright_shot(atlas, frames, clips)
    add_particle_clips(atlas, frames, clips, (SOURCE / CHARGE_SHOT_SCENE).read_text(encoding="utf-8"))
    hud, digits = add_hud(atlas)
    teleport = add_zero_teleport(atlas)
    pickup, _ = pack_animations(atlas, {EXTRA_LIFE_SCENE: {"flashingZero": "ExtraLife"}})
    pickup_ticks, = {ticks for _, ticks, _, _ in pickup}
    atlas_output(atlas, "zero_fx")
    path = ROOT / "romfs/zero_fx.t3x"
    width, height, fmt, count = read_texture_header(path)
    assert max(width, height) <= 1024 and fmt == TEX3DS_FORMAT_RGBA5551 and count == 1
    assert not has_mipmaps(path)
    (ROOT / "generated/zero_fx_data.h").write_text(
        "// Generated by tools/make_zero_fx_assets.py.\n#pragma once\n"
        f"constexpr int ZERO_FX_WIDTH = {width}, ZERO_FX_HEIGHT = {height};\n"
        f"constexpr FxRect zeroFxRects[] = {{\n{table_rows(atlas.rects)}\n}};\n"
        f"constexpr FxStep zeroFxSteps[] = {{\n{table_rows(frames)}\n}};\n"
        f"constexpr FxClip zeroFxClips[] = {{\n{table_rows(clip[1:] for clip in clips)}\n}};\n"
        f"constexpr SaberBox zeroSaberBoxes[] = {{\n{table_rows(saber_boxes())}\n}};\n"
        f"constexpr int zeroHudSlices[] = {{ {', '.join(map(str, hud))} }};\n"
        f"constexpr int zeroLifeDigits[] = {{ {', '.join(map(str, digits))} }};\n"
        f"constexpr int zeroLifePickupFrames[] = {{ {', '.join(str(rect) for rect, *_ in pickup)} }};\n"
        f"constexpr unsigned ZERO_LIFE_PICKUP_TICKS = {pickup_ticks};\n"
        f"constexpr int zeroTeleportBeam = {teleport};\n"
        + "\n".join(f"static_assert(int(Fx::{name}) == {i}, \"Zero FX order\");"
                    for i, (name, *_) in enumerate(clips)) + "\n", encoding="utf-8",
    )


if __name__ == "__main__":
    main()
