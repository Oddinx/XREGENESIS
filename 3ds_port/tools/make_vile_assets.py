"""Pack the Intro Stage final boss: Vile in the Ride Armor."""

import re
from PIL import Image
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from ambient_palette import bake_ambient
from make_beeblader_assets import numbers, rect
from make_gameplay_assets import (
    ATLAS_SIZE, ROOT, SOURCE, Atlas, pack_animations, sections, table_rows,
)
from make_stage_assets import find_devkitpro, find_tex3ds

ANIMATIONS = {
    "scenes/Enemies/vile_ride_armour.tscn": {
        "idle": "VILE_IDLE", "walk": "VILE_WALK", "dash": "VILE_DASH",
        "dashPunch": "VILE_DASH_PUNCH", "endDash": "VILE_END_DASH",
        "jump": "VILE_JUMP", "land": "VILE_LAND", "punch": "VILE_PUNCH",
        "dying": "VILE_DYING",
    },
    "scenes/FX/vile_enemy_shot.tscn": {"default": "VILE_SHOT"},
    "scenes/Menu/warning_label.tscn": {"default": "VILE_WARNING"},
}

def grab(text, pattern, what):
    match = re.search(pattern, text, re.M)
    if not match:
        raise ValueError(f"Could not find {what}")
    return float(match[1])

def encounter_metadata():
    level = (SOURCE / "scripts/Levels/intro_level.gd").read_text(encoding="utf-8")
    boss = (SOURCE / "scripts/Enemies/vile_ride_armour.gd").read_text(encoding="utf-8")
    base = (SOURCE / "scripts/Enemies/boss_base.gd").read_text(encoding="utf-8")
    shot = (SOURCE / "scripts/FX/vile_enemy_shot.gd").read_text(encoding="utf-8")
    scene = sections((SOURCE / "scenes/Levels/intro_level.tscn").read_text(encoding="utf-8"))

    boss_scene = level.split("func _boss_scene():", 1)[1].split("\nfunc ", 1)[0]
    trigger = grab(boss_scene, r"player\.position\.x > ([\d.]+) and _player_grounded", "trigger")
    run_target = grab(boss_scene, r"player\.position\.x >= ([\d.]+) or run_into_place", "run target")
    spawn = re.search(r'Vector2\((-?\d+), (-?\d+)\), "vileridearmorboss"', level)
    reposition_min = grab(boss_scene, r"reposition_direction == 1 and player_x >= ([\d.]+)", "reposition")
    reposition_max = grab(boss_scene, r"reposition_direction == -1 and player_x <= ([\d.]+)", "reposition")
    fight_end = boss.split('get_parent().name == "IntroLevel":', 1)[1].split("elif enemy_health", 1)[0]
    loss_hp = grab(fight_end, r"current_health\(\) < (\d+)", "loss threshold")
    retreat = grab(boss, r"spawnPos\.x - ([\d.]+)", "retreat offset")

    zone_node = next(body for name, body in scene if name.startswith('node name="CameraZoneNode6" '))
    zx, zy = numbers(zone_node, "position")

    def zone_rect(field):
        x, y, w, h = numbers(zone_node, field)
        return rect(zx + x, zy + y, w, h)

    door_x, _ = numbers(next(body for name, body in scene if name.startswith('node name="TallDoor" ')), "position")

    consts = {
        "HP": grab(base, r"^var enemy_health: float = ([\d.]+)", "boss hp"),
        "BODY_DAMAGE": grab(boss, r"^\tdamage\.enemy_collision_damage = (\d+)", "body damage"),
        "PUNCH_DAMAGE": grab(boss, r"damage_punch\.enemy_collision_damage = (\d+)", "punch damage"),
        "SHOT_DAMAGE": grab(shot, r"damage\.enemy_collision_damage = (\d+)", "shot damage"),
        "WALK_SPEED": grab(boss, r"^const WALK_SPEED = ([\d.]+)", "walk speed"),
        "DASH_SPEED": grab(boss, r"^const DASH_SPEED = ([\d.]+)", "dash speed"),
        "JUMP_VELOCITY": grab(boss, r"^const JUMP_VELOCITY = (-?[\d.]+)", "jump velocity"),
        "JUMP_HEIGHT": grab(boss, r"^const JUMP_HEIGHT = (-?[\d.]+)", "jump height"),
        "GRAVITY": grab(boss, r"^const GRAVITY = ([\d.]+)", "gravity"),
        "MAX_FALL": grab(boss, r"^const MAX_GRAVITY_SPEED = ([\d.]+)", "fall speed"),
        "SHOT_SPEED": grab(shot, r"^const DEFAULT_SPEED = ([\d.]+)", "shot speed"),
        "SPAWN_X": float(spawn[1]),
        "SPAWN_Y": float(spawn[2]),
        "TRIGGER_X": trigger,
        "RUN_TARGET_X": run_target,
        "REPOSITION_MIN_X": reposition_min,
        "REPOSITION_MAX_X": reposition_max,
        "RETREAT_X": float(spawn[1]) - retreat,
        "LOSS_HP": loss_hp,
        "TALL_DOOR_X": door_x,
    }
    lines = [f"constexpr float VILE_{k} = {v:.6f}f;" for k, v in consts.items()]
    lines.append(f"constexpr CameraZone VILE_ARENA_ZONE = {{ {zone_rect('activation_rect')}, {zone_rect('limit_rect')} }};")
    return "\n".join(lines)

def main():
    atlas = Atlas()
    frames, animations = pack_animations(atlas, ANIMATIONS, trim=True)
    bars = SOURCE / "assets/sprites/Menus/HealthBars"
    with Image.open(bars / "emptyBossBar.png") as src:
        bar_rect = atlas.add(src.convert("RGBA"))
    with Image.open(bars / "oneHealthAnimated.png") as src:
        pip_rect = atlas.add(src.convert("RGBA").crop((0, 0, 8, 3)))
    # The warning and the boss bar keep their full colour instead of the stage lighting.
    with Image.open(bars / "oneHealthAnimated2.png") as src:
        pip2_rect = atlas.add(src.convert("RGBA").crop((0, 0, 8, 3)))
    dlg = SOURCE / "assets/sprites/Dialog"
    with Image.open(dlg / "mugshotFrame.png") as src:
        dlg_frame = atlas.add(src.convert("RGBA"))
    with Image.open(dlg / "vileMugshot.png") as src:
        dlg_vile = atlas.add(src.convert("RGBA").crop((0, 0, 32, 32)))
    with Image.open(dlg / "xMugshot.png") as src:
        dlg_x = atlas.add(src.convert("RGBA").crop((0, 0, 32, 32)))
    raw = {bar_rect, pip_rect, pip2_rect, dlg_frame, dlg_vile, dlg_x}
    for name, start, count, _ in animations:
        if name == "VILE_WARNING":
            raw |= {frames[start + i][0] for i in range(count)}
    output = ROOT / "romfs/boss_vile.t3x"
    header = ROOT / "generated/boss_vile_data.h"
    output.parent.mkdir(exist_ok=True)
    header.parent.mkdir(exist_ok=True)

    names = "\n".join(f"    {name}," for name, *_ in animations)
    header.write_text(f"""// Generated by tools/make_vile_assets.py.
#pragma once

#include "../source/camera.h"

{encounter_metadata()}

constexpr int VILE_ATLAS_SIZE = {ATLAS_SIZE};
constexpr int VILE_BAR_RECT = {bar_rect};
constexpr int VILE_PIP_RECT = {pip_rect};
constexpr int VILE_PIP2_RECT = {pip2_rect};
constexpr int VILE_DLG_FRAME = {dlg_frame};
constexpr int VILE_DLG_VILE = {dlg_vile};
constexpr int VILE_DLG_X = {dlg_x};
enum VileAnim {{
{names}
}};
struct VileRect {{ int x, y, w, h; }};
struct VileFrame {{ int rect, ticks, centerX2, centerY2; }};
struct VileClip {{ int start, count; bool loop; }};

static constexpr VileRect vileRects[] = {{
{table_rows(atlas.rects)}
}};
static constexpr VileFrame vileFrames[] = {{
{table_rows(frames)}
}};
static constexpr VileClip vileClips[] = {{
{table_rows(row[1:] for row in animations)}
}};
""", encoding="utf-8")

    tex3ds = find_tex3ds(find_devkitpro())
    with TemporaryDirectory() as temp:
        image = Path(temp) / "boss_vile.png"
        baked = bake_ambient(atlas.image.copy())
        for index in raw:
            x, y, w, h = atlas.rects[index]
            baked.paste(atlas.image.crop((x, y, x + w, y + h)), (x, y))
        baked.save(image)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(image)], check=True)

    print(f"Vile atlas: {ATLAS_SIZE}x{ATLAS_SIZE} RGBA5551, "
          f"{output.stat().st_size:,} bytes on disk, {ATLAS_SIZE * ATLAS_SIZE * 2:,} bytes in VRAM, "
          f"{len(atlas.rects)} rects")

if __name__ == "__main__":
    main()
