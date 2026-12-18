"""Pack Tundrion, his attacks, the ice wall and the arena dialogue from the local Godot project."""

import csv
import json
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

import make_fire_boss_assets
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds

BOSS = "scenes/Enemies/Snow_Boss/"
BODY = BOSS + "snow_boss.tscn"
ANIMATIONS = {
    BODY: {
        ("SpriteFrames_s250k", "dying"): "DYING", ("SpriteFrames_s250k", "dyingSaber"): "DYING_SABER",
        ("SpriteFrames_s250k", "idle"): "IDLE", ("SpriteFrames_s250k", "intro"): "INTRO",
        ("SpriteFrames_s250k", "straightShot"): "STRAIGHT_SHOT",
        ("SpriteFrames_s250k", "turnFromSnow"): "TURN_FROM_SNOW",
        ("SpriteFrames_s250k", "turnToSnow"): "TURN_TO_SNOW",
        ("SpriteFrames_s250k", "upShot"): "UP_SHOT", ("SpriteFrames_s250k", "verticalShot"): "VERTICAL_SHOT",
        ("SpriteFrames_lppfc", "default"): "MOUTH",
    },
    BOSS + "snow_boss_shot.tscn": {
        ("SpriteFrames_8jdip", "startShot"): "SHOT_START", ("SpriteFrames_8jdip", "shoot"): "SHOT_FLY",
    },
    BOSS + "snow_boss_shot3.tscn": {
        ("SpriteFrames_8jdip", "startShot"): "SHOT3_START", ("SpriteFrames_8jdip", "shoot"): "SHOT3_FLY",
    },
    BOSS + "snow_boss_shot2.tscn": {("SpriteFrames_8qb5s", "default"): "SHOT2"},
    BOSS + "snow_boss_ice_wall.tscn": {("SpriteFrames_qoxa4", "default"): "WALL_LIGHT"},
    "scenes/FX/boss_shot_flash.tscn": {"default": "FLASH"},
    "scenes/Menu/warning_label.tscn": {"default": "WARNING"},
}

class TallAtlas(BossAtlas):
    """Same packer on a 1024x1024 sheet that is cropped to the used power-of-two area afterwards."""

    WIDTH, HEIGHT = 1024, 1024

    def __init__(self):
        super().__init__()
        self.image = Image.new("RGBA", (self.WIDTH, self.HEIGHT))

    def layout(self):
        # The base packer sizes its free list from the module constant; pack on a square 1024 sheet
        # and require that everything lands inside the left 512 columns.
        original = make_fire_boss_assets.ATLAS_SIZE
        make_fire_boss_assets.ATLAS_SIZE = self.HEIGHT
        try:
            super().layout()
        finally:
            make_fire_boss_assets.ATLAS_SIZE = original

def dialogue_rows():
    path = SOURCE / "scripts/Cutscenes/Dialogs/Snow_Level/boss.tres"
    blocks = dict(sections(path.read_text(encoding="utf-8")))
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        translations = {row[0]: row[1] for row in csv.reader(source) if len(row) > 1}
    rows = []
    for key in re.findall(r'SubResource\("([^"]+)"\)', blocks["resource"]):
        body = blocks[f'sub_resource type="Resource" id="{key}"']
        speaker = re.search(r'^speaker = "([^"]+)"', body, re.M)[1]
        text = re.search(r'^text = "([^"]+)"', body, re.M)[1]
        rows.append(({"tundrion": "DLG_TUNDRION", "x": "DLG_X"}[speaker], json.dumps(translations[text])))
    return table_rows(rows)

def write_atlas(atlas, tex3ds, name):
    atlas.layout()
    width, height = atlas.image.size
    assert all(0 <= x < x + w <= width and 0 <= y < y + h <= height for x, y, w, h in atlas.rects)
    right = max(x + w for x, y, w, h in atlas.rects)
    bottom = max(y + h for x, y, w, h in atlas.rects)
    width, height = (max(8, 1 << (edge - 1).bit_length()) for edge in (right, bottom))
    with TemporaryDirectory() as folder:
        png = Path(folder) / f"{name}.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        output = ROOT / "romfs" / f"{name}.t3x"
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"{name}: {width}x{height}, {width * height * 2 // 1024} KiB, {output.stat().st_size} bytes on disk")

def main():
    tex3ds = find_tex3ds(find_devkitpro())
    body = TallAtlas()
    frames, clips = pack_animations(body, ANIMATIONS, trim=True)

    rect_ids = {}
    boss = SOURCE / "assets/sprites/Enemies/snow_boss"
    bars = SOURCE / "assets/sprites/Menus/HealthBars"
    statics = [
        ("BAR", bars / "emptyBossBar.png", None),
        ("PIP", bars / "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", bars / "oneHealthAnimated2.png", (0, 0, 8, 3)),
        ("WALL", boss / "snowBossIceWall.png", None),
        ("SPIKE", SOURCE / "assets/sprites/Enemies/falling_spike/iceSpike.png", None),
    ] + [(f"PART{i}", boss / f"iceWallBrokenPart{i}.png", None) for i in range(1, 6)]
    for name, path, crop in statics:
        with Image.open(path) as src:
            image = src.convert("RGBA")
            rect_ids[name] = body.add(image.crop(crop) if crop else image)

    write_atlas(body, tex3ds, "boss_snow")

    names = "\n".join(f"\tSNB_{name}," for name, *_ in clips)
    ids = "\n".join(f"constexpr int SNB_{name}_RECT = {rect};" for name, rect in rect_ids.items())
    header = f"""// Generated by tools/make_snow_boss_assets.py.
#pragma once

#include "../source/dialog.h"

enum SnowBossClip
{{
{names}
}};

struct SnowBossRect {{ int x, y, w, h; }};
struct SnowBossStep {{ int rect, ticks, centerX2, centerY2; }};
struct SnowBossAnim {{ int start, count, loop; }};
{ids}

constexpr SnowBossRect snowBossRects[] = {{
{table_rows(body.rects)}
}};
constexpr SnowBossStep snowBossSteps[] = {{
{table_rows(frames)}
}};
constexpr SnowBossAnim snowBossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};

constexpr DialogLine snowBossDialog[] = {{
{dialogue_rows()}
}};
"""
    (ROOT / "generated/snow_boss_data.h").write_text(header, encoding="ascii")

if __name__ == "__main__":
    main()
