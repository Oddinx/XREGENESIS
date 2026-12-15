"""Pack Bog Snapper, his attacks and arena dialogue from the local Godot project."""

import csv
import json
import re
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

from make_fire_boss_assets import BossAtlas
from make_fire_entities_assets import FitAtlas
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_stage_assets import find_devkitpro, find_tex3ds

BOSS = "scenes/Enemies/Swamp_Boss/"
BODY = BOSS + "swamp_boss.tscn"
ANIMATIONS = {
    BODY: {
        "walking": "WALK", "idle": "IDLE", "intro": "INTRO", "slideStop": "SLIDE",
        "laserPrep": "LASER_PREP", "laser": "LASER", "shoot": "SHOOT", "dying": "DYING",
        ("SpriteFrames_f1xw0", "default"): "MOUTH",
    },
    BOSS + "parachute_bomb.tscn": {"default": "BOMB", "deploy": "PARACHUTE"},
    BOSS + "swamp_boss_shot.tscn": {
        (resource, clip): f"{name}_{suffix}"
        for resource, name in (("SpriteFrames_rky5n", "SHOT"), ("SpriteFrames_351f5", "TAIL1"),
                               ("SpriteFrames_d4ngd", "TAIL2"), ("SpriteFrames_fbihw", "TAIL3"))
        for clip, suffix in (("default", "FLY"), ("hit", "HIT"))
    },
    "scenes/FX/copter_shot.tscn": {"idle": "COPTER", "countDown": "COPTER_COUNTDOWN"},
    "scenes/FX/boss_shot_flash.tscn": {"default": "FLASH"},
    "scenes/Menu/warning_label.tscn": {"default": "WARNING"},
    "scenes/Boss_Intros/swamp_boss_intro.tscn": {"idle": "TITLE_IDLE", "intro": "TITLE_REVEAL"},
}
BEAM_ANIMATIONS = {
    BODY: {
        (resource, clip): f"{name}_{suffix}"
        for resource, name in (("SpriteFrames_3xw82", "BEAM"), ("SpriteFrames_82vo0", "BEAM_PART"))
        for clip, suffix in (("startShooting", "START"), ("shooting", "FIRE"), ("endShooting", "END"))
    },
}


def dialogue_rows():
    path = SOURCE / "scripts/Cutscenes/Dialogs/Swamp_Level/boss.tres"
    blocks = dict(sections(path.read_text(encoding="utf-8")))
    with (SOURCE / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        translations = {row[0]: row[1] for row in csv.reader(source) if len(row) > 1}
    rows = []
    for key in re.findall(r'SubResource\("([^"]+)"\)', blocks["resource"]):
        body = blocks[f'sub_resource type="Resource" id="{key}"']
        speaker = re.search(r'^speaker = "([^"]+)"', body, re.M)[1]
        text = re.search(r'^text = "([^"]+)"', body, re.M)[1]
        rows.append(({"bog": "DLG_BOG", "x": "DLG_X"}[speaker], json.dumps(translations[text])))
    return table_rows(rows)


def write_atlas(atlas, tex3ds, name):
    atlas.layout()
    width, height = atlas.image.size
    assert all(0 <= x < x + w <= width and 0 <= y < y + h <= height for x, y, w, h in atlas.rects)
    # Let tex3ds use the smallest power of two that contains the packed art.
    right = max(x + w for x, y, w, h in atlas.rects)
    bottom = max(y + h for x, y, w, h in atlas.rects)
    width, height = (max(8, 1 << (edge - 1).bit_length()) for edge in (right, bottom))
    with TemporaryDirectory() as folder:
        png = Path(folder) / f"{name}.png"
        atlas.image.crop((0, 0, width, height)).save(png)
        output = ROOT / "romfs" / f"{name}.t3x"
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)
    print(f"{name}: {width}x{height}, {width * height * 2 // 1024} KiB")


def beam_layers(source, atlas, rect_offset):
    """Keep the source alpha levels as disjoint masks drawn with a uniform opacity."""
    frames, layers = [], []
    for image in source.images:
        first = len(layers)
        alpha = image.getchannel("A")
        for level, count in enumerate(alpha.histogram()[1:], 1):
            if not count:
                continue
            mask = alpha.point(lambda value: 255 if value == level else 0)
            left, top, right, bottom = mask.getbbox()
            bounds = (left, top, right, bottom)
            sprite = image.crop(bounds)
            sprite.putalpha(mask.crop(bounds))
            layers.append((rect_offset + atlas.add(sprite), level,
                           left + right - image.width, top + bottom - image.height))
        frames.append((first, len(layers) - first))
    return frames, layers


def main():
    tex3ds = find_tex3ds(find_devkitpro())
    body, source_beam = BossAtlas(), FitAtlas()
    frames, clips = pack_animations(body, ANIMATIONS, trim=True)
    beam_frames, beam_clips = pack_animations(source_beam, BEAM_ANIMATIONS, trim=True)

    bars = SOURCE / "assets/sprites/Menus/HealthBars"
    rect_ids = {}
    for name, filename, crop in (
        ("BAR", "emptyBossBar.png", None),
        ("PIP", "oneHealthAnimated.png", (0, 0, 8, 3)),
        ("PIP2", "oneHealthAnimated2.png", (0, 0, 8, 3)),
    ):
        with Image.open(bars / filename) as src:
            image = src.convert("RGBA")
            rect_ids[name] = body.add(image.crop(crop) if crop else image)

    title = SOURCE / "assets/sprites/BossIntros"
    for name, filename in (("TITLE_BAR", "redBarBackground.png"), ("TITLE_TRIANGLE", "PurpleTriangle.png"),
                           ("TITLE_SIGMA", "SigmaLogo.png"), ("TITLE_NAME", "bogSnapper.png")):
        with Image.open(title / filename) as src:
            image = src.convert("RGBA")
            if image.width > 384:
                left = (image.width - 384) // 2
                image = image.crop((left, 0, left + 384, image.height))
            rect_ids[name] = body.add(image)

    beam = FitAtlas(1024, 1024)
    rect_offset = len(body.rects)
    beam_masks, beam_slices = beam_layers(source_beam, beam, rect_offset)
    for name, atlas in (("boss_swamp", body), ("boss_swamp_beam", beam)):
        write_atlas(atlas, tex3ds, name)

    frame_offset = len(frames)
    frames += beam_frames
    clips += [(name, start + frame_offset, count, loop) for name, start, count, loop in beam_clips]
    names = "\n".join(f"\tSB_{name}," for name, *_ in clips)
    ids = "\n".join(f"constexpr int SB_{name}_RECT = {rect};" for name, rect in rect_ids.items())
    rects = table_rows(body.rects + beam.rects)
    header = f"""// Generated by tools/make_swamp_boss_assets.py.
#pragma once

#include "../source/dialog.h"

enum SwampBossClip
{{
{names}
}};

struct SwampBossRect {{ int x, y, w, h; }};
struct SwampBossStep {{ int rect, ticks, centerX2, centerY2; }};
struct SwampBossAnim {{ int start, count, loop; }};
struct SwampBossBeamFrame {{ int start, count; }};
struct SwampBossBeamLayer {{ int rect, opacity, centerX2, centerY2; }};
constexpr int SWAMP_BOSS_BEAM_RECT_START = {rect_offset};
{ids}

constexpr SwampBossRect swampBossRects[] = {{
{rects}
}};
constexpr SwampBossStep swampBossSteps[] = {{
{table_rows(frames)}
}};
constexpr SwampBossAnim swampBossAnims[] = {{
{table_rows(clip[1:] for clip in clips)}
}};

constexpr SwampBossBeamFrame swampBossBeamFrames[] = {{
{table_rows(beam_masks)}
}};

constexpr SwampBossBeamLayer swampBossBeamLayers[] = {{
{table_rows(beam_slices)}
}};

constexpr DialogLine swampBossDialog[] = {{
{dialogue_rows()}
}};
"""
    (ROOT / "generated/swamp_boss_data.h").write_text(header, encoding="ascii")


if __name__ == "__main__":
    main()
