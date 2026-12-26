"""Pack both Velguarder palettes, attacks, and HUD art from Godot."""
import re

from PIL import Image

import audit_godot_stage as godot
from make_swamp_stage_assets import cpp_float
from sigma4_boss_assets import SOURCE, encounter_spawns, export, table_rows, verify_arena_spawn
from make_train_boss_assets import add_image

DIRECTORY = "scenes/Enemies/Velguarder/"
BODY = DIRECTORY + "velguarder.tscn"
HUD = "scenes/Menu/health_bar_boss.tscn"
SMOKE = "scenes/FX/medium_smoke.tscn"
EXPLOSION = "scenes/FX/enemy_explosion.tscn"
HUD_CONTROL = "CanvasLayer/Control"
HUD_PIP = f"HealthBarBoss/{HUD_CONTROL}/oneHealth1"
SCENES = {
    BODY: {"AnimatedSprite2D": "", HUD_PIP: "HUD_"},
    DIRECTORY + "velguarder_fire_shot.tscn": {"AnimatedSprite2D": "FIRE_"},
    DIRECTORY + "velguarder_ice_shot.tscn": {"AnimatedSprite2D": "ICE_"},
    "scenes/Enemies/Fire_Boss/fire_boss_shot_flash.tscn": {".": "FLASH_"},
    SMOKE: {"AnimatedSprite2D": "SMOKE_"},
}
TARGETS = ((106, 44, 202), (150, 79, 238), (188, 133, 250))


def recolor(frame, pairs, tolerance):
    mapped = {}
    for pixel in set(frame.getdata()):
        if pixel[3] == 0:
            continue
        for target, replacement in pairs:
            if sum((v - t) ** 2 for v, t in zip(pixel, target)) ** 0.5 <= tolerance:
                mapped[pixel] = (*replacement, pixel[3])
                break
    result = frame.copy()
    result.putdata([mapped.get(p, p) for p in frame.getdata()])
    return result


def palettes():
    script = (SOURCE / "scripts/Enemies/Velguarder/velguarder.gd").read_text(encoding="utf-8")
    red, blue = script.split("weakness_to_fire = true", 1)
    def rgb(section, name, i):
        return bytes.fromhex(re.search(rf'bodyMat.set_shader_parameter\("{name}_color{i}", Color\("#([0-9a-f]+)"\)', section)[1])
    return [
        list(zip(TARGETS + tuple(rgb(red, "target", i) for i in (3, 4)),
                 [rgb(red, "replace", i) for i in range(5)])),
        list(zip(TARGETS, [rgb(blue, "replace", i) for i in range(3)])),
    ]


def health_hud(atlas):
    exts, _, nodes = godot.parse(SOURCE / HUD)
    frame = nodes[f"{HUD_CONTROL}/emptyHealthBar"]
    pip_nodes = [nodes[f"{HUD_CONTROL}/oneHealth{i}"] for i in range(1, 33)]
    center_x, center_y = godot.vec(frame, "position")
    black = nodes[f"{HUD_CONTROL}/emptyHealthBar/Black"].props
    black_rect = [float(black[f"offset_{key}"]) for key in ("left", "top", "right", "bottom")]
    script = (SOURCE / "scripts/Enemies/Velguarder/velguarder.gd").read_text(encoding="utf-8")
    offsets = [float(x) for x in re.findall(r"health_bar_control\.position\.x = (-?[\d.]+)", script)]
    assert len(offsets) == 2 and offsets[0] > offsets[1], offsets
    top = float(nodes[HUD_CONTROL].props.get("offset_top", 0))
    project = (SOURCE / "project.godot").read_text(encoding="utf-8")
    width = int(re.search(r"window/size/viewport_width=(\d+)", project)[1])

    texture = godot.res_path(frame.props["texture"], exts)
    colors = [((255, 107, 101), (211, 6, 0)), ((87, 90, 255), (0, 43, 151))]
    with Image.open(SOURCE / texture) as src:
        bar = src.convert("RGBA")
    frames = [atlas.add(recolor(bar, list(zip(((248, 248, 248), (136, 136, 136)), palette)), 25.5))
              for palette in colors]
    origins = [(offset + center_x - width, top + center_y) for offset in offsets]
    pip_offsets = [(px - center_x, py - center_y)
                   for px, py in (godot.vec(pip, "position") for pip in pip_nodes)]
    return f"""constexpr int velguarderColoredBars[] = {{ {', '.join(map(str, frames))} }};
constexpr float velguarderHudOrigins[][2] = {{
{table_rows(tuple(map(cpp_float, pos)) for pos in origins)}
}};
constexpr float velguarderHudPips[][2] = {{
{table_rows(tuple(map(cpp_float, pos)) for pos in pip_offsets)}
}};
constexpr float velguarderHudBlack[] = {{ {', '.join(map(cpp_float, black_rect))} }};
"""


def smoke_lighting():
    smoke_exts, _, smoke = godot.parse(SOURCE / SMOKE)
    explosion_exts, _, explosion = godot.parse(SOURCE / EXPLOSION)
    smoke_light, blast_light = smoke["SelfLight"], explosion["SelfLight"]
    light_scene = godot.instance_path(blast_light, explosion_exts).removeprefix("res://")
    base_exts, _, base = godot.parse(SOURCE / light_scene)
    texture = godot.res_path(smoke_light.props["texture"], smoke_exts)
    assert texture == godot.res_path(base["."].props["texture"], base_exts)
    mask = int(smoke["AnimatedSprite2D"].props["light_mask"])
    assert mask & int(blast_light.props["range_item_cull_mask"])
    assert mask & int(smoke_light.props["range_item_cull_mask"])
    assert not (mask & int(explosion["BackLight"].props["range_item_cull_mask"]))
    with Image.open(SOURCE / texture) as gradient:
        assert gradient.width == gradient.height
        radius = gradient.width * 0.5
    smoke_radius = radius * float(smoke_light.props["texture_scale"])
    blast_radius = radius * float(blast_light.props.get("texture_scale", base["."].props.get("texture_scale", 1)))
    smoke_script = (SOURCE / "scripts/FX/medium_smoke.gd").read_text(encoding="utf-8")
    smoke_drop = float(re.search(r"self_light.energy \+= GameManager.ambient_level - ([\d.]+)", smoke_script)[1])
    blast_script = (SOURCE / "scripts/FX/enemy_explosion.gd").read_text(encoding="utf-8")
    assert re.search(r"self_light.energy \+= GameManager.ambient_level\s*$", blast_script, re.M)
    offset = ", ".join(map(cpp_float, godot.vec(smoke_light, "position")))
    return (f"constexpr float sigma4SmokeLightOffset[] = {{ {offset} }};\n"
            f"constexpr float SIGMA4_SMOKE_LIGHT_RADIUS = {cpp_float(smoke_radius)};\n"
            f"constexpr float SIGMA4_SMOKE_LIGHT_BIAS = {cpp_float(float(smoke_light.props['energy']) - smoke_drop)};\n"
            f"constexpr float SIGMA4_BLAST_SELF_LIGHT_RADIUS = {cpp_float(blast_radius)};\n"
            f"constexpr float SIGMA4_BLAST_SELF_LIGHT_BIAS = {cpp_float(float(blast_light.props['energy']))};\n")


def extra(atlas):
    spawns = encounter_spawns("velguarder")
    assert spawns == [(1240, -890), (968, -985)]
    clear = [verify_arena_spawn(x, y, 14) for x, y in spawns]
    source = SOURCE / "assets/sprites/Enemies/velguarder"
    debris = [add_image(atlas, source / f"brokenPart{i}.png") for i in range(1, 5)]
    return (f"constexpr int velguarderSpawns[2][2] = {{\n{table_rows(spawns)}\n}};\n"
            f"constexpr int velguarderEntryClear[] = {{ {', '.join(map(str, clear))} }};\n"
            f"constexpr int velguarderDebris[] = {{ {', '.join(map(str, debris))} }};\n"
            + health_hud(atlas) + smoke_lighting())


if __name__ == "__main__":
    red, blue = palettes()
    _, _, nodes = godot.parse(SOURCE / BODY)
    body_frames = re.fullmatch(r'SubResource\("([^"]+)"\)', nodes["AnimatedSprite2D"].props["sprite_frames"])[1]

    def body_palette(palette):
        def transform(scene, key, _, frame):
            return recolor(frame, palette, 255 * 0.173) if scene == BODY and key[0] == body_frames else frame
        return transform

    export("velguarder", SCENES, "VG_", extra, alternate=body_palette(blue), transform=body_palette(red))
