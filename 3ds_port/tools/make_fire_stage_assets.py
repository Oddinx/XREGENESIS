#!/usr/bin/env python3
"""Prepare the Nintendo 3DS assets of the Fire Stage (Task 18A: traversal only).

Reuses the tile baking and collision rasterizing of make_stage_assets.py and
writes:

``romfs/fire_tiles.t3x``   baked tiles of the five tile layers (RGBA5551)
``romfs/fire_stage.bin``   XSTG map, same format as intro_stage.bin
``romfs/fire_bg.t3x``      the two Parallax2D backgrounds (RGBA5551, 1024x1024)
``generated/fire_progression.h``  spawn, checkpoints, camera zones, kill rects
``generated/fire_bg.h``    placement of the background strips in the atlas

Fire gimmicks, enemies and the boss are not ported here (Tasks 18B, 18C).
"""
from __future__ import annotations

import math
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image, ImageChops

from ambient_palette import bake_ambient
import audit_godot_stage as godot
import make_stage_assets as m
from make_lighting_assets import FIRE_SPIKE_LIGHT_GROUP, color, hidden, number

ROOT = m.ROOT
RES = m.RESOURCES
SCENE = RES / "scenes/Levels/fire_level.tscn"
TILESET = RES / "resources/Tilesets/fire_level_tileset.tres"
SPRITES = RES / "assets/sprites/Map/FireLevel"

# Back to front.  Collision lives on "Mid" only.  Godot z: Back 0, Mid 2,
# Lava2 3, (player 5), Lava 6, Front 9.
FIRE_LAYERS = (
    ("Back",  0xFF, 0xFF, 0xFF),
    ("Mid",   0x88, 0x88, 0x88),
    ("Lava2", 0xFF, 0xFF, 0xFF),
    ("Lava",  0xFF, 0xFF, 0xFF),
    ("Front", 0x88, 0x88, 0x88),
)
FIRE_FOREGROUND_FIRST = 3  # layers from this index are drawn in front of X

# CameraZones of fire_level.tscn: (activation l,t,r,b), (limits l,t,r,b).
CAMERA_ZONES = (
    ((-3213, -175, -2474, 225), (-3174, -158, -1974, 225)),
    ((-2474, -180, -1074, 520), (-3274, -163, -74, 337)),
    ((-1074, -180, -174, 520), (-1574, -163, 26, 1037)),
    ((-638, 520, 251, 1370), (-916, -80, 79, 1380)),
    ((-1040, 1053, 160, 1553), (-916, 453, 420, 1659)),
    ((160, 1348, 460, 2018), (-478, 1274, 420, 2094)),
    ((-892, 1674, 160, 2055), (-1194, 1535, 420, 2094)),
    ((-1545, 1535, -893, 2298), (-2181, 1535, -381, 2299)),
    ((-2361, 783, -1545, 1983), (-2997, 784, -1197, 2184)),
    ((-2896, 667, -2353, 2505), (-2896, 784, -1396, 2684)),
    ((-3439, 1182, -2896, 1582), (-3354, 1182, -2254, 1682)),
    ((-2361, 2295, -1088, 2495), (-2899, 2274, -1072, 2774)),
    ((-1088, 2338, -736, 2496), (-1088, 2276, -704, 2574)),
    ((-736, 2272, -334, 2534), (-720, 2287, -336, 2540)),
)

# fire_level.gd respawn slots (node positions), facing left flag.
CHECKPOINTS = (
    (-544, -30, 0),
    (-970, 2120, 1),
    (-2065, 1025, 1),
    (-915, 2452, 0),
)

# Safety net below the lowest camera limit; the spike hazard is Task 18B.
KILL_RECTS = ((-4000.0, 2800.0, 1000.0, 3200.0),)

ATLAS = 1024


def _scale_linear(image, factor):
    """Apply linear RGB multiply (preserving alpha), matching Godot's subtractive AmbientLight."""
    r, g, b, a = image.split()
    lut = [min(255, round(v * factor)) for v in range(256)]
    return Image.merge("RGBA", (r.point(lut), g.point(lut), b.point(lut), a))


def _boost_lava(tile):
    """Apply Godot's Lava PointLight2D (energy 1.5, color 1.0/0.892/0.730) additive boost."""
    r, g, b, a = tile.split()
    r = r.point(lambda v: min(255, round(v * 2.40)))
    g = g.point(lambda v: min(255, round(v * 2.20)))
    b = b.point(lambda v: min(255, round(v * 1.85)))
    return Image.merge("RGBA", (r, g, b, a))


def _bake_fire_tileset(raw):
    """Bake Godot Fire Stage lava glow into the tileset sheet.

    Per-layer AmbientLight darkening is applied linearly on the GPU via FIRE_LAYERS
    (Back/Lava2/Lava at 1.0x, Mid/Front at 0x88 = 0.53x linear), avoiding gamma crush
    on dark steel Back panels while boosting Lava tiles for Godot's Lava PointLight2D.
    """
    baked = raw.copy()
    ts = m.TILE_SIZE
    lava_coords = {(ax, ay) for ay in range(17, 21) for ax in range(0, 3)} | {(6, 15), (6, 16), (6, 17)}
    for ax, ay in lava_coords:
        box = (ax * ts, ay * ts, (ax + 1) * ts, (ay + 1) * ts)
        baked.paste(_boost_lava(raw.crop(box)), box[:2])
    return baked


def _rgba5551(rgb, alpha):
    """Store the exact quantized color so equal packed tiles share a slot."""
    channels = [round(31 * min(value, 255) / 255) for value in rgb]
    return (*(value << 3 | value >> 2 for value in channels), alpha)


def _spike_glow_tile(tile, tile_x, tile_y, lights, gradient, ambient):
    size = m.TILE_SIZE
    pixels = []
    visible = False
    for py in range(size):
        y = (tile_y * size + py) + 0.5
        for px in range(size):
            r, g, b, alpha = tile.getpixel((px, py))
            if alpha < 128:
                pixels.append((0, 0, 0, 0))
                continue
            x = (tile_x * size + px) + 0.5
            factors = list(ambient)
            for cx, cy, half_w, half_h, gain in lights:
                u, v = (x - cx) / (2 * half_w) + 0.5, (y - cy) / (2 * half_h) + 0.5
                if 0 <= u < 1 and 0 <= v < 1:
                    sample = gradient.getpixel((int(u * gradient.width), int(v * gradient.height))) / 255
                    for i in range(3):
                        factors[i] += sample * gain[i]
            # The game draws the unlit texels as RGB5551 before applying the ambient tint.
            rgb = tuple(value & 0xF8 | value >> 5 for value in (r, g, b))
            lit = _rgba5551([c * gain for c, gain in zip(rgb, factors)], 255)
            visible |= lit != _rgba5551([c * gain for c, gain in zip(rgb, ambient)], 255)
            pixels.append(lit)
    return pixels if visible else None


def pack_spike_glow(canvas, pictures, numbers, animated, cells, report):
    exts, _, nodes = godot.parse(SCENE)
    mid_mask = int(nodes["Tileset/Mid"].props["light_mask"])
    mid_layer = next(i for i, (name, *_) in enumerate(FIRE_LAYERS) if name == "Mid")
    ambient = tuple(c / 255 for c in FIRE_LAYERS[mid_layer][1:])
    spikes = [n for n in nodes.values() if n.parent == FIRE_SPIKE_LIGHT_GROUP and not hidden(n, nodes)]
    template = godot.instance_path(spikes[0], exts).removeprefix("res://")
    light_exts, _, light_nodes = godot.parse(RES / template)
    light = light_nodes["."]
    with Image.open(RES / godot.res_path(light.props["texture"], light_exts)) as mask:
        gradient = mask.convert("L")
    candidates = defaultdict(list)
    size = m.TILE_SIZE
    for node in spikes:
        assert godot.instance_path(node, exts) == f"res://{template}" and not godot.is_transformed(node, nodes)
        if not int(node.props["range_item_cull_mask"]) & mid_mask:
            continue
        x, y = godot.world_pos(node, nodes)
        scale = number(node, "texture_scale", 1.0)
        hw, hh = gradient.width * scale / 2, gradient.height * scale / 2
        energy = number(node, "energy", number(light, "energy", 1.0))
        gain = tuple(c * energy for c in color(node))
        for ty in range(math.floor((y - hh) / size), math.ceil((y + hh) / size)):
            for tx in range(math.floor((x - hw) / size), math.ceil((x + hw) / size)):
                candidates[tx, ty].append((x, y, hw, hh, gain))

    columns = canvas.width // size
    capacity = columns * (canvas.height // size)
    variants = {}
    rows = []
    for x, y, *key in sorted(cells["Mid"], key=lambda cell: (cell[1], cell[0])):
        if (x, y) not in candidates:
            continue
        assert ("Mid", x, y) not in animated  # Spike-side walls use static tiles.
        pixels = _spike_glow_tile(pictures[numbers[tuple(key)]], x, y, candidates[x, y], gradient, ambient)
        if pixels is None:
            continue
        digest = tuple(pixels)
        tile_number = variants.setdefault(digest, len(pictures) + len(variants))
        if tile_number >= capacity:
            raise SystemExit("Fire spike glow does not fit in the existing tile atlas")
        tile = Image.new("RGBA", (size, size))
        tile.putdata(pixels)
        canvas.paste(tile, (tile_number % columns * size, tile_number // columns * size))
        cell = (y - report["min_y"]) * report["width"] + x - report["min_x"]
        rows.append(f"    {{ {cell}, {tile_number} }},")
    (ROOT / "generated/fire_spike_glow.h").write_text(f"""// Generated by tools/make_fire_stage_assets.py.
#pragma once

constexpr int FIRE_SPIKE_GLOW_LAYER = {mid_layer};
struct FireSpikeGlowTile {{ unsigned int cell; unsigned short tile; }};
constexpr FireSpikeGlowTile fireSpikeGlowTiles[] = {{
{chr(10).join(rows)}
}};
""", encoding="utf-8")
    print(f"Fire spike glow: {len(spikes)} lights, {len(variants)} variants in the existing atlas")


def build_tiles(tex3ds):
    m.STAGE_LAYERS = FIRE_LAYERS
    # Enable every animated tile declared in fire_level_tileset.tres (lava tubes, lava, panel lights).
    ts_text = TILESET.read_text(encoding="utf-8")
    m.AMBIENT_TILES = {
        (1, int(ax), int(ay))
        for ax, ay in re.findall(r"^(\d+):(\d+)/animation_", ts_text, re.M)
    }
    layers = m.read_scene_layers(SCENE)
    for name, *_ in FIRE_LAYERS:
        if name not in layers:
            raise SystemExit(f"fire scene has no layer {name}")
    # The fire tileset numbers its only source 0; the Tileset class counts from 1.
    layers = {k: [(x, y, s + 1, ax, ay, alt) for x, y, s, ax, ay, alt in v]
              for k, v in layers.items()}
    tileset = m.Tileset(TILESET)
    m.BUILD_DIR.mkdir(parents=True, exist_ok=True)
    lit_tileset_png = m.BUILD_DIR / "fire_tileset_lit.png"
    with Image.open(tileset.textures[0]) as raw_ts:
        _bake_fire_tileset(raw_ts.convert("RGBA")).save(lit_tileset_png)
    tileset.textures[0] = lit_tileset_png
    spawn = m.scene_player_position(SCENE)
    canvas, pictures, numbers, animated, frames, animations = m.build_atlas(layers, tileset)
    if len(pictures) > 2048:
        raise SystemExit(f"fire needs {len(pictures)} tiles, limit is 2048")
    frame_rows = "\n".join(f"    {{ {tile}, {ticks} }}," for tile, ticks in frames)
    anim_rows = "\n".join(
        f"    {{ {slot}, {first}, {count}, {phase} }},"
        for slot, first, count, phase in animations
    )
    (ROOT / "generated").mkdir(exist_ok=True)
    (ROOT / "generated/fire_tile_animations.h").write_text(f"""// Generated by tools/make_fire_stage_assets.py.
#pragma once

#include "intro_tile_animations.h"

constexpr StageTileFrame fireTileFrames[] = {{
{frame_rows}
}};

constexpr StageTileAnimation fireTileAnimations[] = {{
{anim_rows}
}};
""", encoding="utf-8")
    print(f"Fire animated tiles: {len(animated)} cells across {len(animations)} playback slots")
    data, report = m.build_stage(layers, tileset, canvas, numbers, animated, spawn)
    if report["width"] > 1024 or report["height"] > 192 or report["width"] * report["height"] > 1024 * 128:
        raise SystemExit("fire map does not fit the stage buffers")
    pack_spike_glow(canvas, pictures, numbers, animated, layers, report)
    (m.ROMFS_DIR / "fire_stage.bin").write_bytes(data)
    png = m.BUILD_DIR / "fire_tiles.png"
    m.BUILD_DIR.mkdir(parents=True, exist_ok=True)
    canvas.save(png)
    m.ATLAS_T3X = m.ROMFS_DIR / "fire_tiles.t3x"
    m.pack_texture(png, tex3ds)
    return report, spawn, len(pictures), len(data), canvas.size


def build_bg(tex3ds):
    atlas = Image.new("RGBA", (ATLAS, ATLAS), (0, 0, 0, 0))
    anim_atlas = Image.new("RGBA", (ATLAS, ATLAS), (0, 0, 0, 0))
    lava_patches = []
    lava_anim_start = [0] * 6
    lava_anim_count = [0] * 6

    with Image.open(SPRITES / "lavaBackground1.png") as lava:
        raw_lava = lava.convert("RGBA")
        lava_frames = [
            _scale_linear(raw_lava.crop((c * 550, r * 928, (c + 1) * 550, (r + 1) * 928)), 0.52)
            for r in range(2) for c in range(3)
        ]
        a = lava_frames[0]
        # Pack every changed vertical strip of frames 1..5 into fire_bg_anim.t3x (1024x1024 RAM).
        f0_rgb = lava_frames[0].convert("RGB")
        cursor_x = 0
        dedup = {}
        for fi in range(1, 6):
            lava_anim_start[fi] = len(lava_patches)
            fi_rgb = lava_frames[fi].convert("RGB")
            diff = ImageChops.difference(f0_rgb, fi_rgb)
            px = diff.load()
            cols = [x for x in range(550) if any(px[x, y] != (0, 0, 0) for y in range(928))]
            xr = []
            for x in cols:
                if not xr or x > xr[-1][1] + 4:
                    xr.append([x, x])
                else:
                    xr[-1][1] = x
            for x0, x1 in xr:
                bb = diff.crop((x0, 0, x1 + 1, 928)).getbbox()
                if not bb:
                    continue
                y0, y1 = bb[1], bb[3]
                pw, ph = x1 - x0 + 1, y1 - y0
                strip = lava_frames[fi].crop((x0, y0, x1 + 1, y1))
                key = (pw, ph, strip.tobytes())
                if key in dedup:
                    ax, ay = dedup[key]
                else:
                    if cursor_x + pw > ATLAS or ph > ATLAS:
                        raise SystemExit(f"fire_bg_anim overflow at frame {fi}: need {cursor_x + pw}x{ph}")
                    ax, ay = cursor_x, 0
                    anim_atlas.paste(strip, (ax, ay))
                    dedup[key] = (ax, ay)
                    cursor_x += pw
                lava_patches.append((ax, ay, pw, ph, x0, y0))
            lava_anim_count[fi] = len(lava_patches) - lava_anim_start[fi]

    with Image.open(SPRITES / "background1.png") as back:
        sheet = _scale_linear(back.convert("RGBA"), 0.52)
        b = sheet.crop((0, 0, 896, 500))                                      # frame 0 of SpriteFrames_dh4tm
        # Crucible tipping/pouring animation lives strictly inside (384, 263, 200x86).
        b_f1 = sheet.crop((896 + 384, 263, 896 + 584, 349))                   # frame 1 (tilting)
        b_f2 = sheet.crop((384, 500 + 263, 584, 500 + 349))                   # frame 2 (pouring)
    rects = {
        "lava": (0, 0, 550, 928),
        "back_l": (550, 0, 448, 500),
        "back_r": (550, 500, 448, 500),
        "back_anim1": (0, 928, 200, 86),
        "back_anim2": (200, 928, 200, 86),
    }
    atlas.paste(a, (0, 0))
    atlas.paste(b.crop((0, 0, 448, 500)), (550, 0))
    atlas.paste(b.crop((448, 0, 896, 500)), (550, 500))
    atlas.paste(b_f1, (0, 928))
    atlas.paste(b_f2, (200, 928))
    for x, y, w, h in rects.values():
        assert x >= 0 and y >= 0 and x + w <= ATLAS and y + h <= ATLAS, "bg rect clipped"
    for x, y, w, h, _, _ in lava_patches:
        assert x >= 0 and y >= 0 and x + w <= ATLAS and y + h <= ATLAS, "bg anim rect clipped"

    out = m.ROMFS_DIR / "fire_bg.t3x"
    out_anim = m.ROMFS_DIR / "fire_bg_anim.t3x"
    with TemporaryDirectory(prefix="fire_bg_") as d:
        png = Path(d) / "fire_bg.png"
        atlas.save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(out), str(png)], check=True)
        anim_png = Path(d) / "fire_bg_anim.png"
        anim_atlas.save(anim_png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(out_anim), str(anim_png)], check=True)

    patch_rows = "\n".join(
        f"    {{ {x}, {y}, {w}, {h}, {dx}, {dy} }},"
        for x, y, w, h, dx, dy in lava_patches
    )
    (ROOT / "generated/fire_bg.h").write_text(f"""// Generated by tools/make_fire_stage_assets.py.
#pragma once

#define FIRE_BG_ATLAS_WIDTH {ATLAS}
#define FIRE_BG_ATLAS_HEIGHT {ATLAS}

struct FireBgRect {{ int x, y, w, h; }};
struct FireBgPatch {{ int x, y, w, h, dstX, dstY; }};

// Background1: lavaBackground1.png frame 0, Parallax2D scale 0.2, repeat 713.805 x 928.
static const FireBgRect fire_bg_lava = {{ {', '.join(map(str, rects['lava']))} }};
// Background1 animated pipe strips (frames 1..5 at 6.0 FPS) packed in fire_bg_anim.t3x.
constexpr int FIRE_BG_LAVA_PATCH_COUNT = {len(lava_patches)};
static const FireBgPatch fire_bg_lava_patches[FIRE_BG_LAVA_PATCH_COUNT] =
{{
{patch_rows}
}};
static const int fire_bg_lava_anim_start[6] = {{ {', '.join(map(str, lava_anim_start))} }};
static const int fire_bg_lava_anim_count[6] = {{ {', '.join(map(str, lava_anim_count))} }};
// Background2: background1.png frame 0 split in two halves (left, right).
static const FireBgRect fire_bg_back[2] =
{{
    {{ {', '.join(map(str, rects['back_l']))} }},
    {{ {', '.join(map(str, rects['back_r']))} }},
}};
// Background2 animated crucible patches (frames 1 and 2 of SpriteFrames_dh4tm, 4 FPS: 10/1/8/1).
static const FireBgRect fire_bg_back_anim[2] =
{{
    {{ {', '.join(map(str, rects['back_anim1']))} }},
    {{ {', '.join(map(str, rects['back_anim2']))} }},
}};
constexpr float FIRE_BG_BACK_ANIM_X = 384.0f;
constexpr float FIRE_BG_BACK_ANIM_Y = 263.0f;

// Top-left of each sprite in world space (scroll_offset + position - half size).
constexpr float FIRE_BG_LAVA_X = 1239.805f;
constexpr float FIRE_BG_LAVA_Y = 99.0f;
constexpr float FIRE_BG_LAVA_REPEAT_X = 713.805f;
constexpr float FIRE_BG_LAVA_REPEAT_Y = 928.0f;
constexpr float FIRE_BG_BACK_X = -679.0f;
constexpr float FIRE_BG_BACK_Y = -195.0f;
constexpr float FIRE_BG_SCROLL = 0.2f;
""", encoding="utf-8")
    print(f"fire_bg_anim: {len(lava_patches)} patches ({cursor_x}px wide), {out_anim.stat().st_size:,} bytes")
    return out.stat().st_size


def write_progression(spawn):
    def rect(r):
        return "{ " + ", ".join(f"{v:.6f}f" for v in r) + " }"
    zones = "\n".join(f"    {{ {rect(a)}, {rect(l)} }}," for a, l in CAMERA_ZONES)
    cps = "\n".join(f"    {{ {x}.0f, {y}.0f, {f} }}," for x, y, f in CHECKPOINTS)
    kills = "\n".join(f"    {rect(k)}," for k in KILL_RECTS)
    (ROOT / "generated/fire_progression.h").write_text(f"""// Generated by tools/make_fire_stage_assets.py.
#pragma once

#include "../source/camera.h"

constexpr int FIRE_ZONE_COUNT = {len(CAMERA_ZONES)};
static constexpr CameraZone fireCameraZones[FIRE_ZONE_COUNT] =
{{
{zones}
}};

constexpr float FIRE_SPAWN_X = {spawn[0]}.0f;
constexpr float FIRE_SPAWN_Y = {spawn[1]}.0f;
constexpr int FIRE_FOREGROUND_FIRST_LAYER = {FIRE_FOREGROUND_FIRST};

struct FireCheckpoint {{ float x, y; int faceLeft; }};
constexpr int FIRE_CHECKPOINT_COUNT = {len(CHECKPOINTS)};
// Node positions from fire_level.gd, indexed by checkpoint number minus one.
static constexpr FireCheckpoint fireCheckpoints[FIRE_CHECKPOINT_COUNT] =
{{
{cps}
}};

static constexpr WorldRect fireKillRects[] =
{{
{kills}
}};
""", encoding="utf-8")


def main():
    tex3ds = m.find_tex3ds(m.find_devkitpro())
    m.ROMFS_DIR.mkdir(parents=True, exist_ok=True)
    (ROOT / "generated").mkdir(exist_ok=True)
    report, spawn, tiles, size, atlas = build_tiles(tex3ds)
    write_progression(spawn)
    bg_size = build_bg(tex3ds)
    t3x = (m.ROMFS_DIR / "fire_tiles.t3x").stat().st_size
    print(f"Fire map: {report['width']}x{report['height']} tiles, origin {report['min_x']},{report['min_y']}")
    print(f"Fire spawn: {spawn}")
    print(f"Fire atlas: {atlas[0]}x{atlas[1]}, {tiles} tiles; rect clipping: none")
    print(f"Fire layers: {report['layers']}  solid cells: {report['solid']}  shapes: {report['shapes']}")
    print(f"fire_stage.bin: {size:,} bytes; fire_tiles.t3x: {t3x:,} bytes; fire_bg.t3x: {bg_size:,} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
