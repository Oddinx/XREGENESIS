"""Export Sigma 1's 12 gimmick object types, spawns, animations, debris and RAM atlas."""

import math
import re
from pathlib import Path

from PIL import Image

import audit_godot_stage as godot
import make_stage_assets as stage
from box_assets import bake_box_frames, bake_box_hit
from make_desert_stage_assets import particle_ramp, particle_resource, particle_values, shape_rect
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import pack_animations, sections, table_rows
from make_lighting_assets import world_matrix
from make_snow_stage_assets import pow2, rect_sizes
from make_swamp_stage_assets import cpp_float, float_row, modulation, row, rows, sub_id
from make_water_stage_assets import bounds, export_texture, instances
from sprite_lighting import bake_sprite_frames, light_profile, scene_light

RES = stage.RESOURCES
LEVEL = "scenes/Levels/sigma1_level.tscn"
AMBIENT_LEVEL = 0.4

BOX = "scenes/Objects/box.tscn"
LARGE_BOX = "scenes/Objects/large_box.tscn"
FALLING_BLOCK = "scenes/Objects/falling_block.tscn"
MOVING_WALL_DOWN = "scenes/Objects/moving_wall_down.tscn"
MOVING_WALL_VERTICAL = "scenes/Objects/moving_wall_vertical.tscn"
PLATFORM_FAN = "scenes/Objects/platform_fan.tscn"
THIN_PLATFORM = "scenes/Objects/thin_platform_up.tscn"
DESTROYABLE_PLATFORM = "scenes/Objects/destroyable_platform.tscn"
EXPLODING_SPIKES = "scenes/FX/exploding_spikes.tscn"
FALL_WARNING = "scenes/FX/fall_warning_symbol.tscn"
PIPE_SMOKE = "scenes/FX/intro_level/pipe_smoke.tscn"
MEDIUM_SMOKE = "scenes/FX/medium_smoke.tscn"
SEARCH_LIGHT = "scenes/FX/search_light.tscn"
SMALL_LIGHT = "scenes/FX/small_light.tscn"
LARGE_LIGHT = "scenes/FX/large_light.tscn"


def table(kind, name, values):
    return f"constexpr {kind} {name}[] = {{\n{rows(values)}\n}};\n"


def sprite_image(exts, sprite):
    with Image.open(RES / godot.res_path(sprite.props["texture"], exts)) as src:
        return src.convert("RGBA")


def local_shape(scene_path, shape_path, base):
    return shape_rect(base["."], shape_path, base, rect_sizes(RES / scene_path), {}, {})


def rect_from_matrix(matrix, size):
    w, h = size
    return bounds(matrix.point(x, y) for x in (-w / 2, w / 2) for y in (-h / 2, h / 2))


def ray_row(origin, delta):
    return row([float_row(origin), float_row(delta)])


def export_search_light(tex3ds, sl_exts, sl_base, sl_placements, spot_rgb):
    """Export SearchLight's smooth LA8 cone sprite, stacked alphas, and unclamped PointLight2D cones."""
    sl_sprite = sl_base["."]
    sl_offset = godot.vec(sl_sprite, "offset")
    cones = [n for n in sl_base.values() if n.type == "PointLight2D" and n.parent == "."]
    assert len(cones) == 3

    tex_path = "assets/sprites/Gradients/triangleGradientSoft.png"
    with Image.open(RES / tex_path) as src:
        grad = src.convert("L")
        gw, gh = grad.size
        gdata = grad.tobytes()

        def sample(cx, cy, w, h, x, y):
            u = (x - cx) / w + 0.5
            v = (y - cy) / h + 0.5
            if not (0.0 <= u < 1.0 and 0.0 <= v < 1.0):
                return 0.0
            return gdata[int(v * gh) * gw + int(u * gw)] / 255.0

        # Peak row of triangleGradientSoft.png (center column maximum).
        col_x = gw // 2
        peak_row = max(range(gh), key=lambda y: gdata[y * gw + col_x])
        max_g = gdata[peak_row * gw + col_x] / 255.0
        peak_v = peak_row / gh

        ambient_base = 1.0 - AMBIENT_LEVEL
        raw_cones = []
        placed = []
        cone_rows = []
        for n in cones:
            assert godot.res_path(n.props["texture"], sl_exts) == tex_path
            assert n.props.get("range_item_cull_mask", "1") == "2048"
            assert float(n.props.get("rotation", 0.0)) == 0.0
            cx, cy = godot.vec(n, "position")
            sx, sy = godot.vec(n, "scale", (1.0, 1.0))
            ts = float(n.props.get("texture_scale", 1.0))
            energy = float(n.props.get("energy", 1.0))
            w, h = gw * ts * sx, gh * ts * sy
            raw_cones.append((cx, cy, w, h, energy))

            py_peak = cy + (peak_v - 0.5) * h
            running = ambient_base
            for px, py, pw, ph, pk in placed:
                running *= 1.0 + min(1.0, pk * sample(px, py, pw, ph, cx, py_peak))
            k = energy / running
            # Split strong cones so TexEnv stage 4 output (4 * tint * g) never clips at 1.0.
            passes = max(1, math.ceil((k * max_g) / 0.95))
            k_sub = ((1.0 + k * max_g) ** (1.0 / passes) - 1.0) / max_g if passes > 1 else k
            tint = min(255, max(1, round((k_sub / 4.0) * 255.0)))
            k_eff = (tint / 255.0) * 4.0
            for _ in range(passes):
                placed.append((cx, cy, w, h, k_eff))
                cone_rows.append(row([cpp_float(cx), cpp_float(cy), cpp_float(w), cpp_float(h), str(tint)]))

        # Bake smooth 8-bit alpha + per-pixel Godot PointLight2D luminance into a 128x128 LA8 texture (32 KiB RAM).
        sl_img = sprite_image(sl_exts, sl_sprite)
        sw, sh = sl_img.size
        pixels = sl_img.load()
        base_rgb = None
        gains = [[0.0] * sw for _ in range(sh)]
        max_gain = ambient_base
        for py in range(sh):
            ly = sl_offset[1] - sh * 0.5 + py + 0.5
            for px in range(sw):
                r, g, b, a = pixels[px, py]
                if a == 0:
                    continue
                if base_rgb is None:
                    base_rgb = (r, g, b)
                lx = sl_offset[0] - sw * 0.5 + px + 0.5
                gain = ambient_base + sum(e * sample(cx, cy, w, h, lx, ly) for cx, cy, w, h, e in raw_cones)
                gains[py][px] = gain
                if gain > max_gain:
                    max_gain = gain
        assert base_rgb is not None

        baked = Image.new("RGBA", (sw, sh))
        bpix = baked.load()
        for py in range(sh):
            for px in range(sw):
                _, _, _, a = pixels[px, py]
                if a == 0:
                    continue
                lum = min(255, round((gains[py][px] / max_gain) * 255.0))
                bpix[px, py] = (lum, lum, lum, a)

        tex_size, pad = 128, 1
        inner = tex_size - 2 * pad
        canvas = Image.new("RGBA", (tex_size, tex_size))
        canvas.paste(baked.resize((inner, inner), Image.Resampling.LANCZOS), (pad, pad))
        export_texture(tex3ds, "sigma1_searchlight", canvas, fmt="la8")

    # Background3 repeats every 512 px, stacking SearchLight2/3 (z=-4) behind sand and SearchLight (z=-3) over sand.
    back_trans, front_trans = 1.0, 1.0
    sl_rows = []
    for n in sl_placements:
        px, py = godot.vec(n, "position")
        mod = n.props.get("modulate", sl_sprite.props["modulate"])
        alpha = float(mod[6:-1].split(",")[-1])
        sl_rows.append(row([float_row((px, py)), cpp_float(alpha)]))
        if int(n.props.get("z_index", 0)) > 0:
            front_trans *= 1.0 - alpha
        else:
            back_trans *= 1.0 - alpha

    spot_f = [c / 255.0 for c in spot_rgb]
    lit_rgb = [min(255, round(c * s * max_gain)) for c, s in zip(base_rgb, spot_f)]
    ambient_rgb = [min(255, round(c * s * ambient_base)) for c, s in zip(base_rgb, spot_f)]
    unlit_rgb = [min(255, round(c * s)) for c, s in zip(base_rgb, spot_f)]
    back_alpha = round((1.0 - back_trans) * 255.0)
    front_alpha = round((1.0 - front_trans) * 255.0)

    return (
        f"constexpr Point SEARCH_LIGHT_SIZE = {float_row((sw, sh))};\n"
        f"constexpr Point SEARCH_LIGHT_OFFSET = {float_row(sl_offset)};\n"
        f"constexpr int SEARCH_LIGHT_TEX_SIZE = {tex_size}, SEARCH_LIGHT_TEX_PAD = {pad};\n"
        f"constexpr unsigned char SEARCH_LIGHT_LIT_RGB[] = {row(map(str, lit_rgb))};\n"
        f"constexpr unsigned char SEARCH_LIGHT_AMBIENT_RGB[] = {row(map(str, ambient_rgb))};\n"
        f"constexpr unsigned char SEARCH_LIGHT_UNLIT_RGB[] = {row(map(str, unlit_rgb))};\n"
        f"constexpr unsigned char SEARCH_LIGHT_BACK_ALPHA = {back_alpha};\n"
        f"constexpr unsigned char SEARCH_LIGHT_FRONT_ALPHA = {front_alpha};\n"
        + table("SearchLightCone", "searchLightCones", cone_rows)
        + table("SearchLightSpawn", "searchLightSpawns", sl_rows)
    )


def timer_ticks(scene_nodes, path):
    return max(1, round(60.0 * float(scene_nodes[path].props["wait_time"])))


def initial_ticks(props, steps, clips, name):
    _, start, _, _ = next(clip for clip in clips if clip[0] == name)
    return int(float(props.get("frame_progress", 0.0)) * steps[start][1])


def export_crusher_art(atlas, resources, base):
    sprite = base["Wall"]
    wall = sprite_image(resources, sprite)
    wall_x, wall_y = godot.world_pos(sprite, base)
    glow = base["GlowLight"]
    gradient = RES / godot.res_path(glow.props["texture"], resources)
    px, py = godot.world_pos(glow, base)
    rects = []
    for active in (False, True):
        composite = wall.copy()
        for light_name in ("light1", "light2", "light3"):
            node = base[f"Wall/{light_name}"]
            overlay = sprite_image(resources, node)
            if active:
                r, g, b, a = overlay.split()
                overlay = Image.merge("RGBA", (r, g.point(lambda _: 0), b.point(lambda p: round(p * 0.3)), a))
            lx, ly = godot.world_pos(node, base)
            composite.alpha_composite(overlay, (
                round(lx - wall_x + (wall.width - overlay.width) / 2),
                round(ly - wall_y + (wall.height - overlay.height) / 2),
            ))
        raw_rect = atlas.add(composite)
        _, _, sample = light_profile(glow, gradient, energy_offset=AMBIENT_LEVEL,
                                     color=(1.0, 0.0, 0.3, 1.0) if active else None)
        lit = composite.copy()
        pixels = lit.load()
        for y in range(lit.height):
            for x in range(lit.width):
                r, g, b, a = pixels[x, y]
                if a:
                    rgb = sample(wall_x + x + 0.5 - lit.width / 2 - px,
                                 wall_y + y + 0.5 - lit.height / 2 - py)
                    pixels[x, y] = tuple(min(255, round(c * (1.0 - AMBIENT_LEVEL + add / 255.0)))
                                         for c, add in zip((r, g, b), rgb)) + (a,)
        lit_rect = atlas.add(lit)
        rects.extend((raw_rect, lit_rect))

    world_light = base["WorldLight"]
    wgrad = RES / godot.res_path(world_light.props["texture"], resources)
    rx, ry, _ = light_profile(world_light, wgrad)
    wx, wy = godot.world_pos(world_light, base)
    energy = float(world_light.props["energy"]) + AMBIENT_LEVEL
    idle_c = tuple(map(float, world_light.props["color"][6:-1].split(",")))[:3]
    active_c = (1.0, 0.0, 0.3)
    wmask = int(world_light.props["range_item_cull_mask"])
    return (
        f"constexpr Point CRUSHER_WALL_OFFSET = {float_row((wall_x, wall_y))};\n"
        f"constexpr int crusherRects[] = {row(map(str, rects))}; // idleRaw, idleLit, activeRaw, activeLit\n"
        f"constexpr Point CRUSHER_LIGHT_OFFSET = {float_row((wx, wy))};\n"
        f"constexpr Point CRUSHER_LIGHT_RADIUS = {float_row((rx, ry))};\n"
        f"constexpr unsigned CRUSHER_LIGHT_MASK = {wmask};\n"
        f"constexpr float crusherLightRgb[2][3] = {{\n"
        f"    {float_row(tuple(c * energy for c in idle_c))},\n"
        f"    {float_row(tuple(c * energy for c in active_c))},\n"
        f"}};\n"
    )


def export_vertical_wall_art(atlas, resources, base):
    wall_node = base["Wall"]
    src = sprite_image(resources, wall_node)
    m = re.search(r"Rect2\(([^)]+)\)", wall_node.props["region_rect"])
    rx, ry, rw, rh = map(int, m[1].split(","))
    cropped = src.crop((rx, ry, rx + rw, ry + rh))
    if wall_node.props.get("flip_h") == "true":
        cropped = cropped.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    # Wall has rotation = 1.5708 (+90 deg CW in Godot Y-down coords).
    rotated = cropped.transpose(Image.Transpose.ROTATE_270)
    wall_rect = atlas.add(rotated)

    # PointLight2D on Wall/BigLight uses large_light.tscn (gradient index 1 in sigma1LightSamples).
    light_node = base["Wall/BigLight/PointLight2D"]
    large_exts, _, large_scene = godot.parse(RES / LARGE_LIGHT)
    lprops = {**large_scene["."].props, **light_node.props}
    ltex = RES / godot.res_path(lprops["texture"], large_exts)
    with Image.open(ltex) as lim:
        lw, lh = lim.size
    lscale = float(lprops.get("texture_scale", 1.0))
    lenergy = float(lprops.get("energy", 1.0))
    lr, lg, lb, la = map(float, lprops.get("color", "Color(1, 1, 1, 1)")[6:-1].split(","))
    lpos = world_matrix(light_node, base).point(0, 0)
    lmask = int(lprops.get("range_item_cull_mask", 16))

    big_pos = world_matrix(base["Wall/BigLight"], base).point(0, 0)
    small1_pos = world_matrix(base["Wall/SmallLight"], base).point(0, 0)
    small2_pos = world_matrix(base["Wall/SmallLight2"], base).point(0, 0)
    wall_pos = world_matrix(wall_node, base).point(0, 0)
    return (
        f"constexpr int MOVING_WALL_RECT = {wall_rect};\n"
        f"constexpr Point MOVING_WALL_OFFSET = {float_row(wall_pos)};\n"
        f"constexpr Point MOVING_WALL_BIG_LIGHT_OFFSET = {float_row(big_pos)};\n"
        f"constexpr Point MOVING_WALL_SMALL_LIGHT1_OFFSET = {float_row(small1_pos)};\n"
        f"constexpr Point MOVING_WALL_SMALL_LIGHT2_OFFSET = {float_row(small2_pos)};\n"
        f"constexpr Point MOVING_WALL_POINT_LIGHT_OFFSET = {float_row(lpos)};\n"
        f"constexpr Point MOVING_WALL_POINT_LIGHT_RADIUS = {float_row((lw * lscale / 2, lh * lscale / 2))};\n"
        f"constexpr float movingWallPointLightRgb[3] = {float_row((lr * la * lenergy, lg * la * lenergy, lb * la * lenergy))};\n"
        f"constexpr unsigned MOVING_WALL_POINT_LIGHT_MASK = {lmask};\n"
    )


def export_thin_platform_lights(base):
    small_exts, _, small_scene = godot.parse(RES / SMALL_LIGHT)
    sprops = small_scene["."].props
    stex = RES / godot.res_path(sprops["texture"], small_exts)
    with Image.open(stex) as sim:
        sw, sh = sim.size
    rows_out = []
    for name in ("JetLight", "BackLight"):
        node = base[name]
        props = {**sprops, **node.props}
        px, py = godot.world_pos(node, base)
        sx, sy = godot.vec(node, "scale", (1.0, 1.0))
        tscale = float(props.get("texture_scale", 1.0))
        r, g, b, a = map(float, props.get("color", "Color(1, 1, 1, 1)")[6:-1].split(","))
        # thin_platform_up.gd adds GameManager.ambient_level to all three lights.
        energy = (float(props.get("energy", 1.0)) + AMBIENT_LEVEL) * a
        mask = int(props.get("range_item_cull_mask", 1))
        rows_out.append(row([
            float_row((px, py)),
            float_row((sw * sx * tscale / 2, sh * sy * tscale / 2)),
            float_row((r * energy, g * energy, b * energy)),
            str(mask),
        ]))
    return table("MovingLight", "thinPlatformLights", rows_out)


def export_debris(atlas):
    def parts(prefix, entries):
        for number, x, y, direction in entries:
            with Image.open(RES / f"assets/sprites/{prefix}{number}.png") as image:
                yield row(map(str, (atlas.add(image.convert("RGBA")), x, y, direction)))

    box_offsets = ((1, 10, 5, 1), (2, 5, -10, -1), (3, 15, -15, 1),
                   (4, 10, 0, -1), (5, 3, -20, 1), (6, 14, -5, -1))
    large_offsets = ((1, 10, 5, 1), (2, 5, -10, -1), (3, 15, -15, 1),
                     (1, 10, 0, -1), (5, 3, -20, 1), (4, 14, -5, -1))
    # destroyable_platform.gd _create_broken_parts(0, 0)
    plat_offsets = ((1, 15, 5, 1), (2, -15, -10, -1), (3, 60, -15, 1),
                    (4, -60, 0, -1), (5, 3, -20, 1), (6, 14, -5, -1))
    spike_rects = []
    for num in (1, 3):
        with Image.open(RES / f"assets/sprites/FX/explodingSpikes/spikesBrokenPart{num}.png") as image:
            spike_rects.append(atlas.add(image.convert("RGBA")))
    return (
        table("DebrisPart", "boxParts", parts("Objects/Box/brokenPart", box_offsets))
        + table("DebrisPart", "largeBoxParts", parts("Objects/Box/LBbrokenPart", large_offsets))
        + table("DebrisPart", "destroyablePlatformParts", parts("Objects/Box/brokenPart", plat_offsets))
        + f"constexpr int spikeDebris[] = {row(map(str, spike_rects))};\n"
    )


def export_arena_sand(atlas, nodes):
    """Export FX/FallingSand3 (Desert boss rematch arena pillar sand stream)."""
    blocks = dict(sections((RES / LEVEL).read_text(encoding="utf-8")))
    arena = nodes["FX/FallingSand3"]
    texture = RES / "assets/sprites/Map/DesertLevel/sand.png"
    import_path = particle_resource(blocks, "CompressedTexture2D", arena.props["texture"])["load_path"]
    assert Path(import_path.strip('"')).name.startswith(texture.name + "-")
    with Image.open(texture) as source:
        sprite = source.convert("RGBA")
    alpha = sprite.getchannel("A")
    histogram = alpha.histogram()[1:]
    mean_opacity = sum(i * n for i, n in enumerate(histogram, 1)) / (255 * sum(histogram))
    # Keep the fine grains in RGBA5551 and apply their mean opacity through the ramp tint.
    sprite.putalpha(alpha.point([0] + [255] * 255))
    rect = atlas.add(sprite)

    props = arena.props
    material = particle_resource(blocks, "ParticleProcessMaterial", props["process_material"])
    assert material["emission_shape"] == "3" and "initial_velocity_max" not in material
    extents = tuple(a * b for a, b in zip(particle_values(material["emission_box_extents"]),
                                          particle_values(material["emission_shape_scale"])))
    gx, gravity, gz = particle_values(material["gravity"])
    assert gx == gz == 0
    ramp = particle_ramp(blocks, material["color_ramp"], (1, 1, 1, mean_opacity))
    fields = [
        float_row(godot.world_pos(arena, nodes)),
        float_row(extents[:2]),
        str(rect),
        props["amount"],
        *map(cpp_float, (float(props["lifetime"]), float(props["preprocess"]), gravity)),
        "arenaSandRamp",
        str(len(ramp)),
    ]
    return (
        f"constexpr unsigned char arenaSandRamp[][4] = {{\n{rows(ramp)}\n}};\n"
        f"constexpr SandGrainEmitter arenaSand = {row(fields)};\n"
    )


def rotate_wall_lights(path, animation, _frame, image):
    if path == MOVING_WALL_VERTICAL:
        return image.transpose(Image.Transpose.ROTATE_270)
    return image


def export_gimmicks(tex3ds, exts, nodes, write_header):
    counts = {
        BOX: 14,
        LARGE_BOX: 7,
        FALLING_BLOCK: 20,
        MOVING_WALL_DOWN: 2,
        MOVING_WALL_VERTICAL: 9,
        PLATFORM_FAN: 24,
        THIN_PLATFORM: 6,
        DESTROYABLE_PLATFORM: 1,
        EXPLODING_SPIKES: 10,
        FALL_WARNING: 3,
        PIPE_SMOKE: 6,
        SEARCH_LIGHT: 3,
    }
    placements = {path: instances(exts, nodes, path) for path in counts}
    assert {path: len(items) for path, items in placements.items()} == counts, (
        {path: len(items) for path, items in placements.items()}
    )
    scenes = {path: godot.parse(RES / path) for path in (*counts, MEDIUM_SMOKE)}
    atlas = BossAtlas(512, 512)

    clips = {
        LARGE_BOX: {"default": "LARGE_BOX_ANIM"},
        FALLING_BLOCK: {"default": "FALLING_BLOCK_IDLE", "falling": "FALLING_BLOCK_FALLING"},
        MOVING_WALL_VERTICAL: {
            ("SpriteFrames_4mw2e", "default"): "WALL_BIG_LIGHT",
            ("SpriteFrames_j80ah", "default"): "WALL_SMALL_LIGHT",
        },
        PLATFORM_FAN: {"default": "PLATFORM_FAN_ANIM"},
        THIN_PLATFORM: {
            ("SpriteFrames_b6772", "default"): "THIN_PLATFORM_BODY_ANIM",
            ("SpriteFrames_c72e0", "elevating"): "THIN_JET_ELEVATING",
            ("SpriteFrames_c72e0", "idle"): "THIN_JET_IDLE",
            ("SpriteFrames_c72e0", "startElevating"): "THIN_JET_START",
        },
        FALL_WARNING: {("SpriteFrames_tqvac", "default"): "FALL_WARNING_ANIM"},
        MEDIUM_SMOKE: {"default": "PIPE_SMOKE_ANIM"},
    }
    steps, anims = pack_animations(
        atlas, clips, ticks_per_second=60, cumulative_timing=clips, transform=rotate_wall_lights
    )

    # Box & LargeBox raw, lit and hit art.
    box_exts, _, box_base = scenes[BOX]
    lb_exts, _, lb_base = scenes[LARGE_BOX]
    raw_box = sprite_image(box_exts, box_base["Sprite2D"])
    lit_box = next(bake_box_frames(
        [raw_box], RES, box_base, "Sprite2D", ambient_energy=AMBIENT_LEVEL, ambient_level=AMBIENT_LEVEL
    ))
    box_rects = (atlas.add(raw_box), atlas.add(lit_box), atlas.add(bake_box_hit(raw_box)))

    _, lb_start, lb_count, _ = next(c for c in anims if c[0] == "LARGE_BOX_ANIM")
    lb_raw_frames = [atlas.images[rect] for rect, *_ in steps[lb_start:lb_start + lb_count]]
    lb_lit_frames = list(bake_box_frames(
        lb_raw_frames, RES, lb_base, "AnimatedSprite2D", ambient_energy=AMBIENT_LEVEL, ambient_level=AMBIENT_LEVEL
    ))
    lb_lit_rects = [atlas.add(f) for f in lb_lit_frames]
    lb_hit_rects = [atlas.add(bake_box_hit(f)) for f in lb_raw_frames]

    # FallingBlock lit frames (SelfLight + GlowLight + ambient_level).
    fb_exts, _, fb_base = scenes[FALLING_BLOCK]
    fb_lights = [scene_light(RES, fb_exts, fb_base, n, energy_offset=AMBIENT_LEVEL) for n in ("SelfLight", "GlowLight")]
    fb_lit_tables = []
    for clip_name, out_name in (("FALLING_BLOCK_IDLE", "fallingBlockIdleLitRects"),
                                ("FALLING_BLOCK_FALLING", "fallingBlockFallLitRects")):
        _, st, cnt, _ = next(c for c in anims if c[0] == clip_name)
        raw_frames = [atlas.images[r] for r, *_ in steps[st:st + cnt]]
        lit_frames = list(bake_sprite_frames(raw_frames, fb_base, "AnimatedSprite2D", fb_lights,
                                             ambient_energy=AMBIENT_LEVEL))
        fb_lit_tables.append(f"constexpr int {out_name}[] = {row(str(atlas.add(f)) for f in lit_frames)};\n")

    # ThinPlatform body lit frames (SelfLight + JetLight + ambient_level).
    tp_exts, _, tp_base = scenes[THIN_PLATFORM]
    tp_lights = [scene_light(RES, tp_exts, tp_base, n, energy_offset=AMBIENT_LEVEL) for n in ("SelfLight", "JetLight")]
    _, tp_st, tp_cnt, _ = next(c for c in anims if c[0] == "THIN_PLATFORM_BODY_ANIM")
    tp_raw_frames = [atlas.images[r] for r, *_ in steps[tp_st:tp_st + tp_cnt]]
    tp_lit_frames = list(bake_sprite_frames(tp_raw_frames, tp_base, "Platform", tp_lights,
                                            ambient_energy=AMBIENT_LEVEL))
    tp_lit_rects = [atlas.add(f) for f in tp_lit_frames]

    # DestroyablePlatform raw + lit.
    dp_exts, _, dp_base = scenes[DESTROYABLE_PLATFORM]
    dp_raw = sprite_image(dp_exts, dp_base["Sprite2D"])
    dp_lights = [scene_light(RES, dp_exts, dp_base, "SelfLight", energy_offset=AMBIENT_LEVEL - 0.2)]
    dp_lit = next(bake_sprite_frames([dp_raw], dp_base, "Sprite2D", dp_lights, ambient_energy=AMBIENT_LEVEL))
    dp_rects = (atlas.add(dp_raw), atlas.add(dp_lit))

    # ExplodingSpikes sprite & local damage rect.
    esp_exts, _, esp_base = scenes[EXPLODING_SPIKES]
    spike_rect = atlas.add(sprite_image(esp_exts, esp_base["Sprite2D"]))
    esp_sizes = rect_sizes(RES / EXPLODING_SPIKES)
    esp_shape = esp_base["InstantDeath/Damage/CollisionShape2D"]
    spike_damage = rect_from_matrix(world_matrix(esp_shape, esp_base), esp_sizes[sub_id(esp_shape.props["shape"])])

    # SearchLight smooth LA8 sprite, PointLight2D cones & parallax spawns.
    sl_exts, _, sl_base = scenes[SEARCH_LIGHT]
    spot_rgb = modulation(nodes["Parallax/Background3/SpotLights"])
    sl_code = export_search_light(tex3ds, sl_exts, sl_base, placements[SEARCH_LIGHT], spot_rgb)

    # MovingWallDown (crusher) & MovingWallVertical art.
    mwd_exts, _, mwd_base = scenes[MOVING_WALL_DOWN]
    crusher_art = export_crusher_art(atlas, mwd_exts, mwd_base)
    mwv_exts, _, mwv_base = scenes[MOVING_WALL_VERTICAL]
    mwv_art = export_vertical_wall_art(atlas, mwv_exts, mwv_base)

    # Debris sprites & Desert boss arena falling sand.
    debris_code = export_debris(atlas)
    arena_sand_code = export_arena_sand(atlas, nodes)

    # Pack atlas cleanly with 1-px gutter inside power-of-two bounds.
    atlas.layout(bounds=(atlas.image.width - 1, atlas.image.height - 1))
    width = pow2(max(x + w + 1 for x, _, w, _ in atlas.rects))
    height = pow2(max(y + h + 1 for _, y, _, h in atlas.rects))
    assert width <= atlas.image.width and height <= atlas.image.height
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    export_texture(tex3ds, "sigma1_gimmicks", atlas.image.crop((0, 0, width, height)))

    # MovingWallVertical per-instance data (local solid, kill area, rays in world orientation).
    mwv_sizes = rect_sizes(RES / MOVING_WALL_VERTICAL)
    mwv_col = mwv_base["CollisionShape2D"]
    mwv_col_size = mwv_sizes[sub_id(mwv_col.props["shape"])]
    mwv_area = mwv_base["Area2D/CollisionShape2D"]
    mwv_area_size = mwv_sizes[sub_id(mwv_area.props["shape"])]
    mwv_rows = []
    for n in placements[MOVING_WALL_VERTICAL]:
        mat = world_matrix(n, nodes)
        px, py = mat.point(0, 0)
        rot = float(n.props.get("rotation", 0.0))
        rotated = abs(rot) > 1.5
        # moving_wall_vertical.gd: MoveDirection { DOWN = 0 -> +1, UP = 1 -> -1 }
        direction = -1 if int(n.props.get("move_direction", 0)) == 1 else 1
        # Local solid & kill area relative to (px, py)
        sl, st, sr, sb = rect_from_matrix(mat * world_matrix(mwv_col, mwv_base), mwv_col_size)
        al, at, ar, ab = rect_from_matrix(mat * world_matrix(mwv_area, mwv_base), mwv_area_size)
        rays = []
        for rn in ("RayCastTop", "RayCastBottom", "RayCastMiddle"):
            rnode = mwv_base[rn]
            rm = mat * world_matrix(rnode, mwv_base)
            tx, ty = godot.vec(rnode, "target_position")
            x0, y0 = rm.point(0, 0)
            x1, y1 = rm.point(tx, ty)
            rays.append(ray_row((x0 - px, y0 - py), (x1 - x0, y1 - y0)))
        mwv_rows.append(row([
            float_row((px, py)),
            str(direction),
            str(rotated).lower(),
            float_row((sl - px, st - py, sr - px, sb - py)),
            float_row((al - px, at - py, ar - px, ab - py)),
            *rays,
        ]))

    # ThinPlatform per-instance spawns (direction_type 0 = UP -> -1, 1 = DOWN -> +1).
    tp_rows = []
    for n in placements[THIN_PLATFORM]:
        px, py = godot.world_pos(n, nodes)
        direction = 1 if int(n.props.get("direction_type", 0)) == 1 else -1
        tp_rows.append(row([float_row((px, py)), str(direction)]))

    # FallWarningSymbol tints & shadow offset.
    _, _, warn_base = scenes[FALL_WARNING]
    warn_rgba = [round(float(v) * 255) for v in warn_base["."].props["modulate"][6:-1].split(",")]
    warn_shadow_rgba = [round(float(v) * 255) for v in warn_base["Shadow"].props["modulate"][6:-1].split(",")]
    warn_shadow_off = godot.world_pos(warn_base["Shadow"], warn_base)

    # FallingBlock rays.
    fb_rays = [
        ray_row(godot.world_pos(fb_base[rn], fb_base), godot.vec(fb_base[rn], "target_position"))
        for rn in ("RayCast2D", "RayCast2D2")
    ]
    mwd_floor_ray = ray_row(
        godot.world_pos(mwd_base["RayCastBottom"], mwd_base),
        godot.vec(mwd_base["RayCastBottom"], "target_position"),
    )

    _, _, ps_base = scenes[PIPE_SMOKE]
    _, _, ms_base = scenes[MEDIUM_SMOKE]
    pipe_smoke_y = godot.vec(ms_base["AnimatedSprite2D"], "position")[1]
    pipe_smoke_init = timer_ticks(ps_base, "Timer")

    data = f"""constexpr int ART_WIDTH = {width}, ART_HEIGHT = {height};
enum AnimId {{ {", ".join(name for name, *_ in anims)} }};
constexpr ArtRect artRects[] = {{
{table_rows(atlas.rects)}
}};
constexpr AnimStep animSteps[] = {{
{table_rows(steps)}
}};
"""
    data += table("AnimDef", "anims", (row(map(str, clip[1:])) for clip in anims))
    data += (
        f"constexpr int boxRects[] = {row(map(str, box_rects))}; // raw, lit, hit\n"
        f"constexpr int largeBoxLitRects[] = {row(map(str, lb_lit_rects))};\n"
        f"constexpr int largeBoxHitRects[] = {row(map(str, lb_hit_rects))};\n"
        f"constexpr int LARGE_BOX_START = {initial_ticks(lb_base['AnimatedSprite2D'].props, steps, anims, 'LARGE_BOX_ANIM')};\n"
        f"constexpr collision::Rect BOX_BODY = {float_row(local_shape(BOX, 'CollisionShape2D', box_base))};\n"
        f"constexpr collision::Rect BOX_HURT = {float_row(local_shape(BOX, 'Area2D/CollisionShape2D', box_base))};\n"
        f"constexpr collision::Rect LARGE_BOX_BODY = {float_row(local_shape(LARGE_BOX, 'CollisionShape2D', lb_base))};\n"
        f"constexpr collision::Rect LARGE_BOX_HURT = {float_row(local_shape(LARGE_BOX, 'Area2D/CollisionShape2D', lb_base))};\n"
        + table("Point", "boxSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[BOX]))
        + table("Point", "largeBoxSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[LARGE_BOX]))
        + "".join(fb_lit_tables)
        + f"constexpr collision::Rect FALLING_BLOCK_BODY = {float_row(local_shape(FALLING_BLOCK, 'CollisionShape2D', fb_base))};\n"
        + f"constexpr int FALLING_BLOCK_DELAY = {timer_ticks(fb_base, 'fallTimer')};\n"
        + table("Ray", "fallingBlockRays", fb_rays)
        + table("Point", "fallingBlockSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[FALLING_BLOCK]))
        + crusher_art
        + f"constexpr collision::Rect CRUSHER_BASE = {float_row(local_shape(MOVING_WALL_DOWN, 'CollisionShape2D', mwd_base))};\n"
        + f"constexpr collision::Rect CRUSHER_SHAFT = {float_row(local_shape(MOVING_WALL_DOWN, 'Area2D/CollisionShape2D', mwd_base))};\n"
        + f"constexpr Ray CRUSHER_FLOOR_RAY = {mwd_floor_ray};\n"
        + f"constexpr int CRUSHER_DELAY = {timer_ticks(mwd_base, 'moveTimer')};\n"
        + f"constexpr int CRUSHER_RETURN_DELAY = {timer_ticks(mwd_base, 'returnTimer')};\n"
        + table("Point", "crusherSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[MOVING_WALL_DOWN]))
        + mwv_art
        + f"constexpr int WALL_BIG_LIGHT_START = {initial_ticks(mwv_base['Wall/BigLight'].props, steps, anims, 'WALL_BIG_LIGHT')};\n"
        + f"constexpr int WALL_SMALL_LIGHT1_START = {initial_ticks(mwv_base['Wall/SmallLight'].props, steps, anims, 'WALL_SMALL_LIGHT')};\n"
        + f"constexpr int WALL_SMALL_LIGHT2_START = {initial_ticks(mwv_base['Wall/SmallLight2'].props, steps, anims, 'WALL_SMALL_LIGHT')};\n"
        + table("MovingWallSpawn", "movingWallSpawns", mwv_rows)
        + table("Point", "platformFanSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[PLATFORM_FAN]))
        + f"constexpr int thinPlatformLitRects[] = {row(map(str, tp_lit_rects))};\n"
        + f"constexpr int THIN_PLATFORM_START = {initial_ticks(tp_base['Platform'].props, steps, anims, 'THIN_PLATFORM_BODY_ANIM')};\n"
        + f"constexpr collision::Rect THIN_PLATFORM_BODY = {float_row(local_shape(THIN_PLATFORM, 'CollisionShape2D', tp_base))};\n"
        + f"constexpr Point THIN_PLATFORM_JET_OFFSET = {float_row(godot.world_pos(tp_base['Jet'], tp_base))};\n"
        + export_thin_platform_lights(tp_base)
        + table("ThinPlatformSpawn", "thinPlatformSpawns", tp_rows)
        + f"constexpr int destroyablePlatformRects[] = {row(map(str, dp_rects))}; // raw, lit\n"
        + f"constexpr collision::Rect DESTROYABLE_PLATFORM_BODY = {float_row(local_shape(DESTROYABLE_PLATFORM, 'CollisionShape2D', dp_base))};\n"
        + table("Point", "destroyablePlatformSpawns",
                (float_row(godot.world_pos(n, nodes)) for n in placements[DESTROYABLE_PLATFORM]))
        + f"constexpr int SPIKE_RECT = {spike_rect};\n"
        + f"constexpr collision::Rect EXPLODING_SPIKE_DAMAGE = {float_row(spike_damage)};\n"
        + table("Point", "explodingSpikeSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[EXPLODING_SPIKES]))
        + f"constexpr Point WARNING_SHADOW_OFFSET = {float_row(warn_shadow_off)};\n"
        + f"constexpr unsigned char WARNING_RGBA[] = {row(map(str, warn_rgba))};\n"
        + f"constexpr unsigned char WARNING_SHADOW_RGBA[] = {row(map(str, warn_shadow_rgba))};\n"
        + table("Point", "fallWarningSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[FALL_WARNING]))
        + f"constexpr float PIPE_SMOKE_OFFSET_Y = {cpp_float(pipe_smoke_y)};\n"
        + f"constexpr int PIPE_SMOKE_INITIAL_TICKS = {pipe_smoke_init};\n"
        + table("Point", "pipeSmokeSpawns", (float_row(godot.world_pos(n, nodes)) for n in placements[PIPE_SMOKE]))
        + sl_code
        + debris_code
        + arena_sand_code
    )
    write_header("gimmicks_data", data)
    print(f"Sigma 1 gimmicks: {sum(counts.values())} instances, {len(atlas.rects)} sprites, "
          f"{width}x{height} RGBA5551 ({width * height * 2 // 1024} KiB in RAM)")
