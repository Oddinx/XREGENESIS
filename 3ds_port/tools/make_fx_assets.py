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
import math
import re
import shutil
import subprocess
import sys
from pathlib import Path

import audit_godot_stage as godot
from ambient_palette import bake_ambient
from make_fire_boss_assets import BossAtlas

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
            ("protectedHit", "charge1ProtectedHit"),
        ),
    },
    {
        "scene": "scenes/FX/Shots/charge_shot_lvl2.tscn",
        "animations": (
            ("startingShot", "charge2Start"),
            ("default", "charge2"),
            ("shotHit", "charge2Hit"),
            ("protectedHit", "charge2ProtectedHit"),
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
        # The floor animation is the flame a fireball leaves on the ground.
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
    {
        "scene": "scenes/FX/small_smoke.tscn",
        "animations": (("default", "battonBoneSmoke"),),
    },
    {
        "scene": "scenes/FX/player_dying.tscn",
        "sprite_frames": "SpriteFrames_2xmkj",
        "animations": (("default", "playerDeathOrb"),),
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

DESERT_SOURCES = (
    {
        "scene": "scenes/FX/Shots/standard_desert_shot.tscn",
        "sprite_frames": "SpriteFrames_1trep",
        "animations": (("initialShot", "desertStart"), ("shotHit", "desertHit")),
    },
    {
        "scene": "scenes/FX/Shots/charged_desert_shot.tscn",
        "sprite_frames": "SpriteFrames_1trep",
        "animations": (("default", "desertCharged"), ("shotHit", "desertChargedHit")),
    },
)

UNDERWATER_FIRE_SOURCES = (
    {
        "scene": "scenes/FX/Shots/standard_fire_shot.tscn",
        "animations": (("defaultUnderwater", "fireUnderwater"), ("shotHitUnderwater", "fireHitUnderwater")),
    },
    {
        "scene": "scenes/FX/Shots/charged_fire_shot.tscn",
        "animations": (("defaultUnderwater", "firePillarUnderwater"),
                       ("fallingUnderwater", "firePillarFallUnderwater")),
    },
)

AIR_SHOT_SOURCES = (
    {
        "scene": "scenes/FX/Shots/standard_air_shot.tscn",
        "animations": (("initialShot", "airStart"), ("default", "air")),
    },
    {
        "scene": "scenes/FX/Shots/charged_air_shot.tscn",
        "animations": (("initialShot", "airChargedStart"), ("default", "airCharged")),
    },
)

WATER_SOURCES = tuple(
    {
        "scene": f"scenes/FX/Shots/{kind}_water_shot.tscn",
        "animations": (("initialShot", f"{prefix}Start"), ("default", prefix),
                       ("shotHitAir", f"{prefix}Hit"), ("shotHitFloor", f"{prefix}Splash")),
    }
    for kind, prefix in (("standard", "hydro"), ("charged", "hydroCharged"))
)

SPACE_SOURCES = (
    {
        "scene": "scenes/FX/Shots/standard_space_shot.tscn",
        "animations": (("initialShot", "spaceStart"), ("default", "space"), ("shotHit", "spaceHit")),
        "keep_blank_frames": True,
    },
    {
        "scene": "scenes/FX/Shots/standard_space_shot2.tscn",
        "animations": (("default", "spaceShard"), ("shotHit", "spaceShardHit")),
        "keep_blank_frames": True,
    },
    {
        "scene": "scenes/FX/Shots/charged_space_shot.tscn",
        "animations": (("initialShot", "spaceShieldStart"), ("default", "spaceShield"),
                       ("deflect", "spaceShieldDeflect"), ("shotHit", "spaceShieldHit")),
        "keep_blank_frames": True,
    },
)

HADOUKEN_SOURCES = (
    {
        "scene": "scenes/FX/Shots/hadouken.tscn",
        "animations": (("default", "hadouken"), ("shotHit", "hadoukenHit")),
        "keep_blank_frames": True,
    },
)

AIR_SOURCES = AIR_SHOT_SOURCES + (
    {
        "scene": "scenes/FX/punch_spark.tscn",
        "animations": (("default", "punchSpark"),),
        "keep_blank_frames": True,
    },
)

TRAIN_SOURCES = (
    {
        "scene": "scenes/FX/Shots/standard_train_shot.tscn",
        "animations": (("initialShot", "trainStart"), ("default", "train"), ("shotHit", "trainHit")),
    },
    {
        "scene": "scenes/FX/Shots/charged_train_shot.tscn",
        "animations": (("initialShot", "trainChargedStart"), ("default", "trainCharged"),
                       ("shotHit", "trainChargedHit")),
    },
    {
        "scene": "scenes/FX/Shots/charge_shot_lvl3.tscn",
        "sprite_frames": "SpriteFrames_1hy0f",
        "animations": (("startingShot", "chargeBeamStart"), ("default", "chargeBeam")),
    },
    {
        "scene": "scenes/FX/Shots/charge_shot_lvl3.tscn",
        "sprite_frames": "SpriteFrames_c7e87",
        "keep_blank_frames": True,
        "animations": (("default", "chargeBeamCore"), ("fade", "chargeBeamFade")),
    },
    {
        "scene": "scenes/FX/Shots/charge_shot_lvl3.tscn",
        "sprite_frames": "SpriteFrames_j1lyr",
        "keep_blank_frames": True,
        "animations": (("fade", "chargeBeamDisperse"),),
    },
    {
        "scene": "scenes/Player/player.tscn",
        "sprite_frames": "SpriteFrames_oayte",
        "animations": (("lvl3", "chargeAura3"),),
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


def parse_scene(path: Path, sprite_frames_id: str | None = None, keep_blank_frames=False) -> dict:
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

        for anim in split_animations(raw, keep_blank_frames):
            frames = []
            texture = None
            for index, ref in enumerate(anim["frames"]):
                rect = regions.get(ref)
                if rect is None:
                    if ref is None:
                        frames.append({"duration": anim["durations"][index]})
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
            # The final blank holds until the Godot node is freed. There is nothing left to draw.
            while frames and "w" not in frames[-1]:
                frames.pop()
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


def split_animations(raw: str, keep_blank_frames=False) -> list[dict]:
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
        if keep_blank_frames:
            refs = [ref or None for ref in re.findall(
                r'"texture":\s*(?:SubResource\(\s*"([^"]+)"\s*\)|null)', frames_text
            )]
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
def pack_frames(frames: list[dict], size: int, height: int | None = None) -> dict[int, tuple[int, int]] | None:
    """Place the frames on a canvas with a simple shelf packer."""
    height = size if height is None else height
    order = sorted(range(len(frames)), key=lambda i: -frames[i]["h"])
    placed: dict[int, tuple[int, int]] = {}
    x = 0
    y = 0
    row_height = 0
    for index in order:
        frame = frames[index]
        if frame["w"] > size or frame["h"] > height:
            return None
        if x + frame["w"] > size:
            x = 0
            y += row_height
            row_height = 0
        if y + frame["h"] > height:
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
        parsed = parse_scene(scene_path, source.get("sprite_frames"), source.get("keep_blank_frames", False))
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
                if "w" not in frame:
                    frames.append({"image": Image.new("RGBA", (1, 1)), "w": 1, "h": 1,
                                   "duration": milliseconds})
                    continue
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
        canvas.paste(frame_image(frame, cache), placed[index])
    return canvas


def frame_image(frame, cache):
    if "image" in frame:
        return frame["image"]
    texture = frame["texture"]
    if texture not in cache:
        with Image.open(texture) as sheet:
            cache[texture] = sheet.convert("RGBA")
    x, y = frame["sx"], frame["sy"]
    return cache[texture].crop((x, y, x + frame["w"], y + frame["h"]))


def bake_air_shot_colors(frames, animations):
    from sprite_lighting import bake_sprite_frames, scene_light

    by_name = {anim["name"]: anim for anim in animations}
    cache = {}
    for source in AIR_SHOT_SOURCES:
        textures, _, nodes = godot.parse(RESOURCES / source["scene"])
        sprite = nodes["AnimatedSprite2D"]
        modulate = tuple(map(float, sprite.props["modulate"][6:-1].split(",")))
        # Keep effective opacity in C++ so RGBA5551 can retain the silhouette.
        rgb_modulate = (*modulate[:3], 1.0)
        self_light = nodes["SelfLight"]
        has_self_light = int(sprite.props["light_mask"]) & int(self_light.props["range_item_cull_mask"])
        light_states = []
        if has_self_light:
            # The shot script flickers SelfLight between 0.2 and 1.7. Air's ambient level is 0.2.
            scene_energy = float(self_light.props["energy"])
            for suffix, energy in (("Low", 0.4), ("High", 1.9)):
                light_states.append((suffix, scene_light(RESOURCES, textures, nodes, "SelfLight",
                                                        energy_offset=energy - scene_energy)))
        for _, name in source["animations"]:
            anim = by_name[name]
            base = frames[anim["start"]:anim["start"] + anim["count"]]
            images = [frame_image(frame, cache) for frame in base]
            for frame, image in zip(base, bake_sprite_frames(images, nodes, "AnimatedSprite2D", [],
                                                              ambient_energy=0, modulate=rgb_modulate)):
                frame["image"] = image
            for suffix, light in light_states:
                animations.append({**anim, "name": name + suffix, "start": len(frames)})
                lit = bake_sprite_frames(images, nodes, "AnimatedSprite2D", [light],
                                         ambient_energy=0, modulate=rgb_modulate)
                frames.extend({**frame, "image": image} for frame, image in zip(base, lit))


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


def append_desert_cone(frames, first_frame):
    """Export the normal Sand Spreader flash and emitters from its scene."""
    import audit_godot_stage as godot
    from make_desert_stage_assets import particle_ramp, particle_resource, particle_values, sub_id
    from make_gameplay_assets import sections
    from make_swamp_stage_assets import cpp_float, row, rows

    scene = RESOURCES / DESERT_SOURCES[0]["scene"]
    exts, _, nodes = godot.parse(scene)
    blocks = dict(sections(scene.read_text(encoding="utf-8")))
    flash = nodes["DesertBossShotFlash"]
    parsed = parse_scene(scene, sub_id(flash.props["sprite_frames"]))
    clip, = parsed["animations"]
    sx, sy = godot.vec(flash, "scale")
    ox, oy = godot.vec(flash, "offset")
    fx, fy = godot.vec(flash, "position")
    opacity = particle_values(flash.props["modulate"])[3]
    assert not clip["loop"] and sx == sy
    image = Image.open(resolve_texture(clip["texture"])).convert("RGBA")
    pivots = []
    for frame in clip["frames"]:
        x, y, w, h = (frame[k] for k in ("x", "y", "w", "h"))
        w2, h2 = round(w * sx), round(h * sy)
        alpha = image.crop((x, y, x + w, y + h)).getchannel("A").resize((w2, h2), Image.Resampling.BOX)
        mask = alpha.point(lambda a: round(a * opacity))
        left, top, right, bottom = mask.getbbox()
        mask = mask.crop((left, top, right, bottom))
        # RGBA5551 stores the smooth opacity in RGB for the mask blend pass.
        decal = Image.merge("RGBA", (mask, mask, mask, Image.new("L", mask.size, 255)))
        index = first_frame + len(frames)
        pivots.append(row([str(index), cpp_float(ox * sx + (left + right - w2) * 0.5),
                          cpp_float(oy * sy + (top + bottom - h2) * 0.5)]))
        frames.append({"image": decal, "w": decal.width, "h": decal.height, "duration": 1})

    emitters = []
    ramps = []
    spread = None
    for name, budget, texture_path in (("GPUParticles", 112, "Shots/desertParticles.png"),
                                       ("Particles2", 36, "ChargedShots/chargedDesertParticle.png")):
        right, left = (nodes[f"AnimatedSprite2D/{name}{side}"].props for side in ("Right", "Left"))
        process = [particle_resource(blocks, "ParticleProcessMaterial", props["process_material"])
                   for props in (right, left)]
        material = process[0]
        assert budget <= int(right["amount"]) and right["lifetime"] == left["lifetime"]
        assert all(process[1][k] == v for k, v in material.items() if k not in ("direction", "color_ramp"))
        assert particle_values(material["gravity"]) == (0, 0, 0)
        texture = Image.open(RESOURCES / "assets/sprites/Player" / texture_path).convert("RGBA")
        if name == "GPUParticles":
            # The pale SelfLight whitens the fine grains near the muzzle.
            alpha = texture.getchannel("A")
            texture = Image.new("RGBA", texture.size, (255, 255, 255, 0))
            texture.putalpha(alpha)
        index = first_frame + len(frames)
        frames.append({"image": texture, "w": texture.width, "h": texture.height, "duration": 1})
        angle = math.radians(float(material.get("spread", 45)))
        assert spread is None or angle == spread
        spread = angle
        values = [float(right["lifetime"]), float(right.get("preprocess", 0)), float(right.get("speed_scale", 1)),
                  float(material["initial_velocity_min"]), float(material["initial_velocity_max"]),
                  float(material["scale_min"]), float(material.get("scale_max", 1))]
        emitters.append(row([str(index), str(budget), *map(cpp_float, values)]))
        ramps.append(rows("{\n" + rows(particle_ramp(blocks, m["color_ramp"], (1, 1, 1, 1))) + "\n}" for m in process))

    script = (RESOURCES / godot.res_path(nodes["."].props["script"], exts)).read_text(encoding="utf-8")
    left_angle = float(re.search(r"desert_boss_shot_flash\.rotation_degrees = (-?[\d.]+)", script)[1])
    light = nodes["SelfLight"]
    radius = 32 * float(light.props["texture_scale"])
    headings = [spread * (2 * (i + 0.5) / 32 - 1) for i in range(32)]
    return f"""// Generated by make_fx_assets.py from standard_desert_shot.tscn.
#pragma once

constexpr float DESERT_FLASH_FPS = {cpp_float(clip['speed'])};
constexpr float DESERT_FLASH_X = {cpp_float(fx)}, DESERT_FLASH_Y = {cpp_float(fy)};
constexpr float DESERT_FLASH_RIGHT = {cpp_float(float(flash.props['rotation']))};
constexpr float DESERT_FLASH_LEFT = {cpp_float(math.radians(left_angle % 360))};
constexpr float DESERT_SPRAY_TIME = {cpp_float(float(nodes['particleTimer'].props['wait_time']))};
constexpr float DESERT_SHOT_LIGHT_RADIUS = {cpp_float(radius)};
struct DesertConeFlashFrame {{ int image; float cx, cy; }};
constexpr DesertConeFlashFrame desertConeFlashFrames[] = {{
{rows(pivots)}
}};
struct DesertConeEmitter {{
    int image, count;
    float lifetime, preprocess, speedScale, minSpeed, maxSpeed, minScale, maxScale;
}};
constexpr DesertConeEmitter desertConeEmitters[] = {{
{rows(emitters)}
}};
struct DesertConeHeading {{ float x, y; }};
constexpr DesertConeHeading desertConeHeadings[] = {{
{rows(row(map(cpp_float, (math.cos(a), math.sin(a)))) for a in headings)}
}};
constexpr unsigned char desertConeRamps[][2][64][4] = {{
{rows('{' + ramp + '}' for ramp in ramps)}
}};
"""


def append_desert_burst(frames, first_frame):
    """Export the charged shot's full-size flash masks and radial emitters."""
    import audit_godot_stage as godot
    from make_desert_stage_assets import particle_ramp, particle_resource, particle_values, sub_id
    from make_gameplay_assets import sections
    from make_swamp_stage_assets import cpp_float, row, rows

    scene = RESOURCES / DESERT_SOURCES[1]["scene"]
    exts, _, nodes = godot.parse(scene)
    blocks = dict(sections(scene.read_text(encoding="utf-8")))
    flash = nodes["DesertBossShotFlash"]
    _, _, base = godot.parse(RESOURCES / godot.res_path(flash.instance, exts))
    parsed = parse_scene(scene, sub_id(flash.props["sprite_frames"]))
    clip, = parsed["animations"]
    ox, oy = godot.vec(base["."], "offset")
    opacity = particle_values(flash.props["modulate"])[3]
    pivots = []
    with Image.open(resolve_texture(clip["texture"])) as source:
        alpha = source.convert("RGBA").getchannel("A")
        for frame in clip["frames"]:
            x, y, w, h = (frame[key] for key in ("x", "y", "w", "h"))
            mask = alpha.crop((x, y, x + w, y + h)).point(lambda a: round(a * opacity))
            left, top, right, bottom = mask.getbbox()
            mask = mask.crop((left, top, right, bottom))
            image = Image.merge("RGBA", (mask, mask, mask, Image.new("L", mask.size, 255)))
            pivots.append(row([str(first_frame + len(frames)), cpp_float(ox + (left + right - w) * 0.5),
                               cpp_float(oy + (top + bottom - h) * 0.5)]))
            frames.append({"image": image, "w": image.width, "h": image.height, "duration": 1})

    placements = []
    for suffix in ("", "2", "3", "4"):
        node = nodes["DesertBossShotFlash" + suffix]
        assert particle_values(node.props["modulate"])[3] == opacity
        placements.append(row(map(cpp_float, (*godot.vec(node, "position"), float(node.props["rotation"])))))

    emitters, ramps = [], []
    for name, count in (("Particles", 48), ("Particles2", 32)):
        props = nodes[f"AnimatedSprite2D/{name}"].props
        material = particle_resource(blocks, "ParticleProcessMaterial", props["process_material"])
        assert count <= int(props["amount"]) and float(material["spread"]) == 180
        jitter = float(props.get("explosiveness", 0))
        values = [float(props["lifetime"]), float(props.get("speed_scale", 1)), (1 - jitter),
                  float(material["initial_velocity_min"]), float(material["initial_velocity_max"]),
                  float(material["scale_min"]), float(material.get("scale_max", 1))]
        emitters.append(row([str(count), *map(cpp_float, values)]))
        ramps.append(rows(particle_ramp(blocks, material["color_ramp"], (1, 1, 1, 1))))

    light = nodes["WorldLight"]
    flash_light = base["WorldLight"]
    light_image = RESOURCES / godot.res_path(light.props["texture"], exts)
    with Image.open(light_image) as source:
        radius = source.width * 0.5
    headings = [math.tau * (i + 0.5) / 64 for i in range(64)]
    return f"""// Generated by make_fx_assets.py from charged_desert_shot.tscn.
#pragma once

constexpr float DESERT_BURST_FLASH_FPS = {cpp_float(clip['speed'])};
constexpr float DESERT_ORB_LIGHT_RADIUS = {cpp_float(radius * float(light.props['texture_scale']))};
constexpr float DESERT_BURST_LIGHT_RADIUS = {cpp_float(radius * float(flash_light.props['texture_scale']))};
constexpr DesertConeFlashFrame desertBurstFrames[] = {{
{rows(pivots)}
}};
struct DesertBurstFlash {{ float x, y, angle; }};
constexpr DesertBurstFlash desertBurstFlashes[] = {{
{rows(placements)}
}};
struct DesertBurstEmitter {{
    int count;
    float lifetime, speedScale, emissionSpan, minSpeed, maxSpeed, minScale, maxScale;
}};
constexpr DesertBurstEmitter desertBurstEmitters[] = {{
{rows(emitters)}
}};
constexpr DesertConeHeading desertBurstHeadings[] = {{
{rows(row(map(cpp_float, (math.cos(a), math.sin(a)))) for a in headings)}
}};
constexpr unsigned char desertBurstRamps[][64][4] = {{
{rows('{' + ramp + '}' for ramp in ramps)}
}};
"""


def weapon_world_light_data():
    from make_desert_stage_assets import particle_values
    from make_swamp_stage_assets import cpp_float

    light_rows = []
    for stage, kind, charged in (
        ("air", "AIR", False), ("air", "AIR_CHARGED", True),
        ("fire", "FIRE", False), ("fire", "FIRE_CHARGED", True),
        ("train", "TRAIN", False), ("train", "TRAIN_CHARGED", True),
        ("water", "WATER", False), ("water", "WATER_CHARGED", True),
        ("snow", "SNOW", False), ("snow", "SNOW_CHARGED", True),
        ("space", "SPACE", False), ("space", "SPACE_SHARD", False), ("space", "SPACE_SHIELD", True),
        ("swamp", "SWAMP", False), ("swamp", "SWAMP_SHIELD", True),
    ):
        variant = "charged" if charged else "standard"
        suffix = "2" if kind == "SPACE_SHARD" else ""
        scene = RESOURCES / f"scenes/FX/Shots/{variant}_{stage}_shot{suffix}.tscn"
        exts, _, nodes = godot.parse(scene)
        node = nodes["WorldLight"]
        props = node.props
        if "texture" in props:
            texture = godot.res_path(props["texture"], exts)
        else:
            base_exts, _, base = godot.parse(RESOURCES / godot.res_path(node.instance, exts))
            texture = godot.res_path(base["."].props["texture"], base_exts)
        with Image.open(RESOURCES / texture) as image:
            scale = float(props["texture_scale"])
            sx, sy = godot.vec(node, "scale", (1, 1))
            rx, ry = image.width * sx * scale / 2, image.height * sy * scale / 2
        x, y = godot.vec(node, "position")
        rgb = particle_values(props.get("color", "Color(1, 1, 1, 1)"))[:3]
        script = (RESOURCES / godot.res_path(nodes["."].props["script"], exts)).read_text(encoding="utf-8")
        energies = [float(value or 0) for value in re.findall(
            r'world_light\.energy = (?:(\d+\.\d+) \+ )?GameManager\.ambient_level', script)]
        assert len(energies) == 2, scene
        period = max(1, round(60 * float(nodes["lightFlickerTimer"].props["wait_time"])))
        values = ", ".join(map(cpp_float, (x, y, rx, ry, *rgb, *energies)))
        light_rows.append(f"    case SHOT_{kind}: return {{ {values}, {period} }};")
    cases = "\n".join(light_rows)
    return f"""// Generated from the Godot weapon WorldLight nodes and their flicker scripts.
#pragma once

struct WeaponWorldLight {{
    float x, y, radiusX, radiusY, r, g, b, high, low;
    int period;
}};

inline WeaponWorldLight weaponWorldLight(ShotKind kind)
{{
    switch (kind)
    {{
{cases}
    case SHOT_FIRE_MAIN: return weaponWorldLight(SHOT_FIRE);
    default: return {{}};
    }}
}}
"""


def append_weapon_trail(frames, animations, name, scene_path, emitter):
    from godot_timeline import property_value
    from make_desert_stage_assets import particle_resource, sub_id
    from make_gameplay_assets import sections

    scene = RESOURCES / scene_path
    exts, _, nodes = godot.parse(scene)
    blocks = dict(sections(scene.read_text(encoding="utf-8")))
    texture_id = sub_id(nodes[emitter].props["texture"])
    texture = blocks[f'sub_resource type="AnimatedTexture" id="{texture_id}"']
    material = particle_resource(blocks, "ParticleProcessMaterial", nodes[emitter].props["process_material"])
    scale = (float(material.get("scale_min", 1)) + float(material.get("scale_max", 1))) / 2
    start = len(frames)
    count = int(property_value(texture, "frames"))
    for i in range(count):
        with Image.open(RESOURCES / godot.res_path(property_value(texture, f"frame_{i}/texture"), exts)) as source:
            image = source.convert("RGBA")
        image = image.resize(tuple(max(1, round(size * scale)) for size in image.size), Image.Resampling.NEAREST)
        duration = round(1000 * float(property_value(texture, f"frame_{i}/duration")))
        frames.append({"image": image, "w": image.width, "h": image.height, "duration": duration})
    animations.append({"name": name, "start": start, "count": count, "loop": True, "speed": 10.0})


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
    death_orb = next(anim for anim in animations if anim["name"] == "playerDeathOrb")
    death_frames = range(death_orb["start"], death_orb["start"] + death_orb["count"])
    death_images = {}
    for index in death_frames:
        frame = frames[index]
        image = frame_image(frame, death_images)
        left, top, right, bottom = image.getchannel("A").getbbox()
        # Remove transparent padding symmetrically to preserve Godot's pivot.
        x = min(left, image.width - right)
        y = min(top, image.height - bottom)
        cropped = image.crop((x, y, image.width - x, image.height - y))
        frame.update(image=cropped, w=cropped.width, h=cropped.height)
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
    fire_cache = {}
    for anim in animations:
        if anim["name"].startswith("fire"):
            for index in range(anim["start"], anim["start"] + anim["count"]):
                canvas.paste(frame_image(frames[index], fire_cache), placed[index])
    # Preserve the cyan and white highlights of the self-lit death orbs.
    for index in death_frames:
        canvas.paste(frames[index]["image"], placed[index])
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
    build_atlas(swamp_frames, swamp_rects, swamp_size).save(swamp_png)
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
    append_weapon_trail(snow_frames, snow_anims, "snowChargeTrail", SNOW_SOURCES[1]["scene"],
                        "AnimatedSprite2D/GPUParticlesRight")
    snow_size = 128
    snow_rects = pack_frames(snow_frames, snow_size)
    assert snow_rects is not None, "Snow FX must fit in the 128x128 atlas"
    snow_png = BUILD_DIR / "snow_weapon_fx.png"
    build_atlas(snow_frames, snow_rects, snow_size).save(snow_png)
    pack_texture(snow_png, tex3ds, ROMFS_DIR / "snow_weapon_fx.t3x", "rgba5551")
    light_frames["FX_SNOW_FIRST_FRAME"] = len(frames)
    light_frames["FX_SNOW_ATLAS_SIZE"] = snow_size
    for index, frame in enumerate(snow_frames):
        frame["x"], frame["y"] = snow_rects[index]
    for anim in snow_anims:
        anim["start"] += len(frames)
    frames.extend(snow_frames)
    animations.extend(snow_anims)

    desert_frames, desert_anims = build_animation_list(DESERT_SOURCES)
    # The orb and impact cels use their own light mask in Godot. Keep their
    # source palette instead of baking the Intro stage's ambient tint into them.
    unlit_start = next(anim["start"] for anim in desert_anims if anim["name"] == "desertCharged")
    desert_cone = append_desert_cone(desert_frames, len(frames))
    desert_burst = append_desert_burst(desert_frames, len(frames))
    desert_width, desert_height = 512, 256
    desert_rects = pack_frames(desert_frames, desert_width - 1, desert_height - 1)
    assert desert_rects is not None, "Desert FX must fit in the 512x256 atlas"
    desert_png = BUILD_DIR / "desert_weapon_fx.png"
    desert_atlas = Image.new("RGBA", (desert_width, desert_height))
    desert_cache = {}
    for index, frame in enumerate(desert_frames):
        image = frame_image(frame, desert_cache)
        desert_atlas.paste(bake_ambient(image) if index < unlit_start else image, desert_rects[index])
    desert_atlas.save(desert_png)
    pack_texture(desert_png, tex3ds, ROMFS_DIR / "desert_weapon_fx.t3x", "rgba5551")
    light_frames["FX_DESERT_FIRST_FRAME"] = len(frames)
    light_frames["FX_DESERT_ATLAS_WIDTH"] = desert_width
    light_frames["FX_DESERT_ATLAS_HEIGHT"] = desert_height
    for index, frame in enumerate(desert_frames):
        frame["x"], frame["y"] = desert_rects[index]
    for anim in desert_anims:
        anim["start"] += len(frames)
    frames.extend(desert_frames)
    animations.extend(desert_anims)

    train_frames, train_anims = build_animation_list(TRAIN_SOURCES)
    append_weapon_trail(train_frames, train_anims, "trainTrail", TRAIN_SOURCES[0]["scene"],
                        "AnimatedSprite2D/GPUParticles2D")
    train_size = 256
    train_atlas = BossAtlas(train_size, train_size)
    train_image_cache = {}
    train_slots = []
    for anim in train_anims:
        for index in range(anim["start"], anim["start"] + anim["count"]):
            image = frame_image(train_frames[index], train_image_cache)
            # The full Buster beam has its own lighting in Godot.
            if not anim["name"].startswith(("chargeBeam", "train")):
                image = bake_ambient(image)
            train_slots.append(train_atlas.add(image))
    beam_exts, _, beam_nodes = godot.parse(RESOURCES / "scenes/FX/Shots/charge_shot_lvl3.tscn")
    tail_texture = godot.res_path(beam_nodes["BlastBeam2"].props["texture"], beam_exts)
    with Image.open(resolve_texture(tail_texture)) as tail:
        train_slots.append(train_atlas.add(tail.convert("RGBA")))
        light_frames["FX_CHARGE_BEAM_TAIL_FRAME"] = len(frames) + len(train_frames)
        train_frames.append({"w": tail.width, "h": tail.height, "duration": 1})
    train_atlas.layout(bounds=(train_size, train_size))
    train_png = BUILD_DIR / "train_weapon_fx.png"
    train_atlas.image.save(train_png)
    pack_texture(train_png, tex3ds, ROMFS_DIR / "train_weapon_fx.t3x", "rgba5551")
    light_frames["FX_TRAIN_FIRST_FRAME"] = len(frames)
    light_frames["FX_TRAIN_ATLAS_SIZE"] = train_size
    for index, frame in enumerate(train_frames):
        frame["x"], frame["y"], _, _ = train_atlas.rects[train_slots[index]]
    for anim in train_anims:
        anim["start"] += len(frames)
    frames.extend(train_frames)
    animations.extend(train_anims)

    air_frames, air_anims = build_animation_list(AIR_SOURCES)
    bake_air_shot_colors(air_frames, air_anims)
    light_frames["FX_AIR_FIRST_FRAME"] = len(frames)
    light_frames["FX_AIR_ATLAS_SIZE"] = air_size = 512
    # PunchParticles in player.tscn uses five horizontal frames and a 3x time scale.
    particle_start = len(air_frames)
    with Image.open(RESOURCES / "assets/sprites/FX/punchParticles.png") as src:
        particle_sheet = src.convert("RGBA")
    particle_count = 5
    width = particle_sheet.width // particle_count
    for i in range(particle_count):
        frame = particle_sheet.crop((i * width, 0, (i + 1) * width, particle_sheet.height))
        air_frames.append({"image": frame, "w": frame.width, "h": frame.height, "duration": 18})
    air_anims.append({"name": "punchParticle", "start": particle_start, "count": particle_count,
                      "loop": 0, "speed": 1000.0 / 18.0})
    air_rects = pack_frames(air_frames, air_size - 1)
    assert air_rects is not None, "Air FX must fit in the 512x512 atlas"
    for index, frame in enumerate(air_frames):
        x, y = air_rects[index]
        assert 0 <= x < x + frame["w"] < air_size and 0 <= y < y + frame["h"] < air_size
        frame["x"], frame["y"] = x, y
    air_png = BUILD_DIR / "air_weapon_fx.png"
    build_atlas(air_frames, air_rects, air_size).save(air_png)
    pack_texture(air_png, tex3ds, ROMFS_DIR / "air_weapon_fx.t3x", "rgba5551")
    for anim in air_anims:
        anim["start"] += len(frames)
    frames.extend(air_frames)
    animations.extend(air_anims)

    water_sources = (*WATER_SOURCES, {
        "scene": "scenes/FX/air_dash.tscn",
        "animations": (("default", "airDash"),),
    })
    water_frames, water_anims = build_animation_list(water_sources)
    light_frames["FX_WATER_FIRST_FRAME"] = len(frames)
    water_width, water_height = 512, 256
    places = pack_frames(water_frames, water_width - 1, water_height - 1)
    assert places is not None, "Water shots must fit in the 512x256 atlas"
    light_frames["FX_WATER_ATLAS_WIDTH"] = water_width
    light_frames["FX_WATER_ATLAS_HEIGHT"] = water_height
    water_atlas = Image.new("RGBA", (water_width, water_height))
    water_images = {}
    for index, frame in enumerate(water_frames):
        x, y = places[index]
        assert x + frame["w"] < water_width and y + frame["h"] < water_height
        frame["x"], frame["y"] = x, y
        water_atlas.paste(frame_image(frame, water_images), (x, y))
    water_png = BUILD_DIR / "water_weapon_fx.png"
    water_atlas.save(water_png)
    pack_texture(water_png, tex3ds, ROMFS_DIR / "water_weapon_fx.t3x", "rgba5551")
    for anim in water_anims:
        anim["start"] += len(frames)
    frames.extend(water_frames)
    animations.extend(water_anims)

    space_frames, space_anims = build_animation_list(SPACE_SOURCES)
    ring_start = len(space_frames)
    with Image.open(RESOURCES / "assets/sprites/Player/ChargedShots/chargedSpaceShot2.png") as src:
        ring_img = src.convert("RGBA")
    space_frames.append({"image": ring_img, "w": ring_img.width, "h": ring_img.height, "duration": 1000})
    space_anims.append({"name": "spaceShieldRing", "start": ring_start, "count": 1, "loop": 0, "speed": 1.0})
    light_frames["FX_SPACE_FIRST_FRAME"] = len(frames)
    space_width, space_height = 512, 128
    space_places = pack_frames(space_frames, space_width - 1, space_height - 1)
    assert space_places is not None, "Space shots must fit in the 512x128 atlas"
    light_frames["FX_SPACE_ATLAS_WIDTH"] = space_width
    light_frames["FX_SPACE_ATLAS_HEIGHT"] = space_height
    space_atlas = Image.new("RGBA", (space_width, space_height))
    space_images = {}
    for index, frame in enumerate(space_frames):
        x, y = space_places[index]
        assert x + frame["w"] < space_width and y + frame["h"] < space_height
        frame["x"], frame["y"] = x, y
        space_atlas.paste(frame_image(frame, space_images), (x, y))
    space_png = BUILD_DIR / "space_weapon_fx.png"
    space_atlas.save(space_png)
    pack_texture(space_png, tex3ds, ROMFS_DIR / "space_weapon_fx.t3x", "rgba5551")
    for anim in space_anims:
        anim["start"] += len(frames)
    frames.extend(space_frames)
    animations.extend(space_anims)

    hadouken_frames, hadouken_anims = build_animation_list(HADOUKEN_SOURCES)
    light_frames["FX_HADOUKEN_FIRST_FRAME"] = len(frames)
    hadouken_width, hadouken_height = 256, 128
    hadouken_places = pack_frames(hadouken_frames, hadouken_width - 1, hadouken_height - 1)
    assert hadouken_places is not None, "Hadouken shots must fit in the 256x128 atlas"
    light_frames["FX_HADOUKEN_ATLAS_WIDTH"] = hadouken_width
    light_frames["FX_HADOUKEN_ATLAS_HEIGHT"] = hadouken_height
    hadouken_atlas = Image.new("RGBA", (hadouken_width, hadouken_height))
    hadouken_images = {}
    for index, frame in enumerate(hadouken_frames):
        x, y = hadouken_places[index]
        assert x + frame["w"] < hadouken_width and y + frame["h"] < hadouken_height
        frame["x"], frame["y"] = x, y
        hadouken_atlas.paste(bake_ambient(frame_image(frame, hadouken_images)), (x, y))
    hadouken_png = BUILD_DIR / "hadouken_fx.png"
    hadouken_atlas.save(hadouken_png)
    pack_texture(hadouken_png, tex3ds, ROMFS_DIR / "hadouken_fx.t3x", "rgba5551")
    for anim in hadouken_anims:
        anim["start"] += len(frames)
    frames.extend(hadouken_frames)
    animations.extend(hadouken_anims)

    underwater_frames, underwater_anims = build_animation_list(UNDERWATER_FIRE_SOURCES)
    underwater_size = 256
    underwater_rects = pack_frames(underwater_frames, underwater_size - 1)
    assert underwater_rects is not None, "Underwater fire FX must fit in the 256x256 atlas"
    underwater_png = BUILD_DIR / "underwater_fire_fx.png"
    build_atlas(underwater_frames, underwater_rects, underwater_size).save(underwater_png)
    pack_texture(underwater_png, tex3ds, ROMFS_DIR / "underwater_fire_fx.t3x", "rgba5551")
    light_frames["FX_UNDERWATER_FIRE_FIRST_FRAME"] = len(frames)
    light_frames["FX_UNDERWATER_FIRE_ATLAS_SIZE"] = underwater_size
    for index, frame in enumerate(underwater_frames):
        frame["x"], frame["y"] = underwater_rects[index]
    for anim in underwater_anims:
        anim["start"] += len(frames)
    frames.extend(underwater_frames)
    animations.extend(underwater_anims)
    write_header(frames, animations, size, light_frames)
    (HEADER.parent / "desert_cone_data.h").write_text(desert_cone, encoding="ascii")
    (HEADER.parent / "desert_burst_data.h").write_text(desert_burst, encoding="ascii")
    (HEADER.parent / "weapon_world_light_data.h").write_text(weapon_world_light_data(), encoding="ascii")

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
