"""Read an embedded Godot TileMapLayer without modifying the project."""
from PIL import Image
import re

import audit_godot_stage as godot
from godot_timeline import numbers, property_value
from make_sigma3_stage_assets import decode_tile_map_data
from make_stage_assets import turn_image, turn_points
from make_sigma_boss_assets import resource
from sigma4_boss_assets import SOURCE


def read_tiles(node, resources, exts, *, animated=False):
    tileset = resource(resources, node.props['tile_set'])
    width, height = map(int, numbers(property_value(tileset, 'tile_size', 'Vector2i(16, 16)')))
    sources = {}
    for x, y, sid, u, v, alternative in decode_tile_map_data(node):
        if sid not in sources:
            raw = resource(resources, property_value(tileset, f'sources/{sid}'))
            with Image.open(SOURCE / godot.res_path(property_value(raw, 'texture'), exts)) as image:
                sources[sid] = raw, image.convert('RGBA')
        raw, image = sources[sid]
        def frame(tx, ty):
            assert (tx + 1) * width <= image.width and (ty + 1) * height <= image.height
            return turn_image(image.crop((tx * width, ty * height, (tx + 1) * width, (ty + 1) * height)), alternative)
        polygon = property_value(raw, f'{u}:{v}/0/physics_layer_0/polygon_0/points')
        points = numbers(polygon) if polygon else ()
        transformed = turn_points(list(zip(points[::2], points[1::2])), alternative)
        if animated:
            durations = [float(time) for time in re.findall(rf'^{u}:{v}/animation_frame_\d+/duration = ([^\n]+)', raw, re.M)]
            columns = int(property_value(raw, f'{u}:{v}/animation_columns', '0')) or len(durations)
            speed = float(property_value(raw, f'{u}:{v}/animation_speed', '1'))
            frames = [(frame(u + i % columns, v + i // columns), time / speed) for i, time in enumerate(durations)]
            yield x * width, y * height, frames or [(frame(u, v), 1 / 60)], transformed
        else:
            yield x * width, y * height, frame(u, v), transformed
