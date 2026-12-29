"""Export the original Stage Select board, sprite cels and navigation tables."""
import csv
import re
import unicodedata

from PIL import Image, ImageEnhance
import audit_godot_stage as godot
from loc_arabic import clusters
from make_fx_assets import parse_scene
from make_gameplay_assets import sections
from make_loc_assets import LANGUAGES
from make_menu_assets import ROOT, SOURCE, BossAtlas, BOSSES, load
from make_stage_assets import find_devkitpro, find_tex3ds
from make_water_stage_assets import export_texture
from text_style_assets import bitmap_font, line_glyphs, shade_glyphs, text_style

RES = ROOT.parent / "Regenesisresources"
SCENE = RES / "scenes/Menu/stage_select.tscn"
SCRIPT = RES / "scripts/Menu/stage_select.gd"
DESCRIPTIONS = [stem for _, stem, _, _ in BOSSES] + [f"Fortress{i}" for i in range(1, 5)]


def description_rows(font, lang, text, width, depth):
    for line in text.split("\n"):
        remaining = clusters(line)
        while True:
            advance, glyphs = line_glyphs(font, lang, "".join(remaining))
            if advance + depth <= width:
                yield advance, glyphs, True
                break
            end = len(remaining) - 1
            while line_glyphs(font, lang, "".join(remaining[:end]).rstrip())[0] + depth > width:
                end -= 1
            assert end > 0, (lang, line)
            split = max((i for i in range(1, end + 1)
                         if i < len(remaining) and remaining[i].isspace()), default=end)
            yield (*line_glyphs(font, lang, "".join(remaining[:split]).rstrip()), False)
            remaining = clusters("".join(remaining[split:]).lstrip())


def descriptions(label, control, font, top_spacing, style, atlas):
    def offset(props, side):
        return round(float(props[f"offset_{side}"]))

    x = offset(control, "left") + offset(label, "left")
    y = offset(control, "top") + offset(label, "top")
    width = offset(label, "right") - offset(label, "left")
    height = offset(label, "bottom") - offset(label, "top")
    ascent, descent = font.getmetrics()
    stride = ascent + descent + top_spacing + int(label["theme_override_constants/line_separation"])
    depth = style[2]
    descriptions_by_name = {}
    with (RES / "translations/translations.csv").open(encoding="utf-8-sig", newline="") as source:
        for row in csv.DictReader(source):
            if row["key"].startswith("stageSelectDescription"):
                descriptions_by_name[row["key"]] = row

    spans = []
    placements = []
    glyph_rects = {}
    for lang in LANGUAGES:
        language_spans = []
        for name in DESCRIPTIONS:
            row = descriptions_by_name["stageSelectDescription" + name]
            text = unicodedata.normalize("NFC", row[lang] or row["en"])
            lines = list(description_rows(font, lang, text, width, depth))
            first = len(placements)
            base = ascent + top_spacing
            bottom = max(gy + mask.height + 1 for _, glyphs, _ in lines for mask, _, gy in glyphs)
            step = min(stride, (height - base - bottom) // max(1, len(lines) - 1))
            assert step >= bottom, (lang, name, step, bottom)
            for i, (advance, glyphs, newline) in enumerate(lines):
                left = width - advance - depth if lang == "ar" else 0
                if lang == "ar":
                    glyphs = reversed(glyphs)
                for mask, gx, gy in glyphs:
                    if not mask.width:
                        placements.append((0, 0, 0))
                        continue
                    key = mask.size, mask.tobytes()
                    if key not in glyph_rects:
                        size = (mask.width + 1 + max(depth, 1), mask.height + 2)
                        # The scene has zero shear. Its outline samples the
                        # same mask as the relief, without extending it.
                        image = shade_glyphs([(mask, 1, 1)], size, *style, outline_radius=0)
                        glyph_rects[key] = atlas.add(image)
                    position = left + gx - 1, base + i * step + gy - 1
                    assert all(-128 <= n < 128 for n in (x + position[0], y + position[1]))
                    assert -3 <= position[0] and position[0] + mask.width + 1 + max(depth, 1) <= width + 3
                    assert 0 <= position[1] and position[1] + mask.height + 2 <= height
                    placements.append((glyph_rects[key] + 1, x + position[0], y + position[1]))
                if newline and i + 1 < len(lines):
                    placements.append((0, 0, 0))
            language_spans.append((first, len(placements) - first))
        spans.append(language_spans)
    return spans, placements


def main():
    ext, _, nodes = godot.parse(SCENE)
    script = SCRIPT.read_text(encoding="utf-8")
    atlas = BossAtlas(1024, 512)
    rects = {}

    def put(name, picture, brightness=1.0):
        rects[name] = atlas.add(ImageEnhance.Brightness(picture).enhance(brightness))

    def texture(path):
        return load(RES / godot.res_path(nodes[path].props["texture"], ext))

    def find_clip(path, name):
        resource = nodes[path].props["sprite_frames"].split('"')[1]
        return next(a for a in parse_scene(SCENE, resource)["animations"] if a["name"] == name)

    def animation(path, name="default"):
        clip = find_clip(path, name)
        sheet = load(RES / clip["texture"].removeprefix("res://"))
        return [sheet.crop((f["x"], f["y"], f["x"]+f["w"], f["y"]+f["h"])) for f in clip["frames"]]

    def cels(prefix, frames, brightness=1.0):
        for i, frame in enumerate(frames):
            put(f"{prefix}{i}", frame, brightness)

    def loop(prefix, path, name="default", brightness=1.0):
        clip = find_clip(path, name)
        assert clip["loop"] and all(frame["duration"] == 1 for frame in clip["frames"])
        frames = animation(path, name)
        cels(prefix, frames, brightness)
        return f"{{ {prefix}0, {len(frames)}, {int(clip['speed'])} }}"

    def point(path):
        x, y = godot.world_pos(nodes[path], nodes)
        return f"{{ {round(x)}, {round(y)} }}"

    def opacity(path, property_name):
        return float(nodes[path].props[property_name].split(",")[-1].rstrip(")"))

    def place(board, path, picture):
        x, y = godot.world_pos(nodes[path], nodes)
        board.alpha_composite(picture, (round(board.width/2 + x - picture.width/2),
                                        round(board.height/2 + y - picture.height/2)))

    board = Image.new("RGBA", (384, 216))
    place(board, "Background", texture("Background"))
    put("Backdrop", board, 0.78)
    background_path = "MovingBackgroundParallax/MovingBackground"
    background_frames = animation(background_path)
    cels("BackgroundTile", background_frames, 0.78)
    panel = Image.new("RGBA", (280, 208))
    place(panel, "MainSelection/Main", texture("MainSelection/Main"))
    put("Board", panel, 0.76)
    map_path = "MainSelection/Main/AnimatedSprite2D"
    screen_path = "MainSelection/ScreenFX"
    edge_path = "MainSelection/ScreenEdge"
    map_clip = loop("Map", map_path, brightness=0.76)
    screen_clip = loop("ScreenFx", screen_path)
    put("ScreenEdge", texture(edge_path))
    put("Frame", texture("MainSelection/Frame"), 0.8)
    portraits = ["MainSelection/" + stem + "BossAnim" for _, stem, _, _ in BOSSES]
    cels("Portrait", [animation(path)[0] for path in portraits], 0.88)
    completed = [loop("Completed" + stem, path, "completed", 0.88)
                 for (_, stem, _, _), path in zip(BOSSES, portraits)]
    noise_paths = [f"MainSelection/StaticSprites/Static{i}" for i in (1, 2, 3, 4, 5, 8, 7, 6)]
    noise_clip = loop("Noise", noise_paths[0], brightness=0.72)
    assert all(nodes[path].props["sprite_frames"] == nodes[noise_paths[0]].props["sprite_frames"]
               for path in noise_paths)
    cels("Cursor", animation("MainSelection/Selector"))
    cels("FortressCursor", animation("MainSelection/Selector", "panel"))
    cels("Fortress", animation("SidePanel1"), 0.76)
    put("FortressInfo", texture("MainSelection/Main/MaverickLogo"), 0.76)
    cels("Pin", animation("MainSelection/PinPoint"))
    for i in range(10):
        put(f"Digit{i}", load(SOURCE / f"StageSelect/Numbers/{i}.png"), 0.83)
    label_path = "Text/StageInfoLabelControl/StageInfoLabel"
    label = nodes[label_path].props
    control = nodes[nodes[label_path].parent].props
    font_config = (RES / godot.res_path(label["theme_override_fonts/normal_font"], ext)).read_text(encoding="utf-8")
    font_path = re.search(r'path="res://([^"]+\.ttf)"', font_config)[1]
    font = bitmap_font(RES / font_path, int(label["theme_override_font_sizes/normal_font_size"]))
    top_spacing = int(re.search(r"spacing_top = (\d+)", font_config)[1])
    style = text_style(label, dict(sections(SCENE.read_text(encoding="utf-8"))))
    spans, placements = descriptions(label, control, font, top_spacing, style, atlas)
    assert len(placements) <= 65535 and len(atlas.rects) <= 65535

    atlas.layout(bounds=(1024, 512), padding=1)
    for x, y, w, h in atlas.rects:
        assert 0 < x < x+w < 1024 and 0 < y < y+h < 512
    export_texture(find_tex3ds(find_devkitpro()), "stage_select", atlas.image)

    def points(prefix, count, default):
        found = {int(i): (int(x), int(y)) for i,x,y in
                 re.findall(rf"var {prefix}(\d+)(?:Pos)? = Vector2\((-?\d+), (-?\d+)\)", script)}
        return ", ".join(f"{{ {x}, {y} }}" for x,y in (found.get(i, default) for i in range(count)))

    def moves(direction, unlocked):
        body = script.split(f"func _{direction}_pressed():")[1].split("\nfunc ")[0]
        cases = re.split(r"\n\t\t\t(\d+):", body)
        result = list(range(13))
        for slot, code in zip(cases[1::2], cases[2::2]):
            choices = re.findall(r"menu_position = (\d+)", code)
            assert 1 <= len(choices) <= 2
            result[int(slot)] = int(choices[0 if unlocked else -1])
        assert unlocked or 12 not in result[:12]
        return "{ " + ", ".join(map(str, result)) + " }"

    names = ", ".join(rects)
    indices = {index: i for i, index in reversed(list(enumerate(rects.values())))}
    packed = list(rects.values())
    for index in range(len(atlas.rects)):
        if index not in indices:
            indices[index] = len(packed)
            packed.append(index)
    rows = "".join("    { %d, %d, %d, %d },\n" % atlas.rects[index] for index in packed)
    glyphs = "".join("    { %d, %d, %d },\n" % (indices[glyph - 1] + 1 if glyph else 0, x, y)
                     for glyph, x, y in placements)
    info = "".join("    { " + ", ".join("{ %d, %d }" % span for span in language) + " },\n"
                   for language in spans)
    noise_alpha = ", ".join(f"{opacity(path, 'self_modulate')}f" for path in noise_paths)
    nav = [moves(d, unlocked) for unlocked in (False, True) for d in ("left", "right", "up", "down")]
    (ROOT / "generated/stage_select_data.h").write_text(
        "// Generated by make_stage_select_assets.py.\n#pragma once\n"
        f"enum Sprite {{ {names} }};\nconstexpr sigma4::BossRect RECTS[] = {{\n{rows}}};\n"
        f"constexpr Point SLOTS[] = {{ {points('slot', 13, (0, 0))} }};\n"
        f"constexpr Point PINS[] = {{ {points('pinPointPos', 13, (400, 0))} }};\n"
        f"enum Description {{ {', '.join('Info' + name for name in DESCRIPTIONS)} }};\n"
        f"constexpr GlyphSpan INFO_SPANS[][{len(DESCRIPTIONS)}] = {{\n{info}}};\n"
        f"constexpr GlyphPlacement INFO_GLYPHS[] = {{\n{glyphs}}};\n"
        f"constexpr Point PORTRAITS[] = {{ {', '.join(map(point, portraits))} }};\n"
        f"constexpr Point NOISE_POS[] = {{ {', '.join(map(point, noise_paths))} }};\n"
        f"constexpr float NOISE_ALPHA[] = {{ {noise_alpha} }};\n"
        f"constexpr Animation COMPLETED[] = {{ {', '.join(completed)} }};\n"
        f"constexpr Animation NOISE = {noise_clip};\n"
        f"constexpr Animation MAP = {map_clip};\n"
        f"constexpr Animation SCREEN_FX = {screen_clip};\n"
        f"constexpr Point MAP_POS = {point(map_path)};\n"
        f"constexpr Point SCREEN_POS = {point(screen_path)};\n"
        f"constexpr Point EDGE_POS = {point(edge_path)};\n"
        f"constexpr float SCREEN_ALPHA = {opacity(screen_path, 'modulate')}f;\n"
        f"constexpr float EDGE_ALPHA = {opacity(edge_path, 'modulate')}f;\n"
        f"constexpr int BACKGROUND_CELS = {len(background_frames)};\n"
        f"constexpr int BACKGROUND_FPS = {int(find_clip(background_path, 'default')['speed'])};\n"
        f"constexpr float BACKGROUND_RADIUS = {re.search(r'var radius = ([0-9.]+)', script)[1]}f;\n"
        f"constexpr float BACKGROUND_SPEED = {re.search(r'var backgroundSpeed = ([0-9.]+)', script)[1]}f;\n"
        f"constexpr int INFO_CPS = {int(float(re.search(r'characters_per_second: = ([0-9.]+)', script)[1]))};\n"
        "constexpr int MOVES[2][4][13] = {\n"
        + "    { " + ", ".join(nav[:4]) + " },\n    { " + ", ".join(nav[4:]) + " },\n};\n",
        encoding="utf-8")


if __name__ == "__main__":
    main()
