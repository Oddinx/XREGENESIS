"""Pack Sigma, his cape, projectiles and conversation from the Sigma 4 scene."""
import re

from PIL import Image

import audit_godot_stage as godot
from make_swamp_stage_assets import cpp_float
from sigma4_boss_assets import ROOT, SOURCE, atlas_output, encounter_spawns, export, table_rows, verify_arena_spawn
from make_fire_boss_assets import BossAtlas
from make_train_boss_assets import add_image
from sprite_lighting import bake_sprite_frames, scene_light

DIRECTORY = "scenes/Enemies/Sigma/"
BODY = DIRECTORY + "sigma.tscn"
AIMED = DIRECTORY + "sigma_boss_aimed_shot.tscn"
WAVE = DIRECTORY + "sigma_big_swing_attack.tscn"
CAPE = DIRECTORY + "sigma_cape.tscn"
FLASH = "scenes/Enemies/Space_Boss/space_boss_shot_flash.tscn"
HUD = "scenes/Menu/health_bar_boss.tscn"
DEATH_FX = "scenes/FX/boss_death_fx.tscn"
CONTROL = "CanvasLayer/Control"
SCENES = {
    BODY: {"AnimatedSprite2D": "", "AnimatedSprite2D/SigmaMouth": "MOUTH_"},
    AIMED: {"Shot": "AIMED_"},
    FLASH: {".": "FLASH_"},
    HUD: {f"{CONTROL}/oneHealth1": "HUD_FIRST_", f"{CONTROL}/oneHealth33": "HUD_SECOND_"},
}


def scene_resources(scene):
    _, _, nodes = godot.parse(SOURCE / scene)
    raw = (SOURCE / scene).read_text(encoding="utf-8")
    resources = dict(re.findall(r'\[sub_resource [^\n]*id="([^"]+)"\]\n(.*?)(?=^\[)', raw, re.M | re.S))
    return nodes, resources


def resource(resources, reference):
    return resources[re.fullmatch(r'SubResource\("([^"]+)"\)', reference)[1]]


def property_value(raw, key):
    return re.search(rf'^{re.escape(key)} = ([^\n]+)', raw, re.M)[1]


def values(value):
    return tuple(float(entry) for entry in value[value.index("(") + 1:-1].split(","))


def floats(name, entries):
    return f"constexpr float {name}[] = {{ {', '.join(map(cpp_float, entries))} }};\n"


def shape_rect(name, node, resources):
    shape = resource(resources, node.props["shape"])
    w, h = values(property_value(shape, "size"))
    return floats(name, (*godot.vec(node, "position"), w * 0.5, h * 0.5))


def light_data(scene, path, name):
    exts, _, nodes = godot.parse(SOURCE / scene)
    light = nodes[path]
    texture = godot.res_path(light.props.get("texture"), exts)
    if texture is None:
        template = godot.instance_path(light, exts).removeprefix("res://")
        template_exts, _, template_nodes = godot.parse(SOURCE / template)
        texture = godot.res_path(template_nodes["."].props["texture"], template_exts)
    with Image.open(SOURCE / texture) as image:
        width, height = image.size
    x, y = godot.vec(light, "position")
    r, g, b, a = values(light.props.get("color", "Color(1, 1, 1, 1)"))
    sx, sy = godot.vec(light, "scale", (1, 1))
    scale = float(light.props.get("texture_scale", 1))
    fields = x, y, width * sx * scale * 0.5, height * sy * scale * 0.5, float(light.props["energy"]), r * a, g * a, b * a
    row = ", ".join(map(cpp_float, fields))
    return f"constexpr SigmaEffectLight {name} = {{ {row}, {light.props['range_item_cull_mask']} }};\n"


def ramp_data(name, gradient):
    stops = values(property_value(gradient, "offsets"))
    colors = values(property_value(gradient, "colors"))
    assert len(colors) == len(stops) * 4
    packed = [sum(round(channel * 255) << (8 * i) for i, channel in enumerate(colors[n:n + 4]))
              for n in range(0, len(colors), 4)]
    return floats(f"{name}Stops", stops) + f"constexpr u32 {name}Colors[] = {{ {', '.join(hex(c) + 'u' for c in packed)} }};\n"


def combat_data():
    boss, body_resources = scene_resources(BODY)
    aimed, aimed_resources = scene_resources(AIMED)
    wave, wave_resources = scene_resources(WAVE)
    damage = boss["Damage/CollisionShape2D"]
    shape = resource(body_resources, damage.props["shape"])
    scale_x, scale_y = godot.vec(damage, "scale")
    assert scale_x == scale_y
    radius = float(property_value(shape, "radius")) * scale_x
    half_height = float(property_value(shape, "height")) * scale_y * 0.5
    center_x, center_y = godot.vec(damage, "position")
    assert center_x == 0
    aimed_shape = aimed["Shot/Damage/CollisionShape2D"]
    assert all(abs(v) < 0.00001 for v in godot.world_pos(aimed_shape, aimed))
    r = float(property_value(resource(aimed_resources, aimed_shape.props["shape"]), "radius"))
    start = aimed["Shot"].props
    output = (floats("sigmaDamageCapsule", (center_y, radius, half_height - radius))
              + shape_rect("sigmaGuardBox", boss["ProtectedArea/BlockShotCollision"], body_resources)
              + shape_rect("sigmaSwordBox", boss["AttackArea/AttackCollision"], body_resources)
              + shape_rect("sigmaWaveBox", wave["Damage/CollisionShape2D"], wave_resources)
              + f"constexpr float sigmaAimedRadius = {cpp_float(r)};\n"
              + f"constexpr int sigmaAimedStartFrame = {int(start['frame'])};\n"
              + floats("sigmaAimedStartProgress", (float(start["frame_progress"]),)))

    animation = next(raw for raw in wave_resources.values() if 'resource_name = "default"' in raw)
    tracks = re.findall(r'"times": PackedFloat32Array\(([^)]+)\).*?"values": \[([^]]+)\]', animation, re.S)
    times = [tuple(map(float, time.split(","))) for time, _ in tracks]
    assert len(times) == 2 and times[0] == times[1] and times[0][0] == 0
    cycle = round(float(property_value(animation, "length")) * 60)
    narrow = round(times[0][1] * 60)
    output += f"constexpr int sigmaWaveCycle = {cycle}, sigmaWaveNarrow = {narrow};\n"
    for name, (_, widths) in zip(("Green", "White"), tracks):
        sprite = wave[name]
        texture = resource(wave_resources, sprite.props["texture"])
        gradient = resource(wave_resources, property_value(texture, "gradient"))
        output += floats(f"sigmaWave{name}", (*godot.vec(sprite, "position"),
                         float(property_value(texture, "height")), *map(float, widths.split(","))))
        output += ramp_data(f"sigmaWave{name}", gradient)
    return output


def effect_data():
    _, _, cape = godot.parse(SOURCE / CAPE)
    _, _, flash = godot.parse(SOURCE / FLASH)
    sigma = (SOURCE / "scripts/Enemies/Sigma/sigma.gd").read_text(encoding="utf-8")
    flash_color = re.search(r"flash_color = (Color\([^)]+\))", sigma)[1]
    hit_color = re.search(r"animated_sprite_2d.modulate = (Color\([^)]+\))", sigma)[1]
    flash_script = (SOURCE / "scripts/FX/boss_shot_flash.gd").read_text(encoding="utf-8")
    flash_end = int(re.search(r"if frame == (\d+):", flash_script)[1])
    output = (f"constexpr float sigmaCapeAlpha = {cpp_float(values(cape['Sprite2D'].props['modulate'])[3])};\n"
              + floats("sigmaFlashColor", values(flash_color))
              + floats("sigmaHitModulate", values(hit_color))
              + f"constexpr int sigmaFlashEndFrame = {flash_end};\n"
              + f"constexpr float sigmaFlashStart = {cpp_float(float(flash['.'].props['frame_progress']))};\n"
              + 'struct SigmaEffectLight { float x, y, rx, ry, energy, r, g, b; unsigned mask; };\n')
    for scene, path, name in ((FLASH, "SelfLight", "sigmaFlashSelf"), (FLASH, "WorldLight", "sigmaFlashWorld"),
                              (AIMED, "Shot/SelfLight", "sigmaAimedSelf"), (AIMED, "Shot/WorldLight", "sigmaAimedWorld"),
                              (WAVE, "LargeLight", "sigmaWaveLight")):
        output += light_data(scene, path, name)

    for scene, path, name in ((BODY, "AnimatedSprite2D/DashParticles", "sigmaDashDust"),
                              (BODY, "ChargeParticles", "sigmaChargeDust"),
                              (WAVE, "GPUParticles2D", "sigmaWaveDust")):
        nodes, resources = scene_resources(scene)
        emitter = nodes[path]
        material = resource(resources, emitter.props["process_material"])
        carrier = resource(resources, property_value(material, "color_ramp"))
        output += ramp_data(name, resource(resources, property_value(carrier, "gradient")))
        output += floats(name, (*godot.vec(emitter, "position"), float(emitter.props.get("lifetime", 1)),
                                float(emitter.props["speed_scale"]), float(emitter.props.get("preprocess", 0))))
        output += f"constexpr int {name}Count = {int(emitter.props['amount'])};\n"
        if name == "sigmaDashDust":
            output += floats("sigmaDashDustMotion", (*values(property_value(material, "emission_box_extents"))[:2],
                                                     values(property_value(material, "gravity"))[1],
                                                     float(property_value(material, "scale_min"))))
        elif name == "sigmaChargeDust":
            output += floats("sigmaChargeDustMotion", (*values(property_value(material, "emission_shape_scale"))[:2],
                                                       float(property_value(material, "emission_ring_radius")),
                                                       float(property_value(material, "emission_ring_inner_radius")),
                                                       float(property_value(material, "radial_accel_min")),
                                                       float(property_value(material, "radial_accel_max"))))
        else:
            output += floats("sigmaWaveDustMotion", (*values(property_value(material, "emission_shape_scale"))[:2],
                                                     values(property_value(material, "gravity"))[1]))
    return output


def health_geometry():
    _, _, nodes = godot.parse(SOURCE / HUD)
    control = nodes[CONTROL]
    frame = nodes[f"{CONTROL}/emptyHealthBar"]
    x, y = godot.vec(frame, "position")
    left = float(control.props["offset_left"])
    top = float(control.props.get("offset_top", 0))
    project = (SOURCE / "project.godot").read_text(encoding="utf-8")
    width = int(re.search(r"window/size/viewport_width=(\d+)", project)[1])
    black = nodes[f"{frame.path}/Black"].props
    bounds = (float(black[f"offset_{side}"]) for side in ("left", "top", "right", "bottom"))
    pips = [godot.vec(nodes[f"{CONTROL}/oneHealth{i}"], "position") for i in range(1, 65)]
    rows = table_rows((cpp_float(px - x), cpp_float(py - y)) for px, py in pips)
    return (floats("sigmaHudOrigin", (x + left - width, y + top)) + floats("sigmaHudBlack", bounds)
            + f"constexpr float sigmaHudPips[][2] = {{\n{rows}\n}};\n")


def death_backdrop():
    _, resources = scene_resources("scenes/Levels/sigma4_level.tscn")
    animation, = (raw for raw in resources.values() if 'resource_name = "default"' in raw
                  and 'NodePath("Backgrounds/BossDeathWhite:self_modulate")' in raw)
    start, full, release, clear = values(re.search(r'"times": ([^\n]+),', animation)[1])
    assert start == 0 and full < release < clear
    ticks = ", ".join(str(round(time * 60)) for time in (full, release, clear))
    return f"constexpr int sigmaDeathWhiteTicks[] = {{ {ticks} }};\n"


def death_rays():
    boss, resources = scene_resources(BODY)
    exts, _, _ = godot.parse(SOURCE / BODY)
    effect_ref = boss["BossDeathFx"]
    assert godot.instance_path(effect_ref, exts) == "res://" + DEATH_FX
    fx_exts, _, _ = godot.parse(SOURCE / DEATH_FX)
    nodes, fx_resources = scene_resources(DEATH_FX)
    sprite = nodes["."].props
    animation = resource(resources, effect_ref.props["sprite_frames"])
    frames = re.findall(r'"duration": ([\d.]+),\s*"texture": (SubResource\("[^\"]+"\)|null)', animation)
    assert frames and all(float(duration) == 1.0 for duration, _ in frames)
    assert '"loop": 1' in animation
    fps = float(re.search(r'"speed": ([\d.]+)', animation)[1])
    script = (SOURCE / "scripts/FX/boss_death_fx.gd").read_text(encoding="utf-8")
    acceleration = float(re.search(r"speed_scale \+= delta \* ([\d.]+)", script)[1])
    delay = float(nodes["Timer"].props["wait_time"])
    offset = godot.vec(nodes["."], "offset")
    alpha = values(sprite["modulate"])[3]

    # Keep the rays at their original pixel scale while packing only tiles
    # with coverage in RGBA5551. Each tile retains its offset from the pivot.
    atlas = BossAtlas(512, 512)
    tiles, spans = [], []
    for _, frame in frames:
        start = len(tiles)
        if frame != "null":
            texture = resource(resources, frame)
            path = godot.res_path(property_value(texture, "atlas"), exts)
            x, y, w, h = map(int, values(property_value(texture, "region")))
            with Image.open(SOURCE / path) as source:
                image = source.convert("RGBA").crop((x, y, x + w, y + h))
            coverage = image.getchannel("A").point(lambda opacity: 255 if opacity >= 128 else 0)
            for top in range(0, h, 32):
                for left in range(0, w, 32):
                    box = (left, top, min(left + 32, w), min(top + 32, h))
                    if coverage.crop(box).getbbox() is not None:
                        rect = atlas.add(image.crop(box))
                        tiles.append((rect, round(offset[0] + left - w / 2), round(offset[1] + top - h / 2)))
        spans.append((start, len(tiles)))

    emitter = nodes["GPUParticles2D"].props
    assert int(emitter["amount"]) == 1
    material = resource(fx_resources, emitter["process_material"])
    ramp = resource(fx_resources, property_value(material, "color_ramp"))
    gradient = resource(fx_resources, property_value(ramp, "gradient"))
    particle = add_image(atlas, SOURCE / godot.res_path(emitter["texture"], fx_exts))
    motion = (float(emitter.get("lifetime", 1)), float(emitter["speed_scale"]),
              float(property_value(material, "radial_velocity_min")),
              float(property_value(material, "radial_velocity_max")))
    atlas_output(atlas, "boss_sigma_death_fx")
    return (death_backdrop() + floats("sigmaDeathRayPlayback", (fps, delay, acceleration, alpha))
            + f"constexpr int sigmaDeathHitTicks = {round(float(boss['modTimer'].props['wait_time']) * 60)};\n"
            + f"constexpr int sigmaDeathParticle = {particle};\n"
            + floats("sigmaDeathParticleMotion", motion) + ramp_data("sigmaDeathParticle", gradient)
            + f"constexpr BossRect sigmaDeathRayRects[] = {{\n{table_rows(atlas.rects)}\n}};\n"
            + f"constexpr int sigmaDeathRayTiles[][3] = {{\n{table_rows(tiles)}\n}};\n"
            + f"constexpr int sigmaDeathRayFrames[][2] = {{\n{table_rows(spans)}\n}};\n")


def extra(atlas):
    [(x, y)] = encounter_spawns("sigma")
    assert (x, y) == (1200, -990)
    clear = verify_arena_spawn(x, y, 6)
    source = SOURCE / "assets/sprites/Enemies/sigma"
    cape_exts, _, cape_nodes = godot.parse(SOURCE / CAPE)
    cape = add_image(atlas, SOURCE / godot.res_path(cape_nodes["Sprite2D"].props["texture"], cape_exts))
    body_exts, _, body_nodes = godot.parse(SOURCE / BODY)
    dust = add_image(atlas, SOURCE / godot.res_path(body_nodes["AnimatedSprite2D/DashParticles"].props["texture"], body_exts))
    head = add_image(atlas, source / "sigmaHead.png")
    dialog = (SOURCE / "scripts/Cutscenes/Dialogs/Sigma4_Level/sigma4_sigma.tres").read_text(encoding="utf-8")
    entries = re.findall(r'speaker = "([^"]+)"\s+text = "([^"]+)"', dialog)
    assert len(entries) == 11
    rows = "\n".join(f"    {{ DLG_{speaker.upper()}, LocKey::{key} }},"
                     for speaker, key in entries)
    return f"""constexpr int sigmaSpawn[] = {{ {x}, {y} }};
constexpr int sigmaEntryClear = {clear};
constexpr int sigmaCape = {cape};
constexpr int sigmaHead = {head};
constexpr int sigmaDashDustRect = {dust};
constexpr DialogLine sigmaDialog[] = {{
{rows}
}};
""" + combat_data() + health_geometry() + effect_data() + death_rays()


def body_lighting():
    exts, _, nodes = godot.parse(SOURCE / BODY)
    sprite = "AnimatedSprite2D"
    frames = re.fullmatch(r'SubResource\("([^"]+)"\)', nodes[sprite].props["sprite_frames"])[1]
    stage = (ROOT / "generated/sigma4_lights.h").read_text(encoding="utf-8")
    entry = float(re.search(r"SIGMA4_ENTRY_AMBIENT = ([\d.]+)f", stage)[1])
    blackout = float(re.search(r"SIGMA4_FADE_DOWN_LIMIT = ([\d.]+)f", stage)[1])
    script = (SOURCE / "scripts/Enemies/Sigma/sigma.gd").read_text(encoding="utf-8")
    self_drop = float(re.search(r"self_light.energy -= ([\d.]+)", script)[1])
    body_lights = [scene_light(SOURCE, exts, nodes, "SelfLight", energy_offset=entry - self_drop),
                   scene_light(SOURCE, exts, nodes, f"{sprite}/SelfLight")]
    cape_lights = body_lights + [scene_light(SOURCE, exts, nodes, f"{sprite}/{name}")
                                 for name in ("HeadLight", "KneeLight", "KneeLight2")]
    sword_positions = {
        name: (-float(x), float(y))
        for name, x, y in re.findall(
            r'animation == "(\w+)":\s+sword_light.position = Vector2\((-?\d+) \* direction, (-?\d+)\)',
            script)
    }
    # The source cels face left (direction = -1). The result mirrors with the sprite.
    energy = float(re.search(r"sword_light.energy = ([\d.]+)", script)[1])
    sword_mask, _, sword_sample = scene_light(SOURCE, exts, nodes, f"{sprite}/SwordLight",
                                             energy_offset=energy)
    combat_ambient = float(re.search(r"SIGMA4_FADE_UP_LIMIT = ([\d.]+)f", stage)[1])

    def transform(scene, key, _, frame):
        if scene != BODY or key[0] != frames:
            return frame
        animation = key[1]
        if animation == "wearCape":
            return next(bake_sprite_frames((frame,), nodes, sprite, cape_lights, ambient_energy=blackout))
        lights = body_lights
        if animation in sword_positions:
            lights = body_lights + [(sword_mask, sword_positions[animation], sword_sample)]
        return next(bake_sprite_frames((frame,), nodes, sprite, lights, ambient_energy=combat_ambient))

    return transform


if __name__ == "__main__":
    export("sigma", SCENES, "SG_", extra, alternate=body_lighting(), padding=1)
