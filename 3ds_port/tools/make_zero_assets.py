#!/usr/bin/env python3
"""Pack the local Godot movement clips and dash shadows for Zero."""
import re
from functools import lru_cache

from PIL import ImageColor

import audit_godot_stage as godot
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_x_assets import read_texture_header, TEX3DS_FORMAT_RGBA5551, has_mipmaps
from sigma4_boss_assets import atlas_output

LOOPS = {
    "idle", "idleLowEnergy", "run", "inAirJump", "midDash", "climbLadder", "normalDamage",
    "runWhileShooting", "inAirJumpWhileShooting", "midDashWhileShooting", "climbLadderWhileShooting",
    "saberDownLoop",
}
CLIPS = (
    "idle", "idleLowEnergy", "run", "jump", "fall", "inAirJump", "landing",
    "startDashing", "midDash", "endDashing", "wallDrag", "midWallDrag", "jumpOffWall",
    "startClimbLadder", "climbLadder", "topOfLadderClimbDown", "topOfLadderClimbUp",
    "teleportIn", "teleportOut", "kneelDown", "kneeling", "kneelUp", "bossDefeated",
    "normalDamage", "dying",
    "saberSwing", "saberSwing2", "saberSwing3", "saberSwingAir", "saberDash", "saberWall",
    "saberUpStart", "saberUp", "saberDownStart", "saberDownLoop", "saberDownEnd",
    "saberDownEndEarly", "landingSaber",
    "shooting", "runWhileShooting", "jumpWhileShooting", "fallWhileShooting",
    "inAirJumpWhileShooting", "landingWhileShooting", "startDashWhileShooting",
    "midDashWhileShooting", "endDashingWhileShooting", "wallDragWhileShooting",
    "midWallDragWhileShooting", "jumpOffWallWhileShooting", "climbLadderWhileShooting",
)
SHADOW_CLIPS = {"jump", "fall", "inAirJump", "startDashing", "midDash", "jumpOffWall",
                "fallWhileShooting", "saberDash", "saberSwingAir"}
# player_sprite_zero.gd sends airborne frame 3 back to frame 1.
FALL_CLIPS = ("fall", "fallWhileShooting")
FALL_LOOP_START = 1
FALL_LANDING_FRAME = 3
# First illuminated frame and local light positions from player_sprite_zero.gd.
SABER_LIGHT = {
    "saberSwing": (3, [(23, -5), (-18, -12), (-21, -13), (-21, -13)]),
    "saberSwing2": (0, [(32, 27), (5, 40), (-4, 41), (-4, 41)]),
    "saberSwing3": (3, [(40, 20), (33, 34), (32, 37), (32, 37)]),
    "saberSwingAir": (2, [(26, 31), (18, 39), (15, 44)]),
    "saberDash": (2, [(31, 36), (9, 43), (9, 43)]),
    "saberWall": (3, [(-35, 20), (-35, 28), (-35, 32), (-35, 32)]),
    "saberDownLoop": (0, [(4, 47)]),
    "saberDownEnd": (0, [(18, 40), (18, 43), (18, 43), (18, 43), (7, 38)]),
    "saberUpStart": (1, [(-1, 40)]),
    "saberUp": (0, [(27, -10), (24, -15), (23, -18), (23, -18), (23, -18)]),
}
TICKS_PER_MS = 100
BODY_CHARGE = (
    ("203080", "386cd4"), ("0040f0", "1e5eff"), ("0080f8", "3893ff"),
    ("1858b0", "2770d7"), ("50a0f0", "8ac0fa"), ("78d8f0", "d3f3fc"), ("181818", "0031be"),
)


def imported_scene(suffix):
    scene, = (SOURCE / ".godot/imported").glob(f"MMX Character Sprites Zero{suffix}.aseprite-*.tscn")
    return scene.relative_to(SOURCE).as_posix()


def sprite_offsets():
    script = (SOURCE / "scripts/Player/player_sprite_zero.gd").read_text(encoding="utf-8")
    adjustments = script.split("var adjusted_vert_animations", 1)[1].split("}", 1)[0]
    overrides = {name: int(y) for name, y in re.findall(r'"(\w+)": (-?\d+)', adjustments)}
    canvas = int(float(re.search(r"ORIGINAL_CANVAS_HEIGHT: = ([\d.]+)", script)[1]))
    nudge = int(re.search(r"SPRITE_Y_NUDGE: = (-?\d+)", script)[1])
    default_y = int(re.search(r"position.y = (-?\d+) \+ SPRITE_Y_NUDGE", script)[1])
    return canvas, {name: overrides.get(name, default_y) + nudge for name in CLIPS}


def read_clips(atlas, path, names, offsets, original_height):
    scene = (SOURCE / path).read_text(encoding="utf-8")
    actual = {name.lower(): name for name in re.findall(r'"name": &"(\w+)"', scene)}
    if "enddashwhileshooting" in actual:
        actual["enddashingwhileshooting"] = actual["enddashwhileshooting"]
    # zero_sprite_frames.gd reverses the descent when the ascent tag is absent.
    reverse_top = "topOfLadderClimbUp" in names and "topofladderclimbup" not in actual
    fallback = {}
    for dst, src in (("startDashWhileShooting", "startDashing"), ("saberDownEndEarly", "fall")):
        if dst in names and dst.lower() not in actual:
            fallback[dst] = src
    wanted = {actual[name.lower()]: name for name in names if name not in fallback
              and (name != "topOfLadderClimbUp" or not reverse_top)}
    heights = set()
    for heading, body in sections(scene):
        if heading.startswith('sub_resource type="AtlasTexture"'):
            region = re.search(r"region = Rect2\(([^)]+)\)", body)[1].split(", ")
            margin = re.search(r"margin = Rect2\(([^)]+)\)", body)[1].split(", ")
            heights.add(int(region[3]) + int(margin[3]))
    height, = heights
    steps, clips = pack_animations(atlas, {path: wanted}, trim=True,
                                   ticks_per_second=1000 * TICKS_PER_MS, canvas_margins=(path,))
    result = {}
    for name, start, count, _ in clips:
        # Godot centers the trimmed rect in the imported canvas, then adds
        # (canvas height - 80) / 2 and the per-animation sprite Y position.
        shift = height - original_height + 2 * offsets[name]
        frames = [(rect, ticks, x, y + shift) for rect, ticks, x, y in steps[start:start + count]]
        if name in LOOPS:
            cel = [(rect, x, y) for rect, _, x, y in frames]
            for period in range(1, count):
                if count % period == 0 and cel == cel[:period] * (count // period):
                    frames = frames[:period]
                    break
        result[name] = frames
    if reverse_top:
        down = result["topOfLadderClimbDown"]
        shift = 2 * (offsets["topOfLadderClimbUp"] - offsets["topOfLadderClimbDown"])
        result["topOfLadderClimbUp"] = [(r, t, x, y + shift) for r, t, x, y in reversed(down)]
    for dst, src in fallback.items():
        shift = 2 * (offsets[dst] - offsets[src])
        result[dst] = [(r, t, x, y + shift) for r, t, x, y in result[src]]
    return result


def saber_lights(body):
    for name in CLIPS:
        first, positions = SABER_LIGHT.get(name, (0, []))
        cels = body[name]
        assert first + len(positions) <= len(cels), name
        for i in range(len(cels)):
            if name == "saberDownLoop":
                lx, ly = positions[0]
            elif first <= i < first + len(positions):
                lx, ly = positions[i - first]
            else:
                yield (0, 0, 0)
                continue
            yield (1, lx, ly)


def charge_cels(raw, charged, body):
    # color_swap_zero.gd applies the first matching entry with a tolerance of 0.1.
    # The authored shadow sheet contains red tones outside its shader's blue palette.
    palette = tuple((ImageColor.getrgb("#" + a), ImageColor.getrgb("#" + b)) for a, b in BODY_CHARGE)

    @lru_cache(None)
    def replace(rgb):
        for target, color in palette:
            if sum((a - b) ** 2 for a, b in zip(rgb, target)) < (255 * 0.1) ** 2:
                return color
        return rgb

    @lru_cache(None)
    def recolor(rect):
        original = raw.images[rect]
        colored = original.copy()
        colored.putdata([(*replace(pixel[:3]), pixel[3]) if pixel[3] else pixel
                         for pixel in original.getdata()])
        return charged.add(colored) if colored.tobytes() != original.tobytes() else -1

    for name in CLIPS:
        # Charging is reset during special poses and Saber attacks.
        can_charge = not (name.startswith(("saber", "kneel", "teleport")) or
                          name in {"landingSaber", "bossDefeated", "normalDamage", "dying"})
        for rect, *_ in body[name]:
            yield recolor(rect) if can_charge else -1


def main():
    original_height, offsets = sprite_offsets()
    atlas = BossAtlas(1024, 512)
    body = read_clips(atlas, imported_scene(""), CLIPS, offsets, original_height)
    shadow = read_clips(atlas, imported_scene(" Shadow"), SHADOW_CLIPS, offsets, original_height)
    for name in FALL_CLIPS:
        assert len(body[name]) == len(shadow[name]) == FALL_LANDING_FRAME + 1
        body[name] = body[name][:FALL_LANDING_FRAME]
        shadow[name] = shadow[name][:FALL_LANDING_FRAME]
    clips, frames, shadows = [], [], []
    for name in CLIPS:
        main_frames = body[name]
        clips.append((len(frames), len(main_frames), int(name in LOOPS or name in FALL_CLIPS)))
        shadow_frames = shadow.get(name, [(-1, 0, 0, 0)] * len(main_frames))
        assert len(shadow_frames) == len(main_frames), name
        frames.extend(main_frames)
        shadows.extend((rect, x, y) for rect, _, x, y in shadow_frames)

    atlas_output(atlas, "zero_sheet")
    charge_atlas = BossAtlas(512, 512)
    charge = list(charge_cels(atlas, charge_atlas, body))
    atlas_output(charge_atlas, "zero_charge")
    charge_texture = ROOT / "romfs/zero_charge.t3x"
    charge_width, charge_height, charge_fmt, charge_count = read_texture_header(charge_texture)
    assert max(charge_width, charge_height) <= 512 and not has_mipmaps(charge_texture)
    assert charge_fmt == TEX3DS_FORMAT_RGBA5551 and charge_count == 1
    texture = ROOT / "romfs/zero_sheet.t3x"
    width, height, fmt, count = read_texture_header(texture)
    assert max(width, height) <= 1024 and not has_mipmaps(texture)
    assert fmt == TEX3DS_FORMAT_RGBA5551 and count == 1
    names = "\n".join(f'    "{name}",' for name in CLIPS)
    teleport_time = sum(frame[1] for frame in body["teleportIn"])
    teleport_ticks = (teleport_time * 60 + 1000 * TICKS_PER_MS - 1) // (1000 * TICKS_PER_MS)
    _, _, nodes = godot.parse(SOURCE / "scenes/Player/player_zero.tscn")
    self_light_y = int(godot.vec(nodes["PlayerSprite/SelfLight"], "position")[1])
    (ROOT / "generated/zero_data.h").write_text(
        "// Generated by tools/make_zero_assets.py.\n#pragma once\n\n"
        f"constexpr int ZERO_ATLAS_WIDTH = {width}, ZERO_ATLAS_HEIGHT = {height};\n"
        f"constexpr int ZERO_CHARGE_WIDTH = {charge_width}, ZERO_CHARGE_HEIGHT = {charge_height};\n"
        f"constexpr int ZERO_TICKS_PER_MS = {TICKS_PER_MS};\n"
        f"constexpr int ZERO_FALL_CLIP = {CLIPS.index('fall')};\n"
        f"constexpr int ZERO_FALL_SHOOT_CLIP = {CLIPS.index('fallWhileShooting')};\n"
        f"constexpr int ZERO_FALL_LOOP_START = {FALL_LOOP_START};\n"
        f"constexpr int ZERO_TELEPORT_IN_TICKS = {teleport_ticks};\n"
        f"constexpr int ZERO_SELF_LIGHT_Y = {self_light_y};\n"
        f"constexpr const char* zeroClipNames[] = {{\n{names}\n}};\n"
        f"constexpr int zeroSpriteY[] = {{ {', '.join(str(offsets[name]) for name in CLIPS)} }};\n"
        f"constexpr ZeroRect zeroRects[] = {{\n{table_rows(atlas.rects)}\n}};\n"
        f"constexpr ZeroRect zeroChargeRects[] = {{\n{table_rows(charge_atlas.rects)}\n}};\n"
        f"constexpr int zeroChargeCels[] = {{ {', '.join(map(str, charge))} }};\n"
        f"constexpr ZeroStep zeroSteps[] = {{\n{table_rows(frames)}\n}};\n"
        f"constexpr ZeroShadow zeroShadows[] = {{\n{table_rows(shadows)}\n}};\n"
        f"constexpr SaberLightCel zeroSaberLight[] = {{\n{table_rows(saber_lights(body))}\n}};\n"
        f"constexpr ZeroClip zeroClips[] = {{\n{table_rows(clips)}\n}};\n", encoding="utf-8",
    )


if __name__ == "__main__":
    main()
