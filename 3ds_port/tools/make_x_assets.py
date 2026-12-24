#!/usr/bin/env python3
"""Prepare the Nintendo 3DS assets for the X body sprite sheet.

``extract_player_sprites.py`` writes the raw sprite sheet and the animation
table into ``assets_raw/player``.  This script turns that pair into the two
artefacts the 3DS build needs:

``romfs/x_sheet.t3x``
    The sheet packed into a 512x512 RGBA5551 texture with ``tex3ds``.  The
    texture is uploaded with nearest filtering, so the pixel art keeps its
    hard edges.  The texture lives in the RomFS and is read at start up.

``generated/x_anims.h``
    The animation table: every animation with its name, its loop flag and
    the rectangle and the duration of every frame.

The sheet is pasted into the top left corner of the 512x512 canvas, so the
frame rectangles of the animation table stay valid without any remapping.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

from ambient_palette import bake_ambient, bake_display_curve
from extract_player_sprites import parse_sprite_frames_section, split_sections

try:
    from PIL import Image
except ImportError:  # pragma: no cover - Pillow is required for the build
    Image = None

ROOT = Path(__file__).resolve().parent.parent
RAW_DIR = ROOT / "assets_raw" / "player"
ROMFS_DIR = ROOT / "romfs"
GENERATED_DIR = ROOT / "generated"
BUILD_DIR = ROOT / "build"

SHEET_NAME = "mmx_character_sprites"
SHEET_PNG = RAW_DIR / f"{SHEET_NAME}.png"
SHEET_JSON = RAW_DIR / f"{SHEET_NAME}.json"
CACHED_TSCN = ROOT / "tools" / ".cache" / "tscn" / f"{SHEET_NAME}.tscn"
BUSTER_IMPORT = ROOT.parent / "Regenesisresources/.godot/imported"
BUSTER_SHEET = (ROOT.parent / "Regenesisresources/assets/sprites/Player/XSprites/Imports"
                / "MMX Character Sprites Buster.png")
BUSTER_X, BUSTER_Y = 414, 0
BUSTER2_SHEET = BUSTER_SHEET.with_name("MMX Character Sprites Buster2.png")
GLOVE_SHEET = BUSTER_SHEET.with_name("MMX Character Sprites Gloves.png")
BOOT_SHEET = BUSTER_SHEET.with_name("MMX Character Sprites Boots.png")
CHEST2_SHEET = BUSTER_SHEET.with_name("MMX Character Sprites Chest2.png")
BUSTER2_X, BUSTER2_Y = 414, 88
BUSTER_OVERLAYS = (
    ("x_buster", BUSTER_SHEET, BUSTER_X, BUSTER_Y),
    ("x_buster2", BUSTER2_SHEET, BUSTER2_X, BUSTER2_Y),
)

# Exact PlayerSprite.adjusted_vert_animations from Regenesisresources/scripts/Player/player_sprite.gd.
ADJUSTED_VERT_ANIMATIONS = {
    "jump": -22,
    "jumpOffWall": -22,
    "jumpOffWallWhileShooting": -22,
    "jumpWhileShooting": -22,
    "fall": -22,
    "fallWhileShooting": -22,
    "climbLadder": -22,
    "climbLadderWhileShooting": -22,
    "kick": -22,
    "inAirJump": -22,
    "inAirJumpWhileShooting": -22,
    "punch": -22,
    "wallDrag": -22,
    "wallDragWhileShooting": -22,
    "landing": -25,
    "landingWhileShooting": -25,
}

ATLAS_SIZE = 512
ATLAS_NAME = "x_sheet"
ATLAS_PNG = BUILD_DIR / f"{ATLAS_NAME}_{ATLAS_SIZE}.png"
ATLAS_T3X = ROMFS_DIR / f"{ATLAS_NAME}.t3x"
WATER_ATLAS_PNG = BUILD_DIR / "water_x_sheet.png"
WATER_ATLAS_T3X = ROMFS_DIR / "water_x_sheet.t3x"
HEADER = GENERATED_DIR / "x_anims.h"

# The GPU texture format the sheet is packed into: 5 bits per colour channel
# and one alpha bit, which halves the size of the texture.
TEX3DS_FORMAT_RGBA5551 = 2

DEVKITPRO_CANDIDATES = (
    "C:/devkitPro",
    "D:/devkitPro",
    "/opt/devkitpro",
    "/c/devkitPro",
)


# --------------------------------------------------------------------------
# Toolchain
# --------------------------------------------------------------------------
def find_devkitpro() -> Path:
    """Locate the devkitPro installation that holds ``tex3ds``."""
    env = os.environ.get("DEVKITPRO")
    if env:
        candidate = Path(env)
        if candidate.is_dir():
            return candidate
    for raw in DEVKITPRO_CANDIDATES:
        candidate = Path(raw)
        if candidate.is_dir():
            return candidate
    raise SystemExit(
        "devkitPro was not found. Install it or set the DEVKITPRO variable."
    )


def find_tex3ds(devkitpro: Path) -> Path:
    """Locate the texture packer inside the devkitPro installation."""
    for name in ("tex3ds.exe", "tex3ds"):
        candidate = devkitpro / "tools" / "bin" / name
        if candidate.is_file():
            return candidate
    found = shutil.which("tex3ds")
    if found:
        return Path(found)
    raise SystemExit("tex3ds was not found inside the devkitPro installation.")


# --------------------------------------------------------------------------
# Atlas
# --------------------------------------------------------------------------
def build_atlas() -> Path:
    """Paste the sheet into a power of two canvas and return its path."""
    if Image is None:
        raise SystemExit("Pillow is required to build the atlas.")

    with Image.open(SHEET_PNG) as image:
        sheet = image.convert("RGBA")

    if sheet.width > ATLAS_SIZE or sheet.height > ATLAS_SIZE:
        raise SystemExit(
            f"the sheet is {sheet.width}x{sheet.height} and does not fit "
            f"into a {ATLAS_SIZE}x{ATLAS_SIZE} atlas."
        )

    canvas = Image.new("RGBA", (ATLAS_SIZE, ATLAS_SIZE), (0, 0, 0, 0))
    canvas.paste(sheet, (0, 0))
    previous_bottom = 0
    for _, art, x, y in BUSTER_OVERLAYS:
        with Image.open(art) as src:
            buster = src.convert("RGBA")
        if (sheet.width > x or x + buster.width >= ATLAS_SIZE
                or y < previous_bottom or y + buster.height >= ATLAS_SIZE):
            raise ValueError(f"{art.name} does not fit beside the base X sheet")
        canvas.paste(buster, (x, y))
        previous_bottom = y + buster.height

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    bake_ambient(canvas).save(ATLAS_PNG)
    bake_display_curve(canvas).save(WATER_ATLAS_PNG)
    return ATLAS_PNG


def pack_texture(png: Path, tex3ds: Path, output: Path) -> None:
    """Convert the atlas into the texture the 3DS reads at run time."""
    ROMFS_DIR.mkdir(parents=True, exist_ok=True)
    command = [
        str(tex3ds),
        "-f",
        "rgba5551",
        "-o",
        str(output),
        str(png),
    ]
    print("+ " + " ".join(command))
    subprocess.run(command, check=True)


def read_texture_header(path: Path) -> tuple[int, int, int, int]:
    """Return the size, the format and the sub texture count of a ``.t3x``.

    The layout is the one the ``Tex3DS`` reader of libctru expects: a packed
    header of five bytes followed by one record per sub texture.
    """
    data = path.read_bytes()
    if len(data) < 17:
        raise SystemExit(f"{path} is too short to be a texture.")

    count, params, fmt, mipmaps = struct.unpack_from("<HBBB", data, 0)
    width = 1 << ((params & 0x07) + 3)
    height = 1 << (((params >> 3) & 0x07) + 3)
    return width, height, fmt, count


def verify_texture(path: Path) -> None:
    """Check that the packed texture has the expected shape."""
    width, height, fmt, count = read_texture_header(path)
    if (width, height) != (ATLAS_SIZE, ATLAS_SIZE):
        raise SystemExit(
            f"the atlas is {width}x{height} instead of {ATLAS_SIZE}x{ATLAS_SIZE}."
        )
    if fmt != TEX3DS_FORMAT_RGBA5551:
        raise SystemExit(f"the atlas uses the texture format {fmt}.")
    if count != 1:
        raise SystemExit(f"the atlas holds {count} sub textures instead of one.")
    if has_mipmaps(path):
        raise SystemExit("the atlas carries mipmaps.")


def has_mipmaps(path: Path) -> bool:
    """Return whether the texture carries mipmaps."""
    data = path.read_bytes()
    return data[4] != 0


# --------------------------------------------------------------------------
# Animation table
# --------------------------------------------------------------------------
def load_atlas_margins(path=CACHED_TSCN) -> dict[tuple[int, int, int, int], tuple[int, int, int, int]]:
    """Read AtlasTexture region -> margin rects from the cached Godot SpriteFrames .tscn."""
    if not path.is_file():
        return {}
    text = path.read_text(encoding="utf-8", errors="ignore")
    margins: dict[tuple[int, int, int, int], tuple[int, int, int, int]] = {}
    for block in text.split("\n\n"):
        rm = re.search(r"region = Rect2\(([^)]+)\)", block)
        if not rm:
            continue
        reg = tuple(int(round(float(v))) for v in rm.group(1).split(","))
        mm = re.search(r"margin = Rect2\(([^)]+)\)", block)
        mg = tuple(int(round(float(v))) for v in mm.group(1).split(",")) if mm else (0, 0, 0, 0)
        margins[reg] = mg  # type: ignore[index]
    return margins


def build_table(payload: dict) -> tuple[list[dict], list[dict]]:
    """Flatten the animation table of the extracted sheet."""
    frames: list[dict] = []
    animations: list[dict] = []
    margins = load_atlas_margins()

    for anim in payload.get("animations", []):
        name = str(anim.get("name", "")).strip()
        if not name:
            continue
        speed = float(anim.get("speed", 1.0) or 0.0)
        if speed <= 0.0:
            speed = 1.0
        pos_y = ADJUSTED_VERT_ANIMATIONS.get(name, -26)

        start = len(frames)
        for frame in anim.get("frames", []):
            duration = float(frame.get("duration", 0.0) or 0.0)
            # Godot scales the duration of a frame with the speed of the
            # animation, so the real time on screen is duration / speed.
            milliseconds = int(round(duration / speed * 1000.0))
            fx, fy, fw, fh = int(frame["x"]), int(frame["y"]), int(frame["w"]), int(frame["h"])
            offset_y = 0
            mg = margins.get((fx, fy, fw, fh))
            if mg is not None:
                _, my, _, mh = mg
                canvas_h = fh + mh
                # Match Godot AnimatedSprite2D (centered, PlayerSprite.position.y = pos_y)
                # relative to idle feet at player.y = 0 (idle bot_rel = -0.5).
                offset_y = int(round(pos_y + (my + fh - canvas_h * 0.5) + 0.5))
            frames.append(
                {
                    "x": fx,
                    "y": fy,
                    "w": fw,
                    "h": fh,
                    "duration": max(1, min(65535, milliseconds)),
                    "offsetY": offset_y,
                }
            )

        count = len(frames) - start
        if count == 0:
            continue

        # The centre of the area the animation covers keeps the sprite still
        # while the frames of the animation change.
        left = min(f["x"] for f in frames[start:])
        top = min(f["y"] for f in frames[start:])
        right = max(f["x"] + f["w"] for f in frames[start:])
        bottom = max(f["y"] + f["h"] for f in frames[start:])

        animations.append(
            {
                "name": name,
                "start": start,
                "count": count,
                "anchorX": (left + right) // 2,
                "anchorY": (top + bottom) // 2,
                "loop": bool(anim.get("loop", False)),
                "speed": speed,
            }
        )

    return frames, animations


def buster_overlays(frames, animations, sheet, offset_x, offset_y):
    """Align each supplied armor cel against the corresponding base cel's original canvas."""
    matches = list(BUSTER_IMPORT.glob(f"{sheet.stem}.aseprite-*.tscn"))
    if len(matches) != 1:
        raise ValueError(f"Expected one imported SpriteFrames scene for {sheet.name}")
    path = matches[0]
    layout, clips = {}, {}
    for section in split_sections(path.read_text(encoding="utf-8")):
        header, body = section["header"], "\n".join(section["lines"])
        if 'type="AtlasTexture"' in header:
            key = re.search(r'id="([^"]+)"', header)[1]
            layout[key] = tuple(map(int, re.search(r"region = Rect2\(([^)]+)\)", body)[1].split(",")))
        elif 'type="SpriteFrames"' in header:
            clips = {clip["name"]: clip["frames"] for clip in parse_sprite_frames_section(section)}

    base_margins = load_atlas_margins()
    armor_margins = load_atlas_margins(path)
    result = []
    with Image.open(sheet) as src:
        alpha = src.convert("RGBA").getchannel("A")
    for anim in animations:
        clip = clips.get(anim["name"], ())
        for frame_number in range(anim["count"]):
            base = frames[anim["start"] + frame_number]
            key = clip[frame_number]["texture"] if frame_number < len(clip) else None
            if key is None:
                result.append((0, 0, 0, 0, 0, 0))
                continue
            rect = layout[key]
            x, y, w, h = rect
            if not alpha.crop((x, y, x + w, y + h)).getbbox():
                result.append((0, 0, 0, 0, 0, 0))
                continue
            bx, by, bw, bh = base_margins[(base["x"], base["y"], base["w"], base["h"])]
            ax, ay, aw, ah = armor_margins[rect]
            dx2 = 2 * (ax - bx) + base["w"] + bw - w - aw
            dy2 = 2 * (ay - by) + base["h"] + bh - h - ah
            result.append((x + offset_x, y + offset_y, w, h, dx2, dy2))
    return result


def write_header(frames: list[dict], animations: list[dict]) -> None:
    """Write the animation table as a C header."""
    lines: list[str] = []
    lines.append("/* Generated by tools/make_x_assets.py -- do not edit. */")
    lines.append("#pragma once")
    lines.append("")
    lines.append("#include <3ds/types.h>")
    lines.append("")
    lines.append(f"#define X_ATLAS_WIDTH   {ATLAS_SIZE}")
    lines.append(f"#define X_ATLAS_HEIGHT  {ATLAS_SIZE}")
    lines.append(f"#define X_FRAME_COUNT   {len(frames)}")
    lines.append(f"#define X_ANIM_COUNT    {len(animations)}")
    lines.append("")
    lines.append("/* One frame: its rectangle inside the atlas and how long it is")
    lines.append(" * shown, in milliseconds. */")
    lines.append("typedef struct")
    lines.append("{")
    lines.append("\tu16 x;")
    lines.append("\tu16 y;")
    lines.append("\tu16 w;")
    lines.append("\tu16 h;")
    lines.append("\tu16 durationMs;")
    lines.append("\ts16 offsetY;")
    lines.append("} XFrame;")
    lines.append("")
    lines.append("/* One animation: its frames and the centre of the area it covers,")
    lines.append(" * which keeps the sprite still while the animation plays. */")
    lines.append("typedef struct")
    lines.append("{")
    lines.append("\tconst char* name;")
    lines.append("\tu16 frameStart;")
    lines.append("\tu16 frameCount;")
    lines.append("\tu16 anchorX;")
    lines.append("\tu16 anchorY;")
    lines.append("\tu8 loop;")
    lines.append("\tu8 reserved[3];")
    lines.append("\tfloat speed;")
    lines.append("} XAnim;")
    lines.append("")
    lines.append(f"static const XFrame x_frames[X_FRAME_COUNT] =")
    lines.append("{")
    for frame in frames:
        lines.append(
            "\t{ %4d, %4d, %3d, %3d, %5d, %3d }," % (
                frame["x"],
                frame["y"],
                frame["w"],
                frame["h"],
                frame["duration"],
                frame["offsetY"],
            )
        )
    lines.append("};")
    lines.append("")
    lines.append(f"static const XAnim x_anims[X_ANIM_COUNT] =")
    lines.append("{")
    for anim in animations:
        lines.append(
            '\t{ "%s", %4d, %3d, %4d, %4d, %d, { 0, 0, 0 }, %ff },' % (
                anim["name"],
                anim["start"],
                anim["count"],
                anim["anchorX"],
                anim["anchorY"],
                1 if anim["loop"] else 0,
                anim["speed"],
            )
        )
    lines.append("};")
    lines.append("")
    lines += [
        "/* Armor cel rectangle and twice its offset from the base cel's top-left. */",
        "struct XBusterOverlay { u16 x, y, w, h; s16 dx2, dy2; };",
    ]
    for name, sheet, x, y in (*BUSTER_OVERLAYS, ("x_gloves", GLOVE_SHEET, 0, 0),
                              ("x_boots", BOOT_SHEET, 0, 0), ("x_chest2", CHEST2_SHEET, 0, 0)):
        lines.extend([f"static const XBusterOverlay {name}[X_FRAME_COUNT] =", "{"])
        lines.extend("\t{ %d, %d, %d, %d, %d, %d }," % row
                     for row in buster_overlays(frames, animations, sheet, x, y))
        lines.extend(["};", ""])

    GENERATED_DIR.mkdir(parents=True, exist_ok=True)
    HEADER.write_text("\n".join(lines), encoding="utf-8")


# --------------------------------------------------------------------------
def main() -> int:
    if not SHEET_PNG.is_file() or not SHEET_JSON.is_file():
        raise SystemExit(
            f"{SHEET_PNG} or {SHEET_JSON} is missing; run "
            "tools/extract_player_sprites.py first."
        )

    payload = json.loads(SHEET_JSON.read_text(encoding="utf-8"))

    devkitpro = find_devkitpro()
    tex3ds = find_tex3ds(devkitpro)
    print(f"devkitPro: {devkitpro}")
    print(f"tex3ds:    {tex3ds}")

    atlas = build_atlas()
    pack_texture(atlas, tex3ds, ATLAS_T3X)
    pack_texture(WATER_ATLAS_PNG, tex3ds, WATER_ATLAS_T3X)
    verify_texture(ATLAS_T3X)
    verify_texture(WATER_ATLAS_T3X)

    frames, animations = build_table(payload)
    write_header(frames, animations)

    total = sum(f["duration"] for f in frames)
    print(f"atlas:     {ATLAS_T3X} ({ATLAS_T3X.stat().st_size} bytes)")
    print(f"table:     {HEADER} ({len(animations)} animations, {len(frames)} frames)")
    print(f"duration:  {total} ms of animation")
    return 0


if __name__ == "__main__":
    sys.exit(main())
