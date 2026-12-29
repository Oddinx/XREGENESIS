"""Pack results_menu.tscn and the shared save_load.tscn indicator for 3DS."""
import csv
import re
import unicodedata
from collections import Counter
from functools import lru_cache

from PIL import Image

import audit_godot_stage as godot
from extract_player_sprites import parse_sprite_frames_section, split_sections
from godot_timeline import numbers
from loc_arabic import clusters
from make_fire_boss_assets import BossAtlas
from make_game_ending_assets import table
from make_gameplay_assets import sections
from make_loc_assets import LANGUAGES, read_catalogue
from make_save_slots_assets import label_style, position, size
from make_sigma_boss_assets import scene_resources
from make_stage_assets import find_devkitpro, find_tex3ds
from make_train_boss_assets import add_image
from make_water_stage_assets import export_texture
from sigma4_boss_assets import ROOT, SOURCE, atlas_output, frames_for, sprite_set
from text_style_assets import line_glyphs, shade_glyphs, text_style

SCENE = 'scenes/Menu/results_menu.tscn'
SAVE_SCENE = 'scenes/Menu/save_load.tscn'
STAGES = ('Intro', 'Fire', 'Swamp', 'Snow', 'Desert', 'Train', 'Air', 'Water',
          'Space', 'Sigma1', 'Sigma2', 'Sigma3')
ROWS = ('MissionSuccess', 'ClearTime', 'Enemy', 'Damage', 'Retry', 'Total', 'Rank', 'CodeName')
DIGITS = '0123456789:p'
RANKS = ('S', 'A', 'B', 'C', 'D', 'F')
CODE_KEYS = ('rankLegend', 'rankElite', 'rankHunter', 'rankRookie', 'rankCadet', 'rankTrainee')
ROWS_WITH_COUNTS = {'ClearTime', 'Enemy', 'Damage', 'Retry'}
CHOICES = ('Text/Selections/Save', 'Text/Selections/Retry')
CHOICE_KEYS = ('resultsSave', 'resultsRetryStage')


def translations():
    catalogue = read_catalogue()
    with (SOURCE / 'translations/translations.csv').open(encoding='utf-8-sig', newline='') as file:
        for row in csv.DictReader(file):
            if row['key'].startswith('results'):
                # The scene's font fallbacks can draw the original accents.
                catalogue[row['key']] = tuple(
                    unicodedata.normalize('NFC', (row[lang] or row['en']).replace('\r\n', '\n').replace('\r', '\n'))
                    for lang in LANGUAGES)
    return catalogue


def line_layout(font, lang, text):
    width, glyphs = line_glyphs(font, lang, text)
    return width, [(mask, x, y) for mask, x, y in glyphs if mask.width]


def wrap_lines(font, lang, text, width, depth):
    for line in text.split('\n'):
        characters = clusters(line)
        while True:
            layout = line_layout(font, lang, ''.join(characters))
            if layout[0] + 2 + depth <= width:
                yield layout
                break
            end = len(characters) - 1
            while end > 0 and line_layout(font, lang, ''.join(characters[:end]).rstrip())[0] + 2 + depth > width:
                end -= 1
            assert end > 0, (lang, line, width)
            word_break = max((i for i in range(1, end + 1) if characters[i].isspace()), default=end)
            yield line_layout(font, lang, ''.join(characters[:word_break]).rstrip())
            characters = clusters(''.join(characters[word_break:]).lstrip())


def shaded_image(masks, style, color):
    stops, bands, depth = style
    x = min(x for _, x, _ in masks) - 1
    y = min(y for _, _, y in masks) - 1
    right = max(gx + mask.width for mask, gx, _ in masks) + max(1, depth)
    bottom = max(gy + mask.height for mask, _, gy in masks) + 1
    tinted = [tuple(round(a * b / 255) for a, b in zip(band, color)) for band in bands]
    image = shade_glyphs([(mask, gx - x, gy - y) for mask, gx, gy in masks],
                         (right - x, bottom - y), stops, tinted, depth)
    return image, x, y


def title_art(reference, masks):
    ink = shaded_image(masks, ((0,), [(255, 255, 255, 255)], 1), (255, 255, 255, 255))[0]
    ink = ink.resize((min(188, ink.width * 2), reference.height), Image.Resampling.NEAREST)
    for y in range(ink.height):
        palette = Counter(pixel for pixel in reference.crop((0, y, reference.width, y + 1)).getdata()
                          if pixel[3] == 255)
        ink.paste(palette.most_common(1)[0][0], (0, y, ink.width, y + 1),
                  ink.getchannel('R').crop((0, y, ink.width, y + 1)))
    return ink


def initializer(value):
    if isinstance(value, int):
        return str(value)
    return '{ ' + ', '.join(map(initializer, value)) + ' }'


def animation(atlas, scene, node, prefix):
    wanted, poses, specs = sprite_set({scene: {node: prefix}}, prefix)
    steps, clips = frames_for(atlas, wanted, specs)
    (_, start, count, loop), = clips
    assert start == 0 and count == len(steps)
    yield table(f'BossStep {prefix}Steps[]', steps)
    yield table(f'BossClip {prefix}Clips[]', [(start, count, loop)])
    yield table(f'BossPose {prefix}Poses[]', list(poses.values()))


def results_assets():
    atlas = BossAtlas(1024, 512)
    exts, _, _ = godot.parse(SOURCE / SCENE)
    nodes, resources = scene_resources(SCENE)
    for node, name in (('ParallaxBackground/Background', 'Background'), ('Frame', 'Frame')):
        sprite = nodes[node]
        index = add_image(atlas, SOURCE / godot.res_path(sprite.props['texture'], exts))
        yield table(f'ResultsImage results{name}[1]', [(index, *position(nodes, node))])
    background = nodes['ParallaxBackground']
    repeat = tuple(map(int, godot.vec(background, 'repeat_size')))
    assert atlas.images[0].size == repeat
    yield table('ResultsPoint resultsParallax[2]', [repeat, tuple(map(int, godot.vec(background, 'autoscroll')))])
    tint = [str(round(value * 255)) for value in numbers(nodes['ParallaxBackground/Background'].props['modulate'])[:3]]
    yield f'constexpr int resultsBackgroundTint[] = {{ {", ".join(tint)} }};\n'
    first_arrow = len(atlas.images)
    yield from animation(atlas, SCENE, 'SelectorLeft', 'resultsArrow')
    yield table('ResultsPoint resultsRightArrow[1]', [position(nodes, 'SelectorRight')])

    styles = dict(sections((SOURCE / SCENE).read_text(encoding='utf-8')))
    @lru_cache(maxsize=None)
    def label_info(path):
        node = nodes[path]
        font, top, bottom, color, _ = label_style(node, resources, exts)
        x, y = position(nodes, path)
        w, h = size(node)
        ascent, descent = font.getmetrics()
        height = ascent + descent + top + bottom
        centered = node.props.get('horizontal_alignment') == '1'
        middle = node.props.get('vertical_alignment') == '1'
        baseline = y + top + ascent + ((h - height) // 2 if middle else 0)
        return font, text_style(node.props, styles), color, x + (w / 2 if centered else 0), baseline, height, centered

    def add_label(path, value, lang='en', *, color=None, width=None, span=None):
        font, style, normal, x, baseline, height, centered = label_info(path)
        lines = (list(wrap_lines(font, lang, value, width, style[2])) if width
                 else [line_layout(font, lang, line) for line in value.split('\n')])
        pitch = height + int(nodes[path].props.get('theme_override_constants/line_spacing', 3))
        if span and len(lines) > 1:
            # Only compress spacing when a translated label needs an extra line inside the panel.
            ink = [(i, min(gy for _, _, gy in glyphs), max(gy + mask.height for mask, _, gy in glyphs))
                   for i, (_, glyphs) in enumerate(lines) if glyphs]
            pitch = min(pitch, min((span[1] - span[0] - 2 - (bottom - top)) // (j - i)
                                   for i, top, _ in ink for j, _, bottom in ink if j > i)
                        if len(ink) > 1 else pitch)
            assert all((j - i) * pitch + top >= bottom for i, _, bottom in ink for j, top, _ in ink if j > i), (
                lang, path, value, span)
        masks = [(mask, round(x - advance / 2 if centered else x) + gx,
                  baseline + (i * pitch - (len(lines) - 1) * pitch // 2) + gy)
                 for i, (advance, glyphs) in enumerate(lines) for mask, gx, gy in glyphs]
        image, left, top = shaded_image(masks, style, color or normal)
        if span:
            assert image.height <= span[1] - span[0], (lang, path, value, image.height, span)
            top = max(span[0], min(top, span[1] - image.height))
        if width:
            edge = round(x - width / 2 if centered else x) - int(not centered)
            assert edge <= left and left + image.width <= edge + width, (lang, path, value, left, image.width)
        return atlas.add(image), left, top

    title = nodes['Results']
    title_index = add_image(atlas, SOURCE / godot.res_path(title.props['texture'], exts))
    reference = atlas.images[title_index]
    title_x, title_y = position(nodes, 'Results')
    level_path = 'Text/LevelName/LevelName'
    alias_path = 'Text/CodeName/Value'
    catalogue = translations()
    # The script changes the font colours and puts the selectors 13 pixels lower on Retry.
    script = (SOURCE / godot.res_path(nodes['.'].props['script'], exts)).read_text(encoding='utf-8')
    colors = [tuple(round(float(channel) * 255) for channel in rgba.split(','))
              for rgba in re.findall(r'add_theme_color_override\("font_color", Color\(([^)]+)\)\)', script)]
    save_blue, retry_gold, save_gold, retry_blue = colors
    arrow_width = atlas.images[first_arrow].width
    choice_width = 2 * position(nodes, 'SelectorRight')[0] - arrow_width - 2
    rows = []
    for i, lang in enumerate(LANGUAGES):
        def value(key):
            return catalogue[key][i]

        # Only English has original title sprite art. Keep localized titles on the same gold ramp.
        if lang == 'en':
            localized_title = title_index, title_x - reference.width // 2, title_y - reference.height // 2
        else:
            _, masks = line_layout(label_info(level_path)[0], lang, value('results'))
            art = title_art(reference, masks)
            localized_title = atlas.add(art), title_x - art.width // 2, title_y - art.height // 2
        labels = []
        for row in ROWS:
            path = f'Text/{row}/{row}'
            next_column = 8 if row in ROWS_WITH_COUNTS else (58 if row in ROWS[:6] else 2)
            # The long Russian time label wraps between the mission and enemy rows.
            span = (-45, -28) if row == 'ClearTime' else None
            labels.append(add_label(path, value('results' + ('Code' if row == 'CodeName' else row)), lang,
                                    width=next_column - position(nodes, path)[0], span=span))
        stages = [add_label(level_path, value(f'results{stage}Level'), lang, width=size(nodes[level_path])[0],
                            span=(-70, -53)) for stage in STAGES]
        aliases = [add_label(alias_path, value(key), lang, width=size(nodes[alias_path])[0],
                             span=(39, 54)) for key in CODE_KEYS]
        selected, unselected = (
            [add_label(path, value(key), lang, color=tint, width=choice_width, span=span)
             for path, key, tint, span in zip(CHOICES, CHOICE_KEYS, tints, ((63, 79), (79, 92)))]
            for tints in ((save_gold, retry_gold), (save_blue, retry_blue)))
        status = [add_label(CHOICES[0], value(key), lang, color=save_gold, width=choice_width, span=(63, 79))
                  for key in ('saving', 'saveFailed')]
        rows.append(initializer((localized_title, stages, labels, aliases, selected, unselected, status)))
    yield 'constexpr LocalizedResults resultsLocalized[] = {\n    ' + ',\n    '.join(rows) + '\n};\n'
    yield table('ResultsImage resultsRanks[]', [add_label('Text/Rank/Value', rank) for rank in RANKS])

    points = [f'Text/{row}/Value' for row in ROWS[:6]]
    counts = ['Text/ClearTime/Time', 'Text/Enemy/Count', 'Text/Damage/Amount', 'Text/Retry/Count']

    def anchors(paths):
        return [(int(label_info(path)[3]), label_info(path)[4]) for path in paths]

    yield table('ResultsPoint resultsPointOrigins[]', anchors(points))
    yield table('ResultsPoint resultsCountOrigins[]', anchors(counts))
    font, style, color, *_ = label_info(points[0])
    assert all(label_info(path)[1:3] == (style, color) for path in points + counts)
    digits = []
    for value in DIGITS:
        advance, masks = line_layout(font, 'en', value)
        image, x, y = shaded_image(masks, style, color)
        digits.append((atlas.add(image), x, y, advance))
    yield table('ResultsGlyph resultsGlyphs[]', digits)

    goal_pattern = r'"(\w+)Level":\s*\{\s*"time": (\d+),\s*"enemy": (\d+),\s*"damage": (\d+)'
    goals = {name: (time, enemy, damage) for name, time, enemy, damage in re.findall(goal_pattern, script)}
    assert set(goals) == set(STAGES)
    yield table('ResultsGoal resultsGoals[]', [goals[stage] for stage in STAGES])

    atlas_output(atlas, 'results_menu')
    yield table('BossRect resultsRects[]', atlas.rects)


def save_indicator_assets():
    atlas = BossAtlas(64, 64)
    yield from animation(atlas, SAVE_SCENE, 'CanvasLayer/SaveIcon', 'saveIcon')
    atlas.layout(bounds=(63, 63))
    assert all(0 <= x < x + w < 64 and 0 <= y < y + h < 64 for x, y, w, h in atlas.rects)
    export_texture(find_tex3ds(find_devkitpro()), 'save_icon', atlas.image.crop((0, 0, 64, 64)))
    yield table('BossRect saveIconRects[]', atlas.rects)


def respawn_assets():
    ready = SOURCE / 'resources/Dialog/readyAnimation.tres'
    exts, _, _ = godot.parse(ready)
    atlas_text, separator, animation_text = ready.read_text(encoding='utf-8').partition('\n[resource]\n')
    assert separator
    rects = {}
    for section in split_sections(atlas_text):
        match = re.search(r'type="AtlasTexture" id="([^"]+)"', section['header'])
        if match:
            region = next(line for line in section['lines'] if line.startswith('region = '))
            rects[match[1]] = tuple(map(int, numbers(region)))
    clip, = parse_sprite_frames_section({'lines': animation_text.splitlines()})
    nodes = godot.parse(SOURCE / 'scenes/FX/teleport.tscn')
    beam = nodes[2]['Sprite2D']
    width, height = 128, 128
    atlas = BossAtlas(width, height)
    ready_texture, = (path for kind, path in exts.values() if kind == 'Texture2D')
    with Image.open(SOURCE / ready_texture.removeprefix('res://')) as image:
        indices = {name: atlas.add(image.crop((x, y, x + w, y + h)).convert('RGBA'))
                   for name, (x, y, w, h) in rects.items()}
    with Image.open(SOURCE / godot.res_path(beam.props['texture'], nodes[0])) as image:
        beam_index = atlas.add(image.convert('RGBA'))
    atlas.layout(bounds=(width, height), padding=1)
    steps = []
    duration = 0.0
    for frame in clip['frames']:
        duration += frame['duration']
        index = indices.get(frame['texture'])
        rect = atlas.rects[index] if index is not None else (0, 0, 0, 0)
        steps.append((*rect, round(60 * duration / clip['speed'])))
    assert len(steps) == 26 and steps[-1][2] == 0
    export_texture(find_tex3ds(find_devkitpro()), 'stage_respawn', atlas.image)
    return (f'constexpr int STAGE_RESPAWN_WIDTH = {width}, STAGE_RESPAWN_HEIGHT = {height};\n'
            + table('ReadyStep readySteps[]', steps)
            + table('ReadyStep teleportBeamRect[1]', [(*atlas.rects[beam_index], 0)]))


if __name__ == '__main__':
    data = ''.join(results_assets()) + ''.join(save_indicator_assets())
    (ROOT / 'generated/results_menu_data.h').write_text(
        '// Generated by tools/make_results_menu_assets.py.\n#pragma once\n\n' + data, encoding='utf-8')
    (ROOT / 'generated/stage_respawn_data.h').write_text(
        '// Generated by tools/make_results_menu_assets.py.\n#pragma once\n\n' + respawn_assets(), encoding='utf-8')
