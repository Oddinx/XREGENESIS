#!/usr/bin/env python3
"""Prepare the Nintendo 3DS assets of the Intro Stage (the highway).

The stage of the original game lives in the extracted Godot project:

``Regenesisresources/scenes/Levels/intro_level.tscn``
    The scene of the stage.  It carries five ``TileMapLayer`` nodes, every one
    of them a packed array of cells.  A cell holds the coordinates of the tile
    in the map, the source of the tileset it comes from, the place of the tile
    inside the atlas of that source and the transform of the tile.

``Regenesisresources/resources/Tilesets/intro_level_tileset.tres``
    The tileset of the stage.  It holds three atlases and, for some of their
    tiles, the polygon that gives the tile its collision.

This script turns that pair into the artefacts the 3DS build needs:

``romfs/stage_tiles.t3x``
    Only the tiles the stage really uses are baked into this texture: every
    tile of every layer is copied out of its atlas, turned the way the scene
    turns it and pasted into a single power of two canvas.  The canvas is
    packed into a RGBA5551 texture with ``tex3ds``, so the texture takes half
    the memory of a RGBA8888 one.

``romfs/intro_stage.bin``
    The map itself: the size of the map in tiles, the place of the player at
    the start, one grid of tile numbers per layer and one grid of collision
    numbers.  Nothing is allocated while the game runs: the grids are read
    into the buffers of ``stage.cpp`` at start up.

The collision of a tile is a picture of sixteen by sixteen pixels: every
pixel that lies inside the polygon of the tile, or on its edge, is solid.
The picture is kept as a mask of sixteen columns, one bit for every row, so
a shape takes thirty two bytes.  The shapes that are the same are kept only
once, and the grid of the collision holds the number of the shape of every
cell of the map.  The table of the shapes follows the grids at the end of
the file.
"""
from __future__ import annotations

import argparse
import base64
import math
import os
import random
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

try:
    from PIL import Image
except ImportError:  # pragma: no cover - Pillow is required for the build
    Image = None

ROOT = Path(__file__).resolve().parent.parent
PROJECT = ROOT.parent
RESOURCES = PROJECT / "Regenesisresources"

SCENE_PATH = RESOURCES / "scenes" / "Levels" / "intro_level.tscn"
TILESET_PATH = RESOURCES / "resources" / "Tilesets" / "intro_level_tileset.tres"

ROMFS_DIR = ROOT / "romfs"
BUILD_DIR = ROOT / "build"
CACHE_DIR = ROOT / "tools" / ".cache"

STAGE_NAME = "intro_stage"
STAGE_BIN = ROMFS_DIR / f"{STAGE_NAME}.bin"
ATLAS_NAME = "stage_tiles"
ATLAS_PNG = BUILD_DIR / f"{ATLAS_NAME}.png"
ATLAS_T3X = ROMFS_DIR / f"{ATLAS_NAME}.t3x"
TILE_ANIMATIONS_H = ROOT / "generated/intro_tile_animations.h"

# The size of a tile of the stage in pixels.  The tileset of the stage does
# not name a size, so the default of Godot is used: sixteen by sixteen.
TILE_SIZE = 16

# The transform bits of a cell.  Godot hides them in the number of the
# alternative tile of the cell.
TRANSFORM_FLIP_H = 1 << 12
TRANSFORM_FLIP_V = 1 << 13
TRANSFORM_TRANSPOSE = 1 << 14
ALTERNATIVE_MASK = TRANSFORM_FLIP_H - 1

# The layers of the stage, from the back to the front.  The name is the name
# of the node in the scene, the colour is the shade the layer is drawn in.
#
# The layer "Mid" is the only one with collision: the scene turns the
# collision off on every other layer.
STAGE_LAYERS = (
    ("Back3", 0x8A, 0x8A, 0x8A),   # the far background, darkened in the scene
    ("Back", 0xFF, 0xFF, 0xFF),    # the background
    ("Mid", 0xFF, 0xFF, 0xFF),     # the ground, the layer with the collision
    ("Front", 0xFF, 0xFF, 0xFF),   # the railing in front of X
)

# TileSet atlas coordinates (source, x, y) for ambient stage art.
FOLIAGE_TILES = {(1, 20, 23), (1, 20, 24), (1, 24, 24), (3, 0, 6)}
VENT_TILE = (1, 6, 25)
RAIL_LIGHT_TILES = {(1, 20, 2), (1, 20, 0)}
X_INDICATOR_TILE = (1, 7, 7)
AMBIENT_TILES = FOLIAGE_TILES | RAIL_LIGHT_TILES | {VENT_TILE, X_INDICATOR_TILE}

# Highway artwork in TilesetIntroLevel.png, in tile coordinates with exclusive ends.
HIGHWAY_ATLAS_REGIONS = (
    (6, 0, 16, 5),   # deck and broken edges
    (16, 1, 20, 5),  # animated supports
    (9, 5, 11, 7), (13, 5, 15, 7),  # lower ends of the supports
    (3, 5, 6, 10),   # broken deck corner
    (10, 7, 16, 12), (16, 7, 19, 11), (8, 8, 10, 13),  # ramps
    (10, 13, 13, 14), (11, 14, 13, 15),
    (9, 16, 16, 22), (16, 15, 20, 21),  # lower roadway and ramp
)

# The place of X when the stage starts.  The scene puts the player node at
# (-76, 3), but the node is not the middle of X: the collision of the player
# sits nineteen pixels to the right of the node, so the middle of the body of
# X is at (-57, 3).
SPAWN_X = -57
SPAWN_Y = 3

# The number of the bytes of the head of the stage file.
HEADER_SIZE = 48

# The number of the bytes of one entry of the table of the layers.
LAYER_ENTRY_SIZE = 16

# The flags of a layer.
LAYER_HAS_PICTURE = 1 << 0
LAYER_HAS_COLLISION = 1 << 1

# The number of the bytes of one shape of the collision: sixteen columns of
# sixteen rows, one bit for every row of a column.
SHAPE_SIZE = TILE_SIZE * 2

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
# The scene
# --------------------------------------------------------------------------
def read_scene_layers(path: Path) -> dict[str, list[tuple[int, int, int, int, int, int]]]:
    """Return the cells of every tile map layer of the scene.

    A cell of a tile map layer is twelve bytes: the place of the cell in the
    map, the source of the tileset, the place of the tile inside the atlas of
    that source and the number of the alternative tile, which also holds the
    transform of the tile.  The array carries two bytes of head before the
    first cell.
    """
    text = path.read_text(encoding="utf-8")

    layers: dict[str, list[tuple[int, int, int, int, int, int]]] = {}
    pattern = re.compile(r'\[node name="([^"]+)" type="TileMapLayer"')
    for match in pattern.finditer(text):
        name = match.group(1)
        end = text.find("\n[", match.end())
        block = text[match.end(): end if end > 0 else len(text)]
        found = re.search(r'tile_map_data = PackedByteArray\("([^"]*)"\)', block)
        if not found:
            continue

        raw = base64.b64decode(found.group(1))
        body = raw[2:]
        if len(body) % 12:
            raise SystemExit(f"the layer {name} does not hold whole cells.")

        cells = []
        for offset in range(0, len(body), 12):
            cells.append(struct.unpack("<hhhhhh", body[offset:offset + 12]))
        layers[name] = cells
    return layers


def scene_player_position(path: Path) -> tuple[int, int]:
    """Return the place of the middle of the body of X in the scene."""
    text = path.read_text(encoding="utf-8")
    match = re.search(
        r'\[node name="Player" parent="\."[^\]]*instance=[^\]]*\]\s*\nposition = Vector2\(([-\d.]+), ([-\d.]+)\)',
        text,
    )
    if not match:
        return (SPAWN_X, SPAWN_Y)

    # The node of the player is not the middle of his body: the shape of the
    # collision of the player sits nineteen pixels to the right of the node.
    body = int(float(match.group(1))) + 19
    feet = int(float(match.group(2)))
    return (body, feet)


# --------------------------------------------------------------------------
# The tileset
# --------------------------------------------------------------------------
class Tileset:
    """The tileset of the stage: the atlases and the collision polygons."""

    def __init__(self, path: Path):
        text = path.read_text(encoding="utf-8")

        # The textures of the atlases, in the order of the ext resources.
        self.textures: list[Path] = []
        for match in re.finditer(
            r'\[ext_resource type="Texture2D"[^\]]*?path="([^"]+)"[^\]]*?id="(\d+)"\]',
            text,
        ):
            self.textures.append(RESOURCES / match.group(1).replace("res://", ""))

        # The atlas sources, in the order they appear in the file.  Godot
        # numbers them from one.
        self.sources: list[int] = []
        for match in re.finditer(
            r'\[sub_resource type="TileSetAtlasSource" id="([^"]+)"\]', text
        ):
            self.sources.append(len(self.sources) + 1)

        # The collision polygons.  They belong to a tile of an atlas and are
        # given in the coordinates of the tile, with the middle of the tile
        # as the point of origin.
        self.polygons: dict[tuple[int, int, int], list[list[tuple[float, float]]]] = {}
        self.animation_properties: dict[tuple[int, int, int], dict[str, str]] = {}
        source = 0
        for line in text.splitlines():
            header = re.match(r'\[sub_resource type="TileSetAtlasSource" id="([^"]+)"\]', line)
            if header:
                source += 1
                continue
            if line.startswith("["):
                source = 0
                continue
            if not source:
                continue
            animation = re.fullmatch(r"(\d+):(\d+)/animation_([\w/]+) = (.+)", line)
            if animation:
                key = (source, int(animation[1]), int(animation[2]))
                if key in AMBIENT_TILES:
                    self.animation_properties.setdefault(key, {})[animation[3]] = animation[4]
                continue
            found = re.match(
                r"(\d+):(\d+)/(\d+)/physics_layer_0/polygon_(\d+)/points = "
                r"PackedVector2Array\(([^)]*)\)\s*$",
                line,
            )
            if not found:
                continue
            atlas_x, atlas_y, alternative = (int(found.group(i)) for i in (1, 2, 3))
            numbers = [float(v) for v in found.group(5).split(",")]
            points = list(zip(numbers[0::2], numbers[1::2]))
            key = (source, atlas_x, atlas_y)
            self.polygons.setdefault(key, [])
            if alternative == 0:
                self.polygons[key].append(points)

    def texture_of(self, source: int) -> Path:
        """Return the file of the atlas of a source."""
        index = source - 1
        if index < 0 or index >= len(self.textures):
            raise SystemExit(f"the tileset has no atlas for the source {source}.")
        return self.textures[index]


# --------------------------------------------------------------------------
# The transform of a tile
# --------------------------------------------------------------------------
def turn_points(points, alternative: int):
    """Turn the points of a polygon the way the cell turns the tile.

    Godot turns the tile over its diagonal when the cell carries the
    transpose bit, and mirrors it when the cell carries one of the two flip
    bits.  The order is the one of the renderer: the tile is transposed
    first and mirrored afterwards.
    """
    out = list(points)
    if alternative & TRANSFORM_TRANSPOSE:
        out = [(y, x) for (x, y) in out]
    if alternative & TRANSFORM_FLIP_H:
        out = [(-x, y) for (x, y) in out]
    if alternative & TRANSFORM_FLIP_V:
        out = [(x, -y) for (x, y) in out]
    return out


def turn_image(image, alternative: int):
    """Turn a tile of the atlas the way the cell turns the tile.

    The pixels of the tile are turned the same way as the points of its
    polygon, so the picture of the tile and its collision always agree.
    """
    out = image
    if alternative & TRANSFORM_TRANSPOSE:
        out = out.transpose(Image.Transpose.TRANSPOSE)
    if alternative & TRANSFORM_FLIP_H:
        out = out.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    if alternative & TRANSFORM_FLIP_V:
        out = out.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
    return out


# --------------------------------------------------------------------------
# The collision of a tile
# --------------------------------------------------------------------------
def point_in_polygon(x, y, points):
    """Does the point (x, y) lie inside the polygon, or on its edge?

    The point that lies exactly on an edge belongs to the polygon: the
    ground of the stage has to be solid there, or the ramps would let the
    player through.
    """
    inside = False
    count = len(points)

    for i in range(count):
        x0, y0 = points[i]
        x1, y1 = points[(i + 1) % count]
        dx = x1 - x0
        dy = y1 - y0
        length = dx * dx + dy * dy

        # The point lies on the edge that runs from (x0, y0) to (x1, y1).
        if length > 0.0:
            t = ((x - x0) * dx + (y - y0) * dy) / length
            if 0.0 <= t <= 1.0:
                qx = x0 + t * dx
                qy = y0 + t * dy
                if abs(qx - x) <= 1e-6 and abs(qy - y) <= 1e-6:
                    return True

        # The point is on the left of the edge: the ray that goes to the
        # right of the point crosses the edge.
        if (y0 > y) != (y1 > y):
            crossing = x0 + (y - y0) * dx / dy
            if x < crossing:
                inside = not inside

    return inside


def rasterize_shape(points):
    """Return the mask of the solid pixels of a tile.

    The mask holds one column for every column of the tile, and one bit for
    every row of the column: the bit of a row is set when the middle of the
    pixel lies inside the polygon of the tile, or on its edge.  The middle
    of the pixel sits at (lx - 7.5, ly - 7.5) in the coordinates of the
    tile, whose point of origin is the middle of the tile.
    """
    columns = [0] * TILE_SIZE

    for lx in range(TILE_SIZE):
        x = lx - TILE_SIZE / 2.0 + 0.5
        for ly in range(TILE_SIZE):
            y = ly - TILE_SIZE / 2.0 + 0.5
            if point_in_polygon(x, y, points):
                columns[lx] |= 1 << ly

    return columns


# --------------------------------------------------------------------------
# The atlas
# --------------------------------------------------------------------------
def build_atlas(cells_by_layer, tileset: Tileset, *, ticks_per_frame=1):
    """Bake the stage atlas, cell indices and ambient animation tables."""
    images: dict[int, Image.Image] = {}
    atlases: dict[int, Image.Image] = {}

    def atlas_of(source: int) -> Image.Image:
        if source not in atlases:
            with Image.open(tileset.texture_of(source)) as picture:
                atlases[source] = picture.convert("RGBA")
        return atlases[source]

    numbers: dict[tuple[int, int, int, int], int] = {}
    pictures: list[Image.Image] = []

    def bake_tile(key):
        if key in numbers:
            return numbers[key]
        source, atlas_x, atlas_y, alternative = key
        picture = atlas_of(source)
        left = atlas_x * TILE_SIZE
        top = atlas_y * TILE_SIZE
        if left + TILE_SIZE > picture.width or top + TILE_SIZE > picture.height:
            raise SystemExit(f"the tile {atlas_x},{atlas_y} is outside atlas {source}.")
        tile = turn_image(picture.crop((left, top, left + TILE_SIZE, top + TILE_SIZE)),
                          alternative)
        digest = tile.tobytes()
        if digest not in images:
            images[digest] = len(pictures)
            pictures.append(tile)
        numbers[key] = images[digest]
        return numbers[key]

    for name, _r, _g, _b in STAGE_LAYERS:
        for cell in cells_by_layer[name]:
            bake_tile(cell[2:])

    # Each playback slot gets its own UV rectangle, so static tiles that
    # share frame-zero artwork keep using the original rectangle.
    animated_cells = {}
    slots = {}
    clips = {}
    frames = []
    animations = []
    phase_rng = random.Random(0)
    for name, *_ in STAGE_LAYERS:
        for x, y, source, atlas_x, atlas_y, alternative in cells_by_layer[name]:
            key = (source, atlas_x, atlas_y, alternative)
            if key[:3] not in AMBIENT_TILES:
                continue
            props = tileset.animation_properties[key[:3]]
            if key not in clips:
                count = sum(field.startswith("frame_") for field in props)
                # A tile can set animation_columns while retaining its single default frame.
                # Keep its static UV so playback cannot continue into the next clip.
                if count < 2:
                    continue
                # Godot's default of zero columns puts every frame on one row.
                columns = int(props.get("columns", 0)) or count
                speed = float(props.get("speed", 1.0))
                first = len(frames)
                for frame in range(count):
                    index = bake_tile((source, atlas_x + frame % columns,
                                       atlas_y + frame // columns, alternative))
                    seconds = float(props[f"frame_{frame}/duration"]) / speed
                    frames.append((index, max(1, round(60 * ticks_per_frame * seconds))))
                clips[key] = (first, count)
            first, count = clips[key]
            phase = 0
            if props.get("mode") == "1":
                total_ticks = sum(ticks for _, ticks in frames[first:first + count])
                phase = phase_rng.randrange(0, total_ticks, ticks_per_frame)
            slot_key = (key, phase)
            if slot_key not in slots:
                slot = len(pictures)
                pictures.append(pictures[numbers[key]])
                slots[slot_key] = slot
                animations.append((slot, first, count, phase))
            animated_cells[name, x, y] = slots[slot_key]

    count = len(pictures)
    columns = 32
    while columns * 32 < count:
        columns *= 2
    if columns > 64:
        raise SystemExit(
            f"the stage needs {count} tiles, which do not fit into the atlas."
        )
    rows = 1
    while rows * columns < count:
        rows *= 2

    canvas = Image.new("RGBA", (columns * TILE_SIZE, rows * TILE_SIZE), (0, 0, 0, 0))
    for number, tile in enumerate(pictures):
        left = (number % columns) * TILE_SIZE
        top = (number // columns) * TILE_SIZE
        canvas.paste(tile, (left, top))

    return canvas, pictures, numbers, animated_cells, frames, animations


# --------------------------------------------------------------------------
# The stage data
# --------------------------------------------------------------------------
def add_solid_rects(collision, shapes, shape_numbers, rects, width, origin_x, origin_y):
    """Merge world-space rectangles into the tile masks at pixel centers."""
    size = TILE_SIZE
    for left, top, right, bottom in rects:
        for ty in range(top // size, (bottom - 1) // size + 1):
            first_row = max(top - ty * size, 0)
            last_row = min(bottom - ty * size, size)
            bits = (1 << last_row) - (1 << first_row)
            for tx in range(left // size, (right - 1) // size + 1):
                offset = (ty - origin_y) * width + tx - origin_x
                mask = shapes[collision[offset]].copy()
                first_column = max(left - tx * size, 0)
                last_column = min(right - tx * size, size)
                for column in range(first_column, last_column):
                    mask[column] |= bits
                number = shape_numbers.setdefault(tuple(mask), len(shapes))
                if number == len(shapes):
                    shapes.append(mask)
                collision[offset] = number


def build_stage(cells_by_layer, tileset: Tileset, canvas, numbers, animated_cells, spawn, *,
                solid_rects=(), merge_collision_polygons=False, collision_cells=None):
    """Return the bytes of the stage file and a short report."""
    # The map reaches from the smallest to the biggest place of a cell of
    # every layer that is drawn.
    min_x = min(cell[0] for name, *_ in STAGE_LAYERS for cell in cells_by_layer[name])
    max_x = max(cell[0] for name, *_ in STAGE_LAYERS for cell in cells_by_layer[name])
    min_y = min(cell[1] for name, *_ in STAGE_LAYERS for cell in cells_by_layer[name])
    max_y = max(cell[1] for name, *_ in STAGE_LAYERS for cell in cells_by_layer[name])

    pixel_rects = [tuple(math.ceil(side - 0.5) for side in rect) for rect in solid_rects]
    pixel_rects = [rect for rect in pixel_rects if rect[0] < rect[2] and rect[1] < rect[3]]
    for left, top, right, bottom in pixel_rects:
        min_x = min(min_x, left // TILE_SIZE)
        min_y = min(min_y, top // TILE_SIZE)
        max_x = max(max_x, (right - 1) // TILE_SIZE)
        max_y = max(max_y, (bottom - 1) // TILE_SIZE)

    width = max_x - min_x + 1
    height = max_y - min_y + 1
    cells = width * height

    # The collision of the stage.  It is one byte for every cell of the map:
    # the number of the shape of the collision of the tile.  The shape 0 is
    # the empty shape, so a cell that carries no collision holds the 0.  Only
    # the layer "Mid" carries tile collision.
    shapes = [[0] * TILE_SIZE]
    shapeNumbers: dict[tuple[int, ...], int] = {}
    collision = [0] * cells

    for cell in cells_by_layer["Mid"] if collision_cells is None else collision_cells:
        points = tileset.polygons.get((cell[2], cell[3], cell[4]))
        if not points:
            continue
        mask = rasterize_shape(turn_points(points[0], cell[5]))
        if merge_collision_polygons:
            for polygon in points[1:]:
                extra = rasterize_shape(turn_points(polygon, cell[5]))
                mask = [a | b for a, b in zip(mask, extra)]
        if not any(mask):
            continue
        key = tuple(mask)
        number = shapeNumbers.get(key)
        if number is None:
            number = len(shapes)
            shapeNumbers[key] = number
            shapes.append(mask)
        x, y = cell[0], cell[1]
        collision[(y - min_y) * width + (x - min_x)] = number
    add_solid_rects(collision, shapes, shapeNumbers, pixel_rects, width, min_x, min_y)

    # The grids of the layers.
    grids = []
    for name, red, green, blue in STAGE_LAYERS:
        grid = [0xFFFF] * cells
        for cell in cells_by_layer[name]:
            x, y = cell[0], cell[1]
            key = (cell[2], cell[3], cell[4], cell[5])
            grid[(y - min_y) * width + (x - min_x)] = animated_cells.get((name, x, y), numbers[key])
        grids.append((name, red, green, blue, grid))

    columns = canvas.width // TILE_SIZE
    rows = canvas.height // TILE_SIZE

    # The head of the file.
    header = bytearray(HEADER_SIZE)
    struct.pack_into("<4sHHHHhhHHHHii", header, 0,
                     b"XSTG", 2, TILE_SIZE, width, height, min_x, min_y,
                     len(grids), columns, canvas.width, canvas.height,
                     spawn[0], spawn[1])

    # The table of the layers comes first, the grids follow it.
    table_offset = HEADER_SIZE
    body_offset = table_offset + len(grids) * LAYER_ENTRY_SIZE

    # The place of every grid inside the body is known before the body is
    # written, so the table of the layers can be filled in at once.
    body_length = 0
    picture_offsets = []
    for _name, _red, _green, _blue, _grid in grids:
        picture_offsets.append(body_offset + body_length)
        body_length += cells * 2

    # The grid of the collision comes after the grids of the pictures, and
    # the table of the shapes of the collision comes after the grid of the
    # collision: the number of the shapes, then the shapes themselves.
    collision_offset = body_offset + body_length
    shape_offset = collision_offset + cells
    file_size = shape_offset + 2 + len(shapes) * SHAPE_SIZE

    table = bytearray()
    body = bytearray()

    for index, (name, red, green, blue, _grid) in enumerate(grids):
        flags = LAYER_HAS_PICTURE
        if name == "Mid":
            # the layer that carries the collision of the stage
            flags |= LAYER_HAS_COLLISION
        table += struct.pack("<IIBBBBI", picture_offsets[index], cells,
                             red, green, blue, flags,
                             0xFFFFFFFF)

    for _name, _red, _green, _blue, grid in grids:
        body += struct.pack(f"<{cells}H", *grid)

    body += struct.pack(f"<{cells}B", *collision)

    # The table of the shapes of the collision: the number of the shapes and
    # then the shapes, every one of them sixteen columns of sixteen rows.
    body += struct.pack("<H", len(shapes))
    for mask in shapes:
        body += struct.pack(f"<{TILE_SIZE}H", *mask)

    struct.pack_into("<IIII", header, 32,
                     table_offset, collision_offset, file_size, shape_offset)

    data = bytes(header) + bytes(table) + bytes(body)

    report = {
        "width": width,
        "height": height,
        "min_x": min_x,
        "min_y": min_y,
        "columns": columns,
        "rows": rows,
        "atlas": (canvas.width, canvas.height),
        "layers": [(name, sum(1 for v in grid if v != 0xFFFF))
                   for name, _r, _g, _b, grid in grids],
        "solid": sum(1 for v in collision if v != 0),
        "shapes": len(shapes),
    }
    return data, report


def write_tile_animations(frames, animations):
    frame_rows = "\n".join(f"    {{ {tile}, {ticks} }}," for tile, ticks in frames)
    animation_rows = "\n".join(
        f"    {{ {slot}, {first}, {count}, {phase} }}," for slot, first, count, phase in animations)
    TILE_ANIMATIONS_H.parent.mkdir(parents=True, exist_ok=True)
    TILE_ANIMATIONS_H.write_text(f"""// Generated by tools/make_stage_assets.py.
#pragma once

struct StageTileFrame {{ int tile, ticks; }};
struct StageTileAnimation {{ int slot, first, count, phase; }};

constexpr StageTileFrame stageTileFrames[] = {{
{frame_rows}
}};
constexpr StageTileAnimation stageTileAnimations[] = {{
{animation_rows}
}};
""", encoding="utf-8")


# --------------------------------------------------------------------------
# The texture
# --------------------------------------------------------------------------
def pack_texture(png: Path, tex3ds: Path) -> None:
    """Convert the canvas into the texture the 3DS reads at run time."""
    ROMFS_DIR.mkdir(parents=True, exist_ok=True)
    command = [
        str(tex3ds),
        "-f",
        "rgba5551",
        "-o",
        str(ATLAS_T3X),
        str(png),
    ]
    print("+ " + " ".join(command))
    subprocess.run(command, check=True)


# --------------------------------------------------------------------------
# A preview, for the eye of the maker
# --------------------------------------------------------------------------
def write_preview(cells_by_layer, tileset, pictures, numbers, canvas,
                  report):
    """Draw the stage into a picture, so the result can be looked at."""
    if Image is None:
        return

    width = report["width"]
    height = report["height"]
    min_x = report["min_x"]
    min_y = report["min_y"]

    stage = Image.new("RGBA", (width * TILE_SIZE, height * TILE_SIZE), (0, 0, 0, 255))
    for name, red, green, blue in STAGE_LAYERS:
        layer = Image.new("RGBA", stage.size, (0, 0, 0, 0))
        for cell in cells_by_layer[name]:
            key = (cell[2], cell[3], cell[4], cell[5])
            number = numbers[key]
            tile = pictures[number]
            left = (cell[0] - min_x) * TILE_SIZE
            top = (cell[1] - min_y) * TILE_SIZE
            layer.paste(tile, (left, top), tile)
        if (red, green, blue) != (255, 255, 255):
            shade = Image.new("RGBA", stage.size, (red, green, blue, 255))
            layer = Image.composite(layer, shade, layer.split()[3])
        stage = Image.alpha_composite(stage, layer)

    CACHE_DIR.mkdir(parents=True, exist_ok=True)
    stage.save(CACHE_DIR / "intro_stage_preview.png")
    canvas.save(CACHE_DIR / "intro_stage_atlas.png")

    # A picture of the collision of the ground.
    solid = Image.new("RGBA", stage.size, (0, 0, 0, 0))
    for cell in cells_by_layer["Mid"]:
        points = tileset.polygons.get((cell[2], cell[3], cell[4]))
        if not points:
            continue
        mask = rasterize_shape(turn_points(points[0], cell[5]))
        left = (cell[0] - min_x) * TILE_SIZE
        top = (cell[1] - min_y) * TILE_SIZE
        for lx in range(TILE_SIZE):
            for ly in range(TILE_SIZE):
                if not (mask[lx] >> ly) & 1:
                    continue
                solid.paste((255, 80, 80, 255),
                            (left + lx, top + ly, left + lx + 1, top + ly + 1))
    solid.save(CACHE_DIR / "intro_stage_collision.png")

    # A small picture around the place where X starts.
    spawn_x = report["spawn"][0] - min_x * TILE_SIZE
    spawn_y = report["spawn"][1] - min_y * TILE_SIZE
    left = max(0, spawn_x - 8 * TILE_SIZE)
    top = max(0, spawn_y - 4 * TILE_SIZE)
    stage.crop((left, top, left + 16 * TILE_SIZE, top + 8 * TILE_SIZE)).save(
        CACHE_DIR / "preview_start.png")


# --------------------------------------------------------------------------
def grade_intro_terrain(canvas, pictures, numbers):
    from ambient_palette import INTRO_BRIDGE_GAMMA, bake_luminance_curve

    graded = bake_luminance_curve(canvas)
    columns = canvas.width // TILE_SIZE
    for (source, u, v, _), index in numbers.items():
        if source == 3:
            # TilesetIntroLevelOverpass already has a dark palette. Let the
            # Back layer's runtime ambient light supply its only attenuation.
            art = pictures[index]
        elif source == 1 and any(left <= u < right and top <= v < bottom
                                for left, top, right, bottom in HIGHWAY_ATLAS_REGIONS):
            art = bake_luminance_curve(pictures[index], gamma=INTRO_BRIDGE_GAMMA)
        else:
            continue
        x, y = (index % columns) * TILE_SIZE, (index // columns) * TILE_SIZE
        graded.paste(art, (x, y))
    return graded


def grade_rear_lamps(canvas, pictures, numbers, cells_by_layer):
    from ambient_palette import INTRO_BRIDGE_GAMMA, bake_luminance_curve

    # The dark heads distinguish the rear-facing lamps in the Godot tilemap.
    # Their stems reuse the same artwork as the lit lamps.
    front = {(0, 0): (22, 14), (1, 0): (23, 14), (-1, 1): (22, 16)}
    front.update({(dx, dy): (23 + dx, 15 + dy) for dx in range(2) for dy in range(1, 9)})
    back = {(0, 0): (24, 14)}
    back.update({(0, dy): (25, 16 + dy) for dy in range(1, 5)})
    columns = canvas.width // TILE_SIZE
    variants, overrides = {}, {}
    for layer, parts in (("Front", front), ("Back", back)):
        grid = {(x, y): tuple(key) for x, y, *key in cells_by_layer[layer]}
        head = (1, *parts[0, 0])
        for (x, y), tile in grid.items():
            if tile[:3] != head:
                continue
            for (dx, dy), art in parts.items():
                position = x + dx, y + dy
                part = grid.get(position)
                if part is None or part[:3] != (1, *art):
                    continue
                original = numbers[part]
                if original not in variants:
                    index = len(pictures)
                    left = (index % columns) * TILE_SIZE
                    top = (index // columns) * TILE_SIZE
                    assert top + TILE_SIZE <= canvas.height, "Intro lamp variants exceed the tile atlas"
                    source = pictures[original]
                    canvas.paste(bake_luminance_curve(source, gamma=INTRO_BRIDGE_GAMMA), (left, top))
                    variants[original] = index
                    pictures.append(source)
                overrides[(layer, *position)] = variants[original]
    return overrides


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--preview", action="store_true",
                        help="write the preview pictures into the cache")
    parser.add_argument("--no-texture", action="store_true",
                        help="skip the packing of the texture")
    args = parser.parse_args()

    if Image is None:
        raise SystemExit("Pillow is required to build the stage assets.")

    if not SCENE_PATH.is_file():
        raise SystemExit(f"{SCENE_PATH} is missing.")
    if not TILESET_PATH.is_file():
        raise SystemExit(f"{TILESET_PATH} is missing.")

    cells_by_layer = read_scene_layers(SCENE_PATH)
    for name, *_ in STAGE_LAYERS:
        if name not in cells_by_layer:
            raise SystemExit(f"the scene has no tile map layer named {name}.")

    tileset = Tileset(TILESET_PATH)

    spawn = scene_player_position(SCENE_PATH)

    canvas, pictures, numbers, animated_cells, frames, animations = build_atlas(cells_by_layer, tileset)
    from intro_bridge_lights import export_intro_bridge_lights
    from intro_room_lights import bake_room_tiles, write_room_tiles
    # Baked fixtures need the original albedo. Calibrate the ordinary atlas before appending those variants.
    canvas = grade_intro_terrain(canvas, pictures, numbers)
    room_bounds, room_tiles = bake_room_tiles(SCENE_PATH, RESOURCES, STAGE_LAYERS, cells_by_layer, TILE_SIZE,
                                              canvas, pictures, numbers, animated_cells, frames, animations)
    rear_lamps = grade_rear_lamps(canvas, pictures, numbers, cells_by_layer)
    data, report = build_stage(cells_by_layer, tileset, canvas, numbers, animated_cells | rear_lamps, spawn)
    report["spawn"] = spawn

    ROMFS_DIR.mkdir(parents=True, exist_ok=True)
    STAGE_BIN.write_bytes(data)
    write_tile_animations(frames, animations)
    export_intro_bridge_lights(SCENE_PATH, RESOURCES, STAGE_LAYERS, cells_by_layer, report, TILE_SIZE,
                               ROOT / "generated/intro_bridge_lights.h")
    write_room_tiles(ROOT / "generated/intro_room_lights.h", report, room_bounds, room_tiles)

    BUILD_DIR.mkdir(parents=True, exist_ok=True)
    # The tile renderer applies the source ambient and bridge lights together.
    canvas.save(ATLAS_PNG)

    if not args.no_texture:
        devkitpro = find_devkitpro()
        tex3ds = find_tex3ds(devkitpro)
        pack_texture(ATLAS_PNG, tex3ds)

    print(f"scene:       {SCENE_PATH}")
    print(f"tileset:     {TILESET_PATH}")
    print(f"map:         {report['width']}x{report['height']} tiles, "
          f"origin {report['min_x']},{report['min_y']}")
    print(f"spawn:       {spawn[0]},{spawn[1]}")
    print(f"atlas:       {report['atlas'][0]}x{report['atlas'][1]}, "
          f"{len(pictures)} packed tiles, {report['columns']}x{report['rows']} grid")
    for name, filled in report["layers"]:
        print(f"layer {name:<6}: {filled} cells")
    print(f"animated cells: {len(animated_cells)} across {len(animations)} playback slots")
    print(f"solid cells: {report['solid']}")
    print(f"collision shapes: {report['shapes']} "
          f"({report['shapes'] - 1} besides the empty one)")
    print(f"stage file:  {STAGE_BIN} ({len(data)} bytes)")

    if args.preview:
        write_preview(cells_by_layer, tileset, pictures, numbers, canvas,
                      report)
        print(f"preview:     {CACHE_DIR / 'intro_stage_preview.png'}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
