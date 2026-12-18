#!/usr/bin/env python3
"""Pack the buster shots and the movement effects into one small texture.

The original game keeps its shots and its effects in Godot scenes that point
into the big sprite sheets of ``Regenesisresources``.  The 3DS build cannot
afford those sheets, so only the frames that are really needed are copied
into one small power of two texture:

``romfs/fx_sheet.t3x``
    The packed frames, radial light and spotlight masks as a 16-bit RGBA4
    texture. Lights sample linearly while the pixel art samples nearest.

``generated/fx_anims.h``
    The animation table: every animation with its name, its loop flag and
    the rectangle and the duration of every frame.

Nothing inside ``Regenesisresources/`` is written to, the scenes and the
sheets are only read.

The frames are taken from these scenes of the original game:

``scenes/FX/Shots/standard_shot.tscn``       the lemon shot
``scenes/FX/Shots/charge_shot_lvl1.tscn``    the charged shot of level one
``scenes/FX/Shots/charge_shot_lvl2.tscn``    the charged shot of level two
``scenes/FX/dash_smoke.tscn``                the smoke of the dash
``scenes/FX/wall_smoke.tscn``                the smoke of the slide on a wall
``scenes/FX/wall_spark.tscn``                the sparks of the wall
``scenes/Player/player.tscn``                the aura that surrounds X while his
                                            shot is charged (the
                                            ``ChargingAnimation`` of X, which
                                            uses ``chargingSprites.png``)
"""
from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

from ambient_palette import bake_ambient

try:
    from PIL import Image, ImageFilter
except ImportError:  # pragma: no cover - Pillow is required for the build
    Image = None

SCRIPT_DIR = Path(__file__).resolve().parent
ROOT = SCRIPT_DIR.parent
REPO_ROOT = ROOT.parent
RESOURCES = REPO_ROOT / "Regenesisresources"

ROMFS_DIR = ROOT / "romfs"
GENERATED_DIR = ROOT / "generated"
BUILD_DIR = ROOT / "build"

ATLAS_NAME = "fx_sheet"
ATLAS_T3X = ROMFS_DIR / f"{ATLAS_NAME}.t3x"
HEADER = GENERATED_DIR / "fx_anims.h"

# The size of the texture.  A 512x512 texture holds the frames of the shots,
# of the effects and of the two auras of the charge; the script falls back on
# a bigger one when needed. A 512x512 RGBA4 texture uses 512 KiB.
ATLAS_SIZE = 512
ATLAS_FALLBACK_SIZE = 1024
LIGHT_SIZE = 64
LIGHT_PADDING = 1

DEVKITPRO_CANDIDATES = (
    "C:/devkitPro",
    "D:/devkitPro",
    "/opt/devkitpro",
    "/c/devkitPro",
)

# The scenes of the original game and the animations that are taken from them.
# The name on the right is the name the animation gets in the table of the
# 3DS build.
SOURCES = (
    {
        "scene": "scenes/FX/Shots/standard_shot.tscn",
        "animations": (
            ("initialShot", "lemonStart"),
            ("default", "lemon"),
            ("shotHit", "lemonHit"),
        ),
    },
    {
        "scene": "scenes/FX/Shots/charge_shot_lvl1.tscn",
        "animations": (
            ("default", "charge1"),
            ("shotHit", "charge1Hit"),
        ),
    },
    {
        "scene": "scenes/FX/Shots/charge_shot_lvl2.tscn",
        "animations": (
            ("startingShot", "charge2Start"),
            ("default", "charge2"),
            ("shotHit", "charge2Hit"),
        ),
    },
    {
        # The weapon of Arson Vulpine: the big fireball of the volley.
        "scene": "scenes/FX/Shots/standard_fire_shot_main.tscn",
        "animations": (
            ("initialShot", "fireMainStart"),
            ("default", "fireMain"),
            ("shotHit", "fireMainHit"),
            ("hitFloor", "fireMainFloor"),
        ),
    },
    {
        # ... and the three small ones.  The underwater animations are left out (no water
        # on the 3DS); the floor animation is the flame a fireball leaves on the ground.
        "scene": "scenes/FX/Shots/standard_fire_shot.tscn",
        "animations": (
            ("initialShot", "fireStart"),
            ("default", "fire"),
            ("shotHit", "fireHit"),
            ("hitFloor", "fireFloor"),
        ),
    },
    {
        # The pillar of the charged fire shot: it falls to the floor and burns there.
        "scene": "scenes/FX/Shots/charged_fire_shot.tscn",
        "animations": (
            ("initialShot", "firePillarStart"),
            ("default", "firePillar"),
            ("falling", "firePillarFall"),
            ("shotHit", "firePillarHit"),
        ),
    },
    {
        "scene": "scenes/FX/dash_smoke.tscn",
        "animations": (
            ("default", "dashSmoke"),
        ),
    },
    {
        "scene": "scenes/FX/wall_smoke.tscn",
        "animations": (
            ("default", "wallSmoke"),
        ),
    },
    {
        "scene": "scenes/FX/wall_spark.tscn",
        "animations": (
            ("default", "wallSpark"),
        ),
    },
    {
        # The aura of the charge is not a scene of its own: it is the
        # ``ChargingAnimation`` of X inside the scene of the player.  Only the
        # SpriteFrames of that node are read, the animations of the other
        # nodes of the scene are left alone.
        "scene": "scenes/Player/player.tscn",
        "sprite_frames": "SpriteFrames_oayte",
        "animations": (
            ("lvl1", "chargeAura1"),
            ("lvl2", "chargeAura2"),
        ),
    },
)

SWAMP_SOURCES = (
    {
        "scene": "scenes/FX/Shots/standard_swamp_shot.tscn",
        "animations": (("initialShot", "swampStart"), ("default", "swamp"), ("shotHit", "swampHit")),
    },
    {
        "scene": "scenes/FX/Shots/charged_swamp_shot.tscn",
        "sprite_frames": "SpriteFrames_mfdk3",
        "animations": (("initialShot", "swampShieldStart"), ("default", "swampShield"),
                       ("shotHit", "swampShieldHit")),
    },
    {
        "scene": "scenes/FX/Shots/charged_swamp_shot.tscn",
        "sprite_frames": "SpriteFrames_jl5k6",
        "animations": (("default", "swampShieldDust"),),
    },
    {
        "scene": "scenes/FX/air_jump.tscn",
        "animations": (("default", "airJump"),),
    },
)

SNOW_SOURCES = (
    {
        "scene": "scenes/FX/Shots/standard_snow_shot.tscn",
        "animations": (("initialShot", "snowStart"), ("straightShot", "snowStraight"),
                       ("angleShot", "snowAngle"), ("shotHit", "snowHit")),
    },
    {
        "scene": "scenes/FX/Shots/charged_snow_shot.tscn",
        "animations": (("default", "snowCharged"),),
    },
)

# The parsing of the Godot text resources.
SECTION_RE = re.compile(r"^\[(?P<kind>[a-z_]+)\b.*\]\s*$")
ID_RE = re.compile(r'\bid="([^"]+)"')
PATH_RE = re.compile(r'\bpath="([^"]+)"')
REGION_RE = re.compile(
    r"\bregion\s*=\s*Rect2\(\s*(-?[\d.]+)\s*,\s*(-?[\d.]+)\s*,"
    r"\s*(-?[\d.]+)\s*,\s*(-?[\d.]+)\s*\)"
)
ATLAS_REF_RE = re.compile(r'atlas\s*=\s*ExtResource\(\s*"([^"]+)"\s*\)')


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
# The parsing of the Godot text resources
# --------------------------------------------------------------------------
def split_sections(text: str) -> list[dict]:
    """Split a Godot text resource into its sections."""
    sections: list[dict] = []
    current: dict | None = None
    for line in text.splitlines():
        match = SECTION_RE.match(line)
        if match:
            current = {
                "kind": match.group("kind"),
                "header": line,
                "lines": [],
            }
            sections.append(current)
        elif current is not None:
            current["lines"].append(line)
    return sections


def extract_balanced(text: str, start: int) -> str | None:
    """Return the balanced ``[...]`` literal that starts at ``start``."""
    depth = 0
    index = start
    in_string = False
    while index < len(text):
        char = text[index]
        if in_string:
            if char == "\\":
                index += 2
                continue
            if char == '"':
                in_string = False
        else:
            if char == '"':
                in_string = True
            elif char in "[{":
                depth += 1
            elif char in "]}":
                depth -= 1
                if depth == 0:
                    return text[start : index + 1]
        index += 1
    return None


def parse_scene(path: Path, sprite_frames_id: str | None = None) -> dict:
    """Return the animations of a Godot scene that uses an atlas texture.

    ``sprite_frames_id`` names one ``SpriteFrames`` sub resource of the scene;
    when it is given only the animations of that sub resource are returned.
    This keeps the big scene of the player readable: the aura of the charge
    lives in the ``ChargingAnimation`` node, which has its own SpriteFrames
    next to the ones of the other nodes.
    """
    text = path.read_text(encoding="utf-8", errors="ignore")
    sections = split_sections(text)

    textures: dict[str, str] = {}
    regions: dict[str, tuple[int, int, int, int]] = {}
    region_texture: dict[str, str] = {}
    sprite_frames: list[dict] = []

    for section in sections:
        kind = section["kind"]
        head = section["header"]
        body = "\n".join(section["lines"])

        if kind == "ext_resource":
            if "Texture2D" not in head:
                continue
            path_match = PATH_RE.search(head)
            id_match = ID_RE.search(head)
            if path_match and id_match and path_match.group(1).lower().endswith(".png"):
                textures[id_match.group(1)] = path_match.group(1)

        elif kind == "sub_resource":
            if "AtlasTexture" in head:
                id_match = ID_RE.search(head)
                region_match = None
                for line in section["lines"]:
                    region_match = REGION_RE.search(line)
                    if region_match:
                        break
                if id_match and region_match:
                    regions[id_match.group(1)] = tuple(
                        int(float(value)) for value in region_match.groups()
                    )
                    # Every cut out of the sheet names the sheet it comes from.
                    atlas_match = ATLAS_REF_RE.search(body)
                    if atlas_match:
                        region_texture[id_match.group(1)] = atlas_match.group(1)
            elif "SpriteFrames" in head:
                id_match = ID_RE.search(head)
                if sprite_frames_id is None or (
                    id_match and id_match.group(1) == sprite_frames_id
                ):
                    sprite_frames.append({"body": body})

    animations = []
    for entry in sprite_frames:
        body = entry["body"]

        start = body.find("animations")
        if start < 0:
            continue
        bracket = body.find("[", body.find("=", start))
        if bracket < 0:
            continue
        raw = extract_balanced(body, bracket)
        if raw is None:
            continue

        for anim in split_animations(raw):
            frames = []
            texture = None
            for index, ref in enumerate(anim["frames"]):
                rect = regions.get(ref)
                if rect is None:
                    continue
                atlas_id = region_texture.get(ref)
                if atlas_id and atlas_id in textures:
                    texture = textures[atlas_id]
                frames.append(
                    {
                        "x": rect[0],
                        "y": rect[1],
                        "w": rect[2],
                        "h": rect[3],
                        "duration": anim["durations"][index]
                        if index < len(anim["durations"])
                        else 1.0,
                    }
                )
            if not frames or texture is None:
                continue
            animations.append(
                {
                    "name": anim["name"],
                    "loop": anim["loop"],
                    "speed": anim["speed"],
                    "texture": texture,
                    "frames": frames,
                }
            )

    return {"animations": animations}


def split_animations(raw: str) -> list[dict]:
    """Split the ``animations`` array of a SpriteFrames resource."""
    result: list[dict] = []
    # Every animation looks like {"frames": [...], "loop": 0, "name": &"x",
    # "speed": 12.0}.  The parts are read one by one.
    for chunk in raw.split('"frames":')[1:]:
        body = chunk.split('"loop":', 1)
        if len(body) != 2:
            continue
        frames_text, tail = body
        loop_match = re.search(r"(\d+)", tail)
        name_match = re.search(r'"name":\s*&"([^"]*)"', tail)
        speed_match = re.search(r'"speed":\s*([0-9.]+)', tail)
        if not (loop_match and name_match and speed_match):
            continue
        refs = re.findall(r'SubResource\(\s*"([^"]+)"\s*\)', frames_text)
        durations = [
            float(value)
            for value in re.findall(r'"duration":\s*([0-9.]+)', frames_text)
        ]
        result.append(
            {
                "loop": int(loop_match.group(1)),
                "name": name_match.group(1),
                "speed": float(speed_match.group(1)),
                "frames": refs,
                "durations": durations,
            }
        )
    return result


def resolve_texture(texture_path: str) -> Path:
    """Map a ``res://`` texture reference to a file on disk."""
    relative = texture_path
    if relative.startswith("res://"):
        relative = relative[len("res://") :]
    return RESOURCES / relative.replace("/", os.sep)


# --------------------------------------------------------------------------
# The packing
# --------------------------------------------------------------------------
def pack_frames(frames: list[dict], size: int) -> dict[int, tuple[int, int]] | None:
    """Place the frames on a square canvas with a simple shelf packer."""
    order = sorted(range(len(frames)), key=lambda i: -frames[i]["h"])
    placed: dict[int, tuple[int, int]] = {}
    x = 0
    y = 0
    row_height = 0
    for index in order:
        frame = frames[index]
        if frame["w"] > size or frame["h"] > size:
            return None
        if x + frame["w"] > size:
            x = 0
            y += row_height
            row_height = 0
        if y + frame["h"] > size:
            return None
        placed[index] = (x, y)
        x += frame["w"]
        row_height = max(row_height, frame["h"])
    return placed


def build_animation_list(sources=SOURCES) -> tuple[list[dict], list[dict]]:
    """Read the scenes of the original game and list the frames to pack."""
    frames: list[dict] = []
    animations: list[dict] = []

    for source in sources:
        scene_path = RESOURCES / source["scene"].replace("/", os.sep)
        if not scene_path.is_file():
            raise SystemExit(f"{scene_path} is missing.")
        parsed = parse_scene(scene_path, source.get("sprite_frames"))
        by_name = {anim["name"]: anim for anim in parsed["animations"]}

        for wanted, new_name in source["animations"]:
            anim = by_name.get(wanted)
            if anim is None:
                raise SystemExit(
                    f"the animation {wanted} is missing in {source['scene']}."
                )
            texture = resolve_texture(anim["texture"])
            if not texture.is_file():
                raise SystemExit(f"{texture} is missing.")

            start = len(frames)
            for frame in anim["frames"]:
                speed = anim["speed"] if anim["speed"] > 0 else 1.0
                milliseconds = int(round(frame["duration"] / speed * 1000.0))
                frames.append(
                    {
                        "texture": texture,
                        "sx": frame["x"],
                        "sy": frame["y"],
                        "x": 0,
                        "y": 0,
                        "w": frame["w"],
                        "h": frame["h"],
                        "duration": max(1, min(65535, milliseconds)),
                    }
                )
            count = len(frames) - start
            if count == 0:
                raise SystemExit(
                    f"the animation {wanted} of {source['scene']} has no frames."
                )
            animations.append(
                {
                    "name": new_name,
                    "start": start,
                    "count": count,
                    "loop": 1 if anim["loop"] else 0,
                    "speed": anim["speed"],
                }
            )

    return frames, animations


def build_atlas(frames: list[dict], placed: dict[int, tuple[int, int]], size: int):
    """Paste the frames into the canvas."""
    canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    cache: dict[Path, Image.Image] = {}
    for index, frame in enumerate(frames):
        sheet = cache.get(frame["texture"])
        if sheet is None:
            sheet = Image.open(frame["texture"]).convert("RGBA")
            cache[frame["texture"]] = sheet
        piece = sheet.crop(
            (
                frame["sx"],
                frame["sy"],
                frame["sx"] + frame["w"],
                frame["sy"] + frame["h"],
            )
        )
        canvas.paste(piece, placed[index])
    return canvas


def padded_light_mask(alpha: Image.Image) -> Image.Image:
    """Store the falloff for both surface-color and emissive blending."""
    light = Image.merge("RGBA", (alpha, alpha, alpha, alpha))
    size = (alpha.width + 2 * LIGHT_PADDING, alpha.height + 2 * LIGHT_PADDING)
    padded = Image.new("RGBA", size)
    padded.paste(light, (LIGHT_PADDING, LIGHT_PADDING))
    return padded


def build_light_radial() -> Image.Image:
    """Use the scene's 64x64 light falloff."""
    path = RESOURCES / "assets/sprites/Gradients/roundGradient.png"
    with Image.open(path) as gradient:
        if gradient.size != (LIGHT_SIZE, LIGHT_SIZE):
            raise SystemExit(f"Expected a {LIGHT_SIZE}x{LIGHT_SIZE} gradient in {path}.")
        return padded_light_mask(gradient.convert("L"))


def build_streetlight_beam() -> Image.Image:
    """Take the Landscape/BridgeLights sprite region from intro_level.tscn."""
    path = RESOURCES / "assets/sprites/Map/IntroLevel/spotLight.png"
    with Image.open(path) as spotlight:
        alpha = spotlight.crop((0, 20, 137, 172)).getchannel("A")
        return padded_light_mask(alpha.filter(ImageFilter.GaussianBlur(2.0)))


def build_spotlight() -> Image.Image:
    """Pack the soft triangle shared by the room and bridge projectors."""
    path = RESOURCES / "assets/sprites/Gradients/triangleGradientSoft.png"
    with Image.open(path) as gradient:
        mask = gradient.convert("L").resize((96, 96), Image.Resampling.LANCZOS)
        return padded_light_mask(mask)


# --------------------------------------------------------------------------
# The output
# --------------------------------------------------------------------------
def pack_texture(png: Path, tex3ds: Path, output=ATLAS_T3X, pixel_format="rgba4") -> None:
    """Convert the atlas into the texture the 3DS reads at run time."""
    ROMFS_DIR.mkdir(parents=True, exist_ok=True)
    command = [
        str(tex3ds),
        "-f",
        pixel_format,
        "-o",
        str(output),
        str(png),
    ]
    print("+ " + " ".join(command))
    subprocess.run(command, check=True)


def write_header(
    frames: list[dict], animations: list[dict], size: int, light_frames: dict[str, int]
) -> None:
    """Write the animation table as a C header."""
    lines: list[str] = []
    lines.append("/* Generated by tools/make_fx_assets.py -- do not edit. */")
    lines.append("#pragma once")
    lines.append("")
    lines.append("#include <3ds/types.h>")
    lines.append("")
    lines.append(f"#define FX_ATLAS_WIDTH   {size}")
    lines.append(f"#define FX_ATLAS_HEIGHT  {size}")
    lines.append(f"#define FX_FRAME_COUNT   {len(frames)}")
    lines.append(f"#define FX_ANIM_COUNT    {len(animations)}")
    for name, index in light_frames.items():
        lines.append(f"#define {name} {index}")
    lines.append("")
    lines.append("/* One frame of an effect: its rectangle inside the atlas and")
    lines.append(" * how long it is shown, in milliseconds. */")
    lines.append("typedef struct")
    lines.append("{")
    lines.append("\tu16 x;")
    lines.append("\tu16 y;")
    lines.append("\tu16 w;")
    lines.append("\tu16 h;")
    lines.append("\tu16 durationMs;")
    lines.append("\tu16 reserved;")
    lines.append("} FxFrame;")
    lines.append("")
    lines.append("/* One animation of an effect: its frames and its speed. */")
    lines.append("typedef struct")
    lines.append("{")
    lines.append("\tconst char* name;")
    lines.append("\tu16 frameStart;")
    lines.append("\tu16 frameCount;")
    lines.append("\tu8 loop;")
    lines.append("\tu8 reserved[3];")
    lines.append("\tfloat speed;")
    lines.append("} FxAnim;")
    lines.append("")
    lines.append(f"static const FxFrame fx_frames[FX_FRAME_COUNT] =")
    lines.append("{")
    for frame in frames:
        lines.append(
            "\t{ %4d, %4d, %3d, %3d, %5d, 0 }," % (
                frame["x"],
                frame["y"],
                frame["w"],
                frame["h"],
                frame["duration"],
            )
        )
    lines.append("};")
    lines.append("")
    lines.append(f"static const FxAnim fx_anims[FX_ANIM_COUNT] =")
    lines.append("{")
    for anim in animations:
        lines.append(
            '\t{ "%s", %4d, %3d, %d, { 0, 0, 0 }, %ff },' % (
                anim["name"],
                anim["start"],
                anim["count"],
                1 if anim["loop"] else 0,
                anim["speed"],
            )
        )
    lines.append("};")
    lines.append("")

    GENERATED_DIR.mkdir(parents=True, exist_ok=True)
    HEADER.write_text("\n".join(lines), encoding="utf-8")


# --------------------------------------------------------------------------
def main() -> int:
    if Image is None:
        raise SystemExit("Pillow is required to build the atlas of the effects.")

    devkitpro = find_devkitpro()
    tex3ds = find_tex3ds(devkitpro)
    print(f"devkitPro: {devkitpro}")
    print(f"tex3ds:    {tex3ds}")

    frames, animations = build_animation_list()
    lights = {
        "FX_LIGHT_RADIAL_FRAME": build_light_radial(),
        "FX_STREETLIGHT_BEAM_FRAME": build_streetlight_beam(),
        "FX_SPOTLIGHT_FRAME": build_spotlight(),
    }
    packing_frames = frames + [
        {"w": image.width, "h": image.height} for image in lights.values()
    ]

    size = ATLAS_SIZE
    placed = pack_frames(packing_frames, size)
    if placed is None:
        size = ATLAS_FALLBACK_SIZE
        placed = pack_frames(packing_frames, size)
    if placed is None:
        raise SystemExit("the frames do not fit into the atlas.")

    # Light masks are pasted after grading the gameplay effects.
    canvas = bake_ambient(build_atlas(frames, placed, size))
    # The table of the animations holds the place of the frame in the atlas.
    for index, frame in enumerate(frames):
        frame["x"], frame["y"] = placed[index]
    light_frames = {}
    for name, image in lights.items():
        index = len(frames)
        light_frames[name] = index
        x, y = placed[index]
        canvas.paste(image, (x, y))
        frames.append({
            "x": x + LIGHT_PADDING,
            "y": y + LIGHT_PADDING,
            "w": image.width - 2 * LIGHT_PADDING,
            "h": image.height - 2 * LIGHT_PADDING,
            "duration": 0,
        })

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    atlas_png = BUILD_DIR / f"{ATLAS_NAME}_{size}.png"
    canvas.save(atlas_png)

    pack_texture(atlas_png, tex3ds)
    swamp_frames, swamp_anims = build_animation_list(SWAMP_SOURCES)
    swamp_size = 256
    swamp_rects = pack_frames(swamp_frames, swamp_size)
    assert swamp_rects is not None, "Swamp FX must fit in the 256x256 atlas"
    swamp_png = BUILD_DIR / "swamp_weapon_fx.png"
    bake_ambient(build_atlas(swamp_frames, swamp_rects, swamp_size)).save(swamp_png)
    pack_texture(swamp_png, tex3ds, ROMFS_DIR / "swamp_weapon_fx.t3x", "rgba5551")
    light_frames["FX_SWAMP_FIRST_FRAME"] = len(frames)
    light_frames["FX_SWAMP_ATLAS_SIZE"] = swamp_size
    for index, frame in enumerate(swamp_frames):
        frame["x"], frame["y"] = swamp_rects[index]
    for anim in swamp_anims:
        anim["start"] += len(frames)
    frames.extend(swamp_frames)
    animations.extend(swamp_anims)

    snow_frames, snow_anims = build_animation_list(SNOW_SOURCES)
    snow_size = 128
    snow_rects = pack_frames(snow_frames, snow_size)
    assert snow_rects is not None, "Snow FX must fit in the 128x128 atlas"
    snow_png = BUILD_DIR / "snow_weapon_fx.png"
    bake_ambient(build_atlas(snow_frames, snow_rects, snow_size)).save(snow_png)
    pack_texture(snow_png, tex3ds, ROMFS_DIR / "snow_weapon_fx.t3x", "rgba5551")
    light_frames["FX_SNOW_FIRST_FRAME"] = len(frames)
    light_frames["FX_SNOW_ATLAS_SIZE"] = snow_size
    for index, frame in enumerate(snow_frames):
        frame["x"], frame["y"] = snow_rects[index]
    for anim in snow_anims:
        anim["start"] += len(frames)
    frames.extend(snow_frames)
    animations.extend(snow_anims)
    write_header(frames, animations, size, light_frames)

    print(f"atlas:     {ATLAS_T3X} ({ATLAS_T3X.stat().st_size} bytes, {size}x{size})")
    print(
        f"table:     {HEADER} "
        f"({len(animations)} animations, {len(frames)} frames)"
    )
    for anim in animations:
        print(f"  {anim['name']:<14} {anim['count']} frames")
    return 0


if __name__ == "__main__":
    sys.exit(main())
