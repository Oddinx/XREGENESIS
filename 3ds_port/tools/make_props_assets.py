"""Pack the Intro Stage's interactive props and environmental sprites."""

import re
import math
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image

import audit_godot_stage as godot
from ambient_palette import AMBIENT_SCALE, INTRO_BRIDGE_GAMMA, bake_ambient, bake_luminance_curve
from box_assets import bake_box_frames, bake_box_hit, pack_box_hit_clip
from intro_bridge_lights import intro_entry_ambient
from intro_room_lights import bake_room_image, load_room_lights, overlapping_sources
from make_gameplay_assets import ROOT, SOURCE, pack_animations, sections, table_rows
from make_stage_assets import (
    TILE_SIZE, VENT_TILE, Tileset, find_devkitpro, find_tex3ds, read_scene_layers, turn_image,
)
from sprite_lighting import bake_sprite_frames, scene_light

INTRO_SCENE = SOURCE / "scenes/Levels/intro_level.tscn"

SCENE_TYPES = {
    "bridge_part_left": "PROP_BRIDGE_LEFT",
    "bridge_part_right": "PROP_BRIDGE_RIGHT",
    "bridge_part_center": "PROP_BRIDGE_CENTER",
    "bridge_part_long": "PROP_BRIDGE_LONG",
    "elevator": "PROP_ELEVATOR",
    "car": "PROP_CAR",
    "box": "PROP_BOX",
    "large_box": "PROP_LARGE_BOX",
    "server_rack2": "PROP_SERVER_RACK",
    "breakable_intro_wall": "PROP_INTRO_WALL",
    "door": "PROP_DOOR",
    "tall_door": "PROP_TALL_DOOR",
}
SCENE_ANIMATIONS = {
    "bridge_part_long": {"unbroken": "PROP_LONG_INTACT", "broken": "PROP_LONG_BROKEN"},
    "elevator": {
        "idle": "PROP_LIFT_IDLE", "moving": "PROP_LIFT_MOVING",
        "up": "PROP_LIFT_UP", "down": "PROP_LIFT_DOWN",
    },
    "door": {"default": "PROP_DOOR_IDLE", "open": "PROP_DOOR_OPEN", "closed": "PROP_DOOR_CLOSE"},
    "tall_door": {"closed": "PROP_TALL_DOOR_CLOSE", "open": "PROP_TALL_DOOR_OPEN"},
    "large_box": {"default": "PROP_LARGE_BOX_IDLE"},
    "server_rack2": {"default": "PROP_RACK_IDLE"},
}
LANDSCAPE_ANIMATIONS = {
    "SpriteFrames_w1a45": "PROP_BG_BEE_NEAR",
    "SpriteFrames_3eh1w": "PROP_BG_BEE_NEAR_SHIFTED",
    "SpriteFrames_xgqp6": "PROP_BG_BEE_FAR",
    "SpriteFrames_qlhj4": "PROP_BG_BEE_FAR_SHIFTED",
    "SpriteFrames_skmia": "PROP_SWINGING_LAMP",
}
# The five decorative nodes in intro_level.gd's _bee_blader function.
BEE_FLIGHT = {
    "beeBlader": (140, 0), "beeBlader2": (140, 189), "beeBlader3": (140, 280),
    "beeBlader4": (115, -400), "beeBlader5": (115, -480),
}
SPRITES = {
    "PROP_BRIDGE_BROKEN": "Bridge/bridgePart.png",
    "PROP_BRIDGE_SIDE": "Bridge/bridgePart2.png",
    "PROP_BRIDGE_FULL": "Bridge/bridgePart3.png",
    "PROP_BRIDGE_HALF": "Bridge/bridgePart4.png",
    "PROP_CAR_IMAGE": "Car/car.png",
    "PROP_BOX_IMAGE": "Box/box.png",
    "PROP_WALL_IMAGE": "IntroBreakableWall/introBreakableWall.png",
}
DEBRIS = {
    "BRIDGE_DEBRIS": ("Bridge/brokenPart", range(1, 4)),
    "CAR_DEBRIS": ("Car/CarBrokenPart", range(1, 6)),
    "BOX_DEBRIS": ("Box/brokenPart", range(1, 7)),
    "LARGE_BOX_DEBRIS": ("Box/LBbrokenPart", range(1, 6)),
    "RACK_DEBRIS": ("ServerRack/serverRackBrokenPart", range(1, 3)),
    "WALL_DEBRIS": ("IntroBreakableWall/introBreakableWallBrokenPart", range(1, 4)),
}


class PropAtlas:
    def __init__(self):
        self.frames = []
        self.indices = {}

    def add(self, image):
        key = image.size, image.tobytes()
        if key not in self.indices:
            self.indices[key] = len(self.frames)
            self.frames.append(image)
        return self.indices[key]

    def pack(self):
        width = 512
        shelves = []
        rects = [None] * len(self.frames)
        height = 0
        order = sorted(range(len(self.frames)), key=lambda i: self.frames[i].size[::-1], reverse=True)
        for index in order:
            w, h = self.frames[index].size
            if w > width:
                raise ValueError(f"Prop sprite width exceeds {width}")
            for shelf in shelves:
                if shelf[0] + w <= width:
                    break
            else:
                shelf = [0, height]
                shelves.append(shelf)
                height += h
            rects[index] = (*shelf, w, h)
            shelf[0] += w
        if height > 512:
            raise ValueError(f"Prop sprites need {height} rows, exceeding 512×512")
        atlas = Image.new("RGBA", (width, 256 if height <= 256 else 512))
        for image, (x, y, _, _) in zip(self.frames, rects):
            atlas.paste(image, (x, y))
        return atlas, rects


def extract_placements():
    resources = {}
    placements = []
    for name, body in sections(INTRO_SCENE.read_text(encoding="utf-8")):
        resource = re.match(r'ext_resource type="PackedScene".*path="res://scenes/Objects/(\w+)\.tscn" id="([^"]+)"', name)
        if resource and resource[1] in SCENE_TYPES:
            resources[resource[2]] = SCENE_TYPES[resource[1]]

        instance = re.match(r'node name="([^"]+)" .*instance=ExtResource\("([^"]+)"\)', name)
        if not instance or instance[2] not in resources:
            continue
        kind = resources[instance[2]]
        x, y = map(int, re.search(r'^position = Vector2\((-?\d+), (-?\d+)\)', body, re.M).groups())
        if kind == "PROP_ELEVATOR":
            travel = int(re.search(r'^dist_to_stop_1 = (\d+)', body, re.M)[1])
        else:
            travel = 0
        reverse = "rotation = 3.14159" in body
        upper = "starting_stop = 1" in body
        hint = "show_hint = true" in body
        placements.append((kind, x, y, travel, int(reverse), int(upper), int(hint)))
    if {row[0] for row in placements} != set(SCENE_TYPES.values()):
        raise ValueError("Intro Stage is missing an interactive prop placement")
    return sorted(placements, key=lambda row: row[1])


def extract_art():
    atlas = PropAtlas()
    scenes = {f"scenes/Objects/{scene}.tscn": names for scene, names in SCENE_ANIMATIONS.items()}
    scenes["resources/Objects/tallDoor.tres"] = scenes.pop("scenes/Objects/tall_door.tscn")
    scenes["scenes/FX/medium_smoke.tscn"] = {"default": "PROP_VENT_STEAM"}
    scenes["scenes/Levels/intro_level.tscn"] = {
        (resource, "default"): name for resource, name in LANDSCAPE_ANIMATIONS.items()
    }
    steps, animations = pack_animations(atlas, scenes, trim=True)
    folder = SOURCE / "assets/sprites"

    def sprite(path):
        with Image.open(folder / path) as image:
            return atlas.add(image.convert("RGBA"))

    sprites = {name: sprite(f"Objects/{path}") for name, path in SPRITES.items()}
    sprites["PROP_SPINNING_LAMP_IMAGE"] = sprite("FX/spinningLightSprite.png")
    sprites["PROP_SWINGING_LAMP_HEAD"] = sprite("FX/swingingLightSprite.png")
    debris = {name: [sprite(f"Objects/{stem}{i}.png") for i in indices]
              for name, (stem, indices) in DEBRIS.items()}
    return atlas, steps, animations, sprites, debris


def extract_environment(steps, animations):
    nodes = {}
    for header, body in sections(INTRO_SCENE.read_text(encoding="utf-8")):
        node = re.match(r'node name="([^"]+)" (?:type="[^"]+" )?parent="([^"]+)"', header)
        if node:
            nodes[node[2], node[1]] = body

    def field(body, name):
        return re.search(rf'^{name} = (.+)$', body, re.M)[1]

    def vector(body, name):
        return tuple(map(float, re.fullmatch(r'Vector2\(([^)]+)\)', field(body, name))[1].split(", ")))

    def number(value):
        return f"{float(value)}f"

    spinning = []
    swinging = []
    for (parent, name), body in nodes.items():
        if parent == "Landscape" and name.startswith("SpinningLight"):
            cone = nodes.get((f"Landscape/{name}/Sprite2D", "PointLight2D"))
            energy = float(field(cone, "energy")) if cone else 0.15
            spinning.append(tuple(map(number, (*vector(body, "position"), energy))))
        elif parent == "FX" and name.startswith("SwingingLight"):
            swinging.append(tuple(map(number, (*vector(body, "position"), field(body, "rotation")))))

    clips = {name: start for name, start, *_ in animations}
    bees = []
    for name, (speed, reset_offset) in BEE_FLIGHT.items():
        body = nodes["Landscape", name]
        resource = re.fullmatch(r'SubResource\("([^"]+)"\)', field(body, "sprite_frames"))[1]
        anim = LANDSCAPE_ANIMATIONS[resource]
        duration = steps[clips[anim]][1]
        progress = float(field(body, "frame_progress")) if "\nframe_progress = " in body else 0.0
        beam = nodes[f"Landscape/{name}", "SpotLight"]
        beam_scale = vector(beam, "scale")[0] if "\nscale = " in beam else 1.0
        beam_opacity = float(field(beam, "modulate").removesuffix(")").rsplit(", ", 1)[1])
        bx, by = vector(beam, "position")
        bees.append((*map(number, vector(body, "position")), speed, reset_offset, anim,
                     int(progress * duration), *map(number, (bx, by, beam_scale, beam_opacity)),
                     int(field(body, "z_index"))))
    return spinning, swinging, bees


def extract_steam_vents():
    scene = INTRO_SCENE.read_text(encoding="utf-8")
    resource = re.search(r'path="res://scenes/FX/intro_level/pipe_smoke.tscn" id="([^"]+)"', scene)[1]
    pattern = (r'parent="FX/PipeSmoke"[^\n]*instance=ExtResource\("' + re.escape(resource) +
               r'"\)\]\s*position = Vector2\((-?\d+), (-?\d+)\)')
    vents = []
    front = read_scene_layers(INTRO_SCENE)["Front"]
    tiles = {(x, y): transform for x, y, source, tx, ty, transform in front
             if (source, tx, ty) == VENT_TILE}
    source, tx, ty = VENT_TILE
    tileset = Tileset(SOURCE / "resources/Tilesets/intro_level_tileset.tres")
    with Image.open(tileset.texture_of(source)) as sheet:
        art = sheet.crop((tx * TILE_SIZE, ty * TILE_SIZE,
                          (tx + 1) * TILE_SIZE, (ty + 1) * TILE_SIZE)).convert("RGBA")
    for x, y in re.findall(pattern, scene):
        x, y = int(x), int(y)
        # The emitter is just above the vent art in the next tile row.
        tile = (x // TILE_SIZE, y // TILE_SIZE + 1)
        if tile not in tiles:
            raise ValueError(f"PipeSmoke at {x},{y} has no vent tile beneath it")
        left, top, right, bottom = turn_image(art, tiles.pop(tile)).getbbox()
        vents.append((x, y, tile[0] * TILE_SIZE + left, tile[1] * TILE_SIZE + top,
                      right - left, bottom - top))
    if not vents or tiles:
        raise ValueError("The Intro Stage vent tiles and PipeSmoke nodes do not match")
    return vents


def pack_room_consoles(atlas):
    """Compose every connected Back2 tile cluster with its original origin."""
    (room_left, room_right), base, lights = load_room_lights(INTRO_SCENE, SOURCE, ("Back2",))
    back = read_scene_layers(INTRO_SCENE)["Back2"]
    tiles = {(x, y): (tx, ty, transform) for x, y, source, tx, ty, transform in back
             if source == 1}
    tileset = Tileset(SOURCE / "resources/Tilesets/intro_level_tileset.tres")
    clusters, seen = [], set()
    for start in sorted(tiles):
        if start in seen:
            continue
        stack, cells = [start], []
        seen.add(start)
        while stack:
            cx, cy = stack.pop()
            cells.append((cx, cy))
            for dx in (-1, 0, 1):
                for dy in (-1, 0, 1):
                    near = (cx + dx, cy + dy)
                    if near in tiles and near not in seen:
                        seen.add(near)
                        stack.append(near)
        clusters.append(cells)
    placements = []
    with Image.open(tileset.texture_of(1)) as sheet:
        for cells in clusters:
            left = min(c[0] for c in cells)
            top = min(c[1] for c in cells)
            width = max(c[0] for c in cells) - left + 1
            height = max(c[1] for c in cells) - top + 1
            image = Image.new("RGBA", (width * TILE_SIZE, height * TILE_SIZE))
            for cx, cy in cells:
                tx, ty, transform = tiles[(cx, cy)]
                cell = sheet.crop((tx * TILE_SIZE, ty * TILE_SIZE,
                                   (tx + 1) * TILE_SIZE, (ty + 1) * TILE_SIZE))
                image.alpha_composite(turn_image(cell.convert("RGBA"), transform),
                                      ((cx - left) * TILE_SIZE, (cy - top) * TILE_SIZE))
            x, y = left * TILE_SIZE, top * TILE_SIZE
            rect = atlas.add(image)
            lit = -1
            if room_left <= x + image.width * 0.5 < room_right:
                sources = overlapping_sources(lights["Back2"], x, y, image.width, image.height)
                lit = atlas.add(bake_room_image(image, x, y, base, sources))
            placements.append((rect, lit, x, y))
    return placements


def pack_wake_lights(atlas):
    layers = ("Back", "Back2")
    (room_left, room_right), _, lights = load_room_lights(
        INTRO_SCENE, SOURCE, layers,
        select=lambda node: node.parent in ("FX/RedLights", "FX/SpotLight", "FX/GreenLights"))
    room_lights = [(bounds, light) for bounds, light in lights["Back"] if room_left < light[0] < room_right]
    left = math.floor(min(bounds[0] for bounds, _ in room_lights) / TILE_SIZE)
    top = math.floor(min(bounds[1] for bounds, _ in room_lights) / TILE_SIZE)
    right = math.ceil(max(bounds[2] for bounds, _ in room_lights) / TILE_SIZE)
    bottom = math.ceil(max(bounds[3] for bounds, _ in room_lights) / TILE_SIZE)
    image = Image.new("RGBA", ((right - left) * TILE_SIZE, (bottom - top) * TILE_SIZE))
    tileset = Tileset(SOURCE / "resources/Tilesets/intro_level_tileset.tres")
    tiles = read_scene_layers(INTRO_SCENE)
    with Image.open(tileset.texture_of(1)) as sheet:
        for layer in layers:
            for cx, cy, source, tx, ty, flip in tiles[layer]:
                if source != 1 or not (left <= cx < right and top <= cy < bottom):
                    continue
                tile = sheet.crop((tx * TILE_SIZE, ty * TILE_SIZE, (tx + 1) * TILE_SIZE, (ty + 1) * TILE_SIZE))
                image.alpha_composite(turn_image(tile.convert("RGBA"), flip),
                                      ((cx - left) * TILE_SIZE, (cy - top) * TILE_SIZE))
    world_x, world_y = left * TILE_SIZE, top * TILE_SIZE
    script = (SOURCE / "scripts/Levels/intro_level.gd").read_text(encoding="utf-8")
    darkness = float(re.search(r"ambient_light\.energy = ([\d.]+)", script)[1])
    fade = float(re.search(r"ambient_light\.energy -= delta \* ([\d.]+)", script)[1])
    fade_seconds = 11  # Export a second lighting sample near the end of the reference dialogue.
    # Remove the stage-wide LCD grade for the lights that remain visible through the blackout.
    channel = tuple(min(255, round(value / AMBIENT_SCALE)) for value in range(256))

    def bake_patches(energy):
        lit = bake_room_image(image, world_x, world_y, 1.0 - energy, [light for _, light in room_lights])
        lit = lit.point(channel * 3 + tuple(range(256)))
        lit.putdata([pixel if max(pixel[:3]) >= 4 else (0, 0, 0, 0) for pixel in lit.getdata()])
        patches = []
        for y in range(0, lit.height, 64):
            for x in range(0, lit.width, 64):
                patch = lit.crop((x, y, min(x + 64, lit.width), min(y + 64, lit.height)))
                bounds = patch.getbbox()
                if bounds:
                    patches.append((atlas.add(patch.crop(bounds)),
                                    world_x + x + bounds[0], world_y + y + bounds[1]))
        assert patches
        return patches

    return bake_patches(darkness), bake_patches(darkness - fade * fade_seconds), int(fade_seconds * 60)


def pack_lit_elevator(atlas, steps, animations):
    exts, _, nodes = godot.parse(SOURCE / "scenes/Objects/elevator.tscn")
    script = (SOURCE / godot.res_path(nodes["."].props["script"], exts)).read_text(encoding="utf-8")
    reduction = float(re.search(r"self_light\.energy \+= GameManager\.ambient_level - ([\d.]+)", script)[1])
    _, _, intro = godot.parse(INTRO_SCENE)
    ambient = float(intro["AmbientLight"].props["energy"])
    self_light = scene_light(SOURCE, exts, nodes, "SelfLight", energy_offset=intro_entry_ambient(SOURCE) - reduction)
    rects = set()
    for animation in ("PROP_LIFT_IDLE", "PROP_LIFT_MOVING"):
        first, count, loop = next(row[1:] for row in animations if row[0] == animation)
        animations.append((animation + "_LIT", len(steps), count, loop))
        for rect, ticks, center_x, center_y in steps[first:first + count]:
            lit, = bake_sprite_frames((atlas.frames[rect],), nodes, "AnimatedSprite2D", (self_light,),
                                      ambient_energy=ambient, placement=(center_x * 0.5, center_y * 0.5))
            index = atlas.add(bake_luminance_curve(lit))
            steps.append((index, ticks, center_x, center_y))
            rects.add(index)
    return rects


def main():
    atlas, steps, animations, sprites, debris = extract_art()
    decorations = pack_room_consoles(atlas)
    wake_lights, wake_lights_lifted, wake_light_ramp = pack_wake_lights(atlas)
    lift_lights = pack_lit_elevator(atlas, steps, animations)
    _, room_ambient, _ = load_room_lights(INTRO_SCENE, SOURCE, ())
    wall = atlas.frames[sprites["PROP_WALL_IMAGE"]]
    # The breakable wall's Sprite2D has no local light of its own.
    wall_lit = atlas.add(bake_room_image(wall, 0, 0, room_ambient, ()))
    sprites["PROP_WALL_LIT_IMAGE"] = wall_lit
    spinning, swinging, bees = extract_environment(steps, animations)
    # Intro's AmbientLight is 0.45. The overbright frames bypass the normal
    # prop palette curve, which would darken the clipped white highlights.
    box_light = 0.55
    small_hit = atlas.add(bake_box_hit(atlas.frames[sprites["PROP_BOX_IMAGE"]], box_light))
    sprites["PROP_BOX_HIT_IMAGE"] = small_hit
    box_hit_rects = {small_hit, *pack_box_hit_clip(atlas, atlas.frames.__getitem__, steps, animations,
                                                "PROP_LARGE_BOX_IDLE", "PROP_LARGE_BOX_HIT", box_light)}
    ambient_energy = 1.0 - room_ambient
    ambient_level = intro_entry_ambient(SOURCE)
    lit_art = {}
    for scene, sprite, indices in (
        ("box", "Sprite2D", (sprites["PROP_BOX_IMAGE"],)),
        ("large_box", "AnimatedSprite2D", tuple(
            rect for name, start, count, _ in animations if name == "PROP_LARGE_BOX_IDLE"
            for rect, *_ in steps[start:start + count]
        )),
    ):
        _, _, nodes = godot.parse(SOURCE / f"scenes/Objects/{scene}.tscn")
        images = (atlas.frames[i] for i in indices)
        lit = bake_box_frames(images, SOURCE, nodes, sprite, ambient_energy=ambient_energy,
                              ambient_level=ambient_level)
        lit_art.update((i, bake_luminance_curve(frame)) for i, frame in zip(indices, lit))

    textures, _, nodes = godot.parse(SOURCE / "scenes/FX/broken_part.tscn")
    light = scene_light(SOURCE, textures, nodes, "SelfLight", energy_offset=ambient_level)
    pieces = (*debris["BOX_DEBRIS"], *debris["LARGE_BOX_DEBRIS"], *debris["WALL_DEBRIS"])
    lit = bake_sprite_frames((atlas.frames[i] for i in pieces), nodes, "Sprite", (light,),
                             ambient_energy=ambient_energy)
    lit_art.update((i, bake_luminance_curve(frame)) for i, frame in zip(pieces, lit))

    image, rects = atlas.pack()
    placements = extract_placements()
    vents = extract_steam_vents()
    output = ROOT / "romfs/stage_props.t3x"
    tex3ds = find_tex3ds(find_devkitpro())
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="intro_props_") as directory:
        png = Path(directory) / "stage_props.png"
        baked = bake_ambient(image)
        bridge_rects = {sprites[name] for name in ("PROP_BRIDGE_BROKEN", "PROP_BRIDGE_SIDE",
                                                  "PROP_BRIDGE_FULL", "PROP_BRIDGE_HALF")}
        for name, start, count, _ in animations:
            if name in ("PROP_LONG_INTACT", "PROP_LONG_BROKEN"):
                bridge_rects.update(step[0] for step in steps[start:start + count])
        # The bridge gains its local lighting at draw time. Flashes and lit consoles already include ambient.
        console_lights = {lit for _, lit, _, _ in decorations if lit >= 0}
        wake_rects = {index for index, _, _ in (*wake_lights, *wake_lights_lifted)}
        for index in bridge_rects | box_hit_rects | console_lights | lift_lights | wake_rects | {wall_lit}:
            x, y, w, h = rects[index]
            art = image.crop((x, y, x + w, y + h))
            if index in bridge_rects:
                art = bake_luminance_curve(art, gamma=INTRO_BRIDGE_GAMMA)
            baked.paste(art, (x, y))
        for index, art in lit_art.items():
            x, y, _, _ = rects[index]
            baked.paste(art, (x, y))
        baked.save(png)
        subprocess.run([str(tex3ds), "-f", "rgba5551", "-o", str(output), str(png)], check=True)

    kinds = "\n".join(f"    {kind}," for kind in SCENE_TYPES.values())
    anim_ids = "\n".join(f"    {name}," for name, *_ in animations)
    sprite_ids = "\n".join(f"constexpr int {name} = {index};" for name, index in sprites.items())
    debris_tables = "\n".join(
        f"constexpr int {name}[] = {{ {', '.join(map(str, indices))} }};"
        for name, indices in debris.items()
    )
    generated = ROOT / "generated"
    generated.mkdir(parents=True, exist_ok=True)
    (generated / "intro_props.h").write_text(f"""// Generated by tools/make_props_assets.py.
#pragma once

constexpr int PROP_ATLAS_WIDTH = {image.width};
constexpr int PROP_ATLAS_HEIGHT = {image.height};
constexpr int PROP_PLACEMENT_COUNT = {len(placements)};
constexpr int PROP_WAKE_LIGHT_RAMP_TICKS = {wake_light_ramp};
struct PropRect {{ int x, y, w, h; }};
struct PropFrame {{ int rect, ticks, centerX2, centerY2; }};
struct PropAnim {{ int start, count; bool loop; }};
struct PropDecoration {{ int rect, litRect, x, y; }};
struct WakeLightPatch {{ int rect, x, y; }};
struct SteamVent {{ int x, y, left, top, width, height; }};

enum PropKind
{{
{kinds}
}};
struct PropPlacement {{ PropKind kind; int x, y, travel; bool reversed, upper, hint; }};

enum PropAnimId
{{
{anim_ids}
}};

struct SpinningLamp {{ float x, y, energy; }};
struct SwingingLamp {{ float x, y, angle; }};
struct BackgroundBee
{{
    float x, y;
    int speed, resetOffset;
    PropAnimId anim;
    int startTicks;
    float beamX, beamY, beamScale, beamOpacity;
}};

{sprite_ids}
{debris_tables}

constexpr PropRect propRects[] =
{{
{table_rows(rects)}
}};
constexpr PropFrame propFrames[] =
{{
{table_rows(steps)}
}};
constexpr PropAnim propAnims[] =
{{
{table_rows(row[1:] for row in animations)}
}};
constexpr PropPlacement propPlacements[] =
{{
{table_rows(placements)}
}};
constexpr PropDecoration propDecorations[] =
{{
{table_rows(decorations)}
}};
constexpr WakeLightPatch wakeLightPatches[] =
{{
{table_rows(wake_lights)}
}};
constexpr WakeLightPatch wakeLightPatchesLifted[] =
{{
{table_rows(wake_lights_lifted)}
}};
constexpr SteamVent steamVents[] =
{{
{table_rows(vents)}
}};
constexpr SpinningLamp spinningLamps[] =
{{
{table_rows(spinning)}
}};
constexpr SwingingLamp swingingLamps[] =
{{
{table_rows(swinging)}
}};
constexpr BackgroundBee backgroundBees[] =
{{
{table_rows(row[:-1] for row in bees)}
}};
constexpr int backgroundBeeDrawOrder[] =
{{
    {", ".join(map(str, sorted(range(len(bees)), key=lambda i: bees[i][-1])))}
}};
""", encoding="utf-8")
    print(f"Stage props: {image.width}x{image.height} RGBA5551, "
          f"{output.stat().st_size:,} bytes packed, {len(placements)} interactive placements, "
          f"{len(decorations)} decorations, {len(vents)} steam vents, "
          f"{len(spinning) + len(swinging)} lamps, {len(bees)} background Bee Bladers")


if __name__ == "__main__":
    main()
