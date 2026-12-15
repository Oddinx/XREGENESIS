#!/usr/bin/env python3
"""Extract player sprite sheets + animation frame data for the 3DS port.

Source of truth
---------------
``Regenesisresources/.godot/imported/MMX Character Sprites*.aseprite-<hash>.tscn``

Every one of those Godot scenes contains:

* one ``ext_resource`` (type ``Texture2D``) pointing at the *original* PNG
  sprite sheet (``res://assets/sprites/Player/...``),
* one ``AtlasTexture`` sub-resource per sprite frame -- its ``region`` rect is
  the frame rectangle inside the sheet,
* one ``SpriteFrames`` sub-resource holding the animations, each with a
  ``name``, ``speed``, ``loop`` flag and a list of frames
  (``duration`` + reference to an ``AtlasTexture``).

Outputs (into ``3ds_port/assets_raw/player/``)
----------------------------------------------
* ``<slug>.png``  -- the clean sprite sheet (copied verbatim from the source
  PNG, so it stays pixel-perfect and lossless),
* ``<slug>.json`` -- animation names, nominal FPS, loop flags and frame
  rectangles ``x, y, w, h`` + per-frame ``duration``.

Notes
-----
* Nothing inside ``Regenesisresources/`` is ever written to.  Only reads.
* Some scenes exist only in Godot's *binary* form (``*.scn``); those are
  converted to text with the ``gdre_tools`` binary that ships in the repo
  root (``gdre_tools.exe --headless --bin-to-txt``) into a cache folder next
  to this script.  The original ``.scn`` file is copied to a temp dir first,
  so the read-only resource tree stays untouched.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

try:
    from PIL import Image
except ImportError:  # Pillow is optional, only used for reporting.
    Image = None  # type: ignore

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parents[1]
DEFAULT_IMPORTED = REPO_ROOT / "Regenesisresources" / ".godot" / "imported"
DEFAULT_OUT = REPO_ROOT / "3ds_port" / "assets_raw" / "player"
CACHE_DIR = SCRIPT_DIR / ".cache" / "tscn"

# "MMX Character Sprites Boots.aseprite-<md5>.tscn" -> base name + extension.
SCENE_RE = re.compile(r"^(?P<base>.+)\.aseprite-[0-9a-f]{32}\.(?P<ext>tscn|scn)$")

SECTION_KINDS = {
    "gd_scene",
    "gd_resource",
    "ext_resource",
    "sub_resource",
    "node",
    "connection",
    "editable",
}
SECTION_RE = re.compile(r"^\[(?P<kind>[a-z_]+)\b.*\]\s*$")
ID_RE = re.compile(r'\bid="([^"]+)"')
PATH_RE = re.compile(r'\bpath="([^"]+)"')
REGION_RE = re.compile(
    r"\bregion\s*=\s*Rect2\(\s*(-?[\d.]+)\s*,\s*(-?[\d.]+)\s*,"
    r"\s*(-?[\d.]+)\s*,\s*(-?[\d.]+)\s*\)"
)


def slugify(name: str) -> str:
    slug = re.sub(r"[^0-9A-Za-z]+", "_", name.strip()).strip("_").lower()
    return slug or "sprite"


def log(msg: str) -> None:
    print(msg, flush=True)


# --------------------------------------------------------------------------
# Discovery
# --------------------------------------------------------------------------
def discover_scenes(imported_dir: Path) -> dict[str, dict[str, Path]]:
    """Group the imported character scenes by their base name."""
    scenes: dict[str, dict[str, Path]] = {}
    if not imported_dir.is_dir():
        return scenes
    for path in sorted(imported_dir.iterdir()):
        match = SCENE_RE.match(path.name)
        if not match:
            continue
        base = match.group("base")
        scenes.setdefault(base, {})[match.group("ext")] = path
    return scenes


def find_gdre() -> Path | None:
    """Locate the gdre_tools binary used to decode binary Godot scenes."""
    env = os.environ.get("GDRE_TOOLS")
    candidates = []
    if env:
        candidates.append(Path(env))
    candidates.append(REPO_ROOT / "gdre_tools.exe")
    candidates.append(REPO_ROOT / "gdre_tools")
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    found = shutil.which("gdre_tools") or shutil.which("gdre_tools.exe")
    return Path(found) if found else None


def convert_binary_scene(scn_path: Path, base: str) -> Path | None:
    """Convert a binary ``.scn`` scene to text (cached) using gdre_tools."""
    slug = slugify(base)
    cached = CACHE_DIR / f"{slug}.tscn"
    if cached.is_file() and cached.stat().st_size > 0:
        return cached

    gdre = find_gdre()
    if gdre is None:
        log(f"  ! no gdre_tools binary found, cannot decode {scn_path.name}")
        return None

    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="mmx_scn_") as tmp_dir:
        tmp = Path(tmp_dir)
        work = tmp / f"{slug}.scn"
        shutil.copy2(scn_path, work)
        cmd = [
            str(gdre),
            "--headless",
            f"--bin-to-txt={work}",
            f"--output={tmp}",
        ]
        try:
            subprocess.run(
                cmd,
                cwd=str(tmp),
                capture_output=True,
                text=True,
                timeout=300,
                check=False,
            )
        except Exception as exc:  # noqa: BLE001 - report and skip this scene
            log(f"  ! gdre_tools failed for {base}: {exc}")
            return None

        produced = None
        for candidate in sorted(tmp.iterdir()):
            if not candidate.is_file():
                continue
            try:
                head = candidate.read_text(encoding="utf-8", errors="ignore")[:16]
            except OSError:
                continue
            if head.lstrip().startswith("[gd_"):
                produced = candidate
                break
        if produced is None:
            log(f"  ! gdre_tools produced no text scene for {base}")
            return None
        shutil.copy2(produced, cached)
    return cached


# --------------------------------------------------------------------------
# Godot text-resource parsing
# --------------------------------------------------------------------------
def split_sections(text: str) -> list[dict]:
    sections: list[dict] = []
    current: dict | None = None
    for line in text.splitlines():
        match = SECTION_RE.match(line)
        if match and match.group("kind") in SECTION_KINDS:
            current = {
                "kind": match.group("kind"),
                "header": line,
                "lines": [],
            }
            sections.append(current)
        elif current is not None:
            current["lines"].append(line)
    return sections


def godot_literal_to_json(value: str):
    """Turn a Godot text-resource literal into JSON-compatible data."""
    text = re.sub(r"&\s*\"", '"', value)
    text = re.sub(r'\b(SubResource|ExtResource)\(\s*"([^"]*)"\s*\)', r'"\2"', text)
    text = re.sub(r",(\s*[}\]])", r"\1", text)
    return json.loads(text)


def extract_balanced(text: str, start: int) -> str | None:
    """Return the balanced ``[...]`` / ``{...}`` literal starting at ``start``."""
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


def parse_sprite_frames_section(section: dict):
    """Return the decoded ``animations`` array of a SpriteFrames section."""
    lines = section["lines"]
    start = None
    for index, line in enumerate(lines):
        stripped = line.strip()
        if stripped.startswith("animations") and "=" in stripped:
            start = index
            break
    if start is None:
        return None
    body = "\n".join(lines[start:])
    equals = body.find("=")
    if equals < 0:
        return None
    bracket = body.find("[", equals)
    if bracket < 0:
        return None
    raw = extract_balanced(body, bracket)
    if raw is None:
        log("  ! could not find the end of the animations array")
        return None
    try:
        animations = godot_literal_to_json(raw)
    except json.JSONDecodeError as exc:
        log(f"  ! failed to decode animations block: {exc}")
        return None
    return animations if isinstance(animations, list) else None


def parse_scene(path: Path) -> dict:
    """Parse one character scene into a normalised description."""
    text = path.read_text(encoding="utf-8", errors="ignore")
    sections = split_sections(text)

    texture_path: str | None = None
    ext_ids: dict[str, str] = {}
    atlas: dict[str, tuple[int, int, int, int]] = {}
    animations = None
    sprite_frames_id = None

    for section in sections:
        kind = section["kind"]
        header = section["header"]
        if kind == "ext_resource":
            if 'type="Texture2D"' not in header and "CompressedTexture2D" not in header:
                continue
            path_match = PATH_RE.search(header)
            if path_match and path_match.group(1).lower().endswith(".png"):
                if texture_path is None:
                    texture_path = path_match.group(1)
                    id_match = ID_RE.search(header)
                    if id_match:
                        ext_ids[id_match.group(1)] = texture_path
        elif kind == "sub_resource":
            if 'type="AtlasTexture"' in header:
                id_match = ID_RE.search(header)
                region_match = None
                for line in section["lines"]:
                    region_match = REGION_RE.search(line)
                    if region_match:
                        break
                if id_match and region_match:
                    values = [int(float(v)) for v in region_match.groups()]
                    atlas[id_match.group(1)] = tuple(values)  # type: ignore[assignment]
            elif 'type="SpriteFrames"' in header:
                id_match = ID_RE.search(header)
                if id_match:
                    sprite_frames_id = id_match.group(1)
                animations = parse_sprite_frames_section(section)
        elif kind == "node":
            # Prefer the SpriteFrames referenced by the AnimatedSprite2D node.
            for line in section["lines"]:
                if "sprite_frames" in line and "SubResource(" in line:
                    ref = re.search(r'SubResource\("([^"]+)"\)', line)
                    if ref:
                        sprite_frames_id = ref.group(1)

    return {
        "path": path,
        "texture_path": texture_path,
        "ext_ids": ext_ids,
        "atlas": atlas,
        "animations": animations or [],
        "sprite_frames_id": sprite_frames_id,
    }


# --------------------------------------------------------------------------
# Extraction
# --------------------------------------------------------------------------
def build_payload(base: str, scene: dict, sheet_size: tuple[int, int] | None) -> dict:
    sheet_w, sheet_h = sheet_size if sheet_size else (0, 0)
    animations = []
    for anim in scene["animations"]:
        if not isinstance(anim, dict):
            continue
        name = str(anim.get("name", "")).strip()
        loop = bool(int(anim.get("loop", 0) or 0))
        speed = float(anim.get("speed", 1.0) or 0.0)
        frames = []
        durations = []
        for frame in anim.get("frames", []) or []:
            if not isinstance(frame, dict):
                continue
            texture_ref = frame.get("texture")
            rect = scene["atlas"].get(texture_ref)
            if rect is None:
                if texture_ref in scene["ext_ids"]:
                    rect = (0, 0, sheet_w, sheet_h)
                else:
                    continue
            duration = float(frame.get("duration", 0.0) or 0.0)
            durations.append(duration)
            x, y, w, h = rect
            frames.append(
                {
                    "x": x,
                    "y": y,
                    "w": w,
                    "h": h,
                    "duration": round(duration, 6),
                }
            )
        mean_duration = (sum(durations) / len(durations)) if durations else 0.0
        fps = round(speed / mean_duration, 4) if mean_duration > 0 else 0.0
        animations.append(
            {
                "name": name,
                "loop": loop,
                "speed": speed,
                "fps": fps,
                "frame_count": len(frames),
                "frames": frames,
            }
        )

    payload = {
        "name": base,
        "sheet": f"{slugify(base)}.png",
        "sheet_size": [sheet_w, sheet_h],
        "animation_count": len(animations),
        "animations": animations,
    }
    return payload


def png_size(path: Path) -> tuple[int, int] | None:
    if Image is None:
        return None
    try:
        with Image.open(path) as image:
            return image.size
    except Exception:  # noqa: BLE001
        return None


def resolve_texture(texture_path: str | None) -> Path | None:
    """Map a ``res://...`` texture reference to a file on disk."""
    if not texture_path:
        return None
    relative = texture_path
    if relative.startswith("res://"):
        relative = relative[len("res://") :]
    candidate = REPO_ROOT / "Regenesisresources" / relative.replace("/", os.sep)
    return candidate if candidate.is_file() else None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--imported-dir",
        type=Path,
        default=DEFAULT_IMPORTED,
        help="Godot .godot/imported folder holding the character scenes.",
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=DEFAULT_OUT,
        help="Output folder for the extracted PNG/JSON pairs.",
    )
    args = parser.parse_args()

    imported_dir: Path = args.imported_dir
    out_dir: Path = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    scenes = discover_scenes(imported_dir)
    if not scenes:
        log(f"No character scenes found in {imported_dir}")
        return 1

    log(f"Found {len(scenes)} character scenes in {imported_dir}")
    log("")

    written_png: list[str] = []
    written_json: list[str] = []
    missing: list[str] = []
    total_frames = 0

    for base in sorted(scenes):
        entry = scenes[base]
        slug = slugify(base)

        text_path: Path | None = entry.get("tscn")
        origin = "tscn"
        if text_path is None and "scn" in entry:
            text_path = convert_binary_scene(entry["scn"], base)
            origin = "scn->text"
        if text_path is None:
            missing.append(f"{base} (no scene file)")
            log(f"[{base}] MISSING scene file")
            continue

        scene = parse_scene(text_path)
        texture = resolve_texture(scene["texture_path"])
        if texture is None:
            missing.append(f"{base} (texture {scene['texture_path']})")
            log(f"[{base}] MISSING source texture {scene['texture_path']}")
            continue

        sheet_dst = out_dir / f"{slug}.png"
        shutil.copy2(texture, sheet_dst)
        size = png_size(sheet_dst)
        if size is None:
            size = png_size(texture)
        payload = build_payload(base, scene, size)

        json_dst = out_dir / f"{slug}.json"
        with json_dst.open("w", encoding="utf-8", newline="\n") as handle:
            json.dump(payload, handle, indent=2)
            handle.write("\n")

        frames = sum(a["frame_count"] for a in payload["animations"])
        total_frames += frames
        written_png.append(sheet_dst.name)
        written_json.append(json_dst.name)
        size_text = f"{size[0]}x{size[1]}" if size else "unknown"
        log(
            f"[{base}] source={origin} sheet={sheet_dst.name} "
            f"size={size_text} "
            f"animations={payload['animation_count']} frames={frames}"
        )

    log("")
    log("=" * 68)
    log(f"PNG sheets written : {len(written_png)}")
    log(f"JSON files written : {len(written_json)}")
    log(f"Total frames       : {total_frames}")
    if missing:
        log(f"Missing ({len(missing)}):")
        for item in missing:
            log(f"  - {item}")
    else:
        log("Missing            : none")
    log("=" * 68)
    for name in written_png:
        log(f"  PNG  {out_dir / name}")
    for name in written_json:
        log(f"  JSON {out_dir / name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
