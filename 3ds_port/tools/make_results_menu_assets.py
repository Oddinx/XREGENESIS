"""Pack results_menu.tscn and the shared save_load.tscn indicator for 3DS."""
import csv
import re

from PIL import Image

import audit_godot_stage as godot
from godot_timeline import numbers
from make_fire_boss_assets import BossAtlas
from make_game_ending_assets import label_line, table
from make_save_slots_assets import label_style, position, size
from make_sigma_boss_assets import scene_resources
from make_stage_assets import find_devkitpro, find_tex3ds
from make_train_boss_assets import add_image
from make_water_stage_assets import export_texture
from extract_player_sprites import parse_sprite_frames_section, split_sections
from sigma4_boss_assets import ROOT, SOURCE, atlas_output, frames_for, sprite_set

SCENE = 'scenes/Menu/results_menu.tscn'
SAVE_SCENE = 'scenes/Menu/save_load.tscn'
STAGES = ('Intro', 'Fire', 'Swamp', 'Snow', 'Desert', 'Train', 'Air', 'Water',
          'Space', 'Sigma1', 'Sigma2', 'Sigma3')
ROWS = ('MissionSuccess', 'ClearTime', 'Enemy', 'Damage', 'Retry', 'Total', 'Rank', 'CodeName')
DIGITS = '0123456789:p'
RANKS = ('S', 'A', 'B', 'C', 'D', 'F')
CODENAMES = ('LEGEND', 'ELITE WARRIOR', 'MAVERICK HUNTER', 'ROOKIE', 'CADET', 'TRAINEE')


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
    for node, name in (('ParallaxBackground/Background', 'Background'), ('Frame', 'Frame'), ('Results', 'Title')):
        sprite = nodes[node]
        index = add_image(atlas, SOURCE / godot.res_path(sprite.props['texture'], exts))
        yield table(f'ResultsImage results{name}[1]', [(index, *position(nodes, node))])
    background = nodes['ParallaxBackground']
    repeat = tuple(map(int, godot.vec(background, 'repeat_size')))
    assert atlas.images[0].size == repeat
    yield table('ResultsPoint resultsParallax[2]', [repeat, tuple(map(int, godot.vec(background, 'autoscroll')))])
    tint = [str(round(value * 255)) for value in numbers(nodes['ParallaxBackground/Background'].props['modulate'])[:3]]
    yield f'constexpr int resultsBackgroundTint[] = {{ {", ".join(tint)} }};\n'
    yield from animation(atlas, SCENE, 'SelectorLeft', 'resultsArrow')
    yield table('ResultsPoint resultsRightArrow[1]', [position(nodes, 'SelectorRight')])

    with (SOURCE / 'translations/translations.csv').open(encoding='utf-8-sig', newline='') as file:
        english = {row['key']: row['en'].strip() for row in csv.DictReader(file)}

    def label_info(path):
        node = nodes[path]
        font, top, bottom, color, shadow = label_style(node, resources, exts)
        x, y = position(nodes, path)
        width = 0
        if node.props.get('vertical_alignment') == '1':
            y += (size(node)[1] - sum(font.getmetrics()) - top - bottom) // 2
        if node.props.get('horizontal_alignment') == '1':
            width = size(node)[0]
        return font, color, shadow, x, y + top, width

    def add_label(path, value, palette=None):
        font, color, shadow, x, y, width = label_info(path)
        if palette:
            color, shadow = palette
        return label_line(atlas, font, value, color, shadow, x, y, width)

    names = ((row, row if row != 'CodeName' else 'Code') for row in ROWS)
    yield table('ResultsImage resultsLabels[]', [
        add_label(f'Text/{row}/{row}', english[f'results{key}']) for row, key in names
    ])
    yield table('ResultsImage resultsStageNames[]', [
        add_label('Text/LevelName/LevelName', english[f'results{stage}Level']) for stage in STAGES
    ])
    yield table('ResultsImage resultsRanks[]', [add_label('Text/Rank/Value', rank) for rank in RANKS])
    yield table('ResultsImage resultsCodeNames[]', [add_label('Text/CodeName/Value', code) for code in CODENAMES])

    choices = ('Text/Selections/Save', 'Text/Selections/Retry')
    gold = ((251, 209, 78, 255), (112, 45, 18, 255))
    blue = ((19, 68, 108, 255), (0, 19, 48, 255))
    for color, palette in (('Selected', gold), ('Unselected', blue)):
        yield table(f'ResultsImage results{color}[]', [
            add_label(path, english[key], palette)
            for path, key in zip(choices, ('resultsSave', 'resultsRetryStage'))
        ])
    yield table('ResultsImage resultsSaveStatus[]', [
        add_label(choices[0], 'SAVING...', gold), add_label(choices[0], 'SAVE FAILED - TRY AGAIN', gold)
    ])

    points = [f'Text/{row}/Value' for row in ROWS[:6]]
    counts = ['Text/ClearTime/Time', 'Text/Enemy/Count', 'Text/Damage/Amount', 'Text/Retry/Count']
    def anchors(paths):
        return [label_info(path)[3:5] for path in paths]

    yield table('ResultsPoint resultsPointOrigins[]', anchors(points))
    yield table('ResultsPoint resultsCountOrigins[]', anchors(counts))
    font, color, shadow, *_ = label_info(points[0])
    digits = []
    for value in DIGITS:
        rect, x, y = label_line(atlas, font, value, color, shadow, 0, 0)
        digits.append((rect, x, y, round(font.getlength(value))))
    yield table('ResultsGlyph resultsGlyphs[]', digits)

    script = (SOURCE / godot.res_path(nodes['.'].props['script'], exts)).read_text(encoding='utf-8')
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
    atlas = Image.new('RGBA', (128, 64))
    ready_texture, = (path for kind, path in exts.values() if kind == 'Texture2D')
    with Image.open(SOURCE / ready_texture.removeprefix('res://')) as image:
        assert image.size == (117, 52)
        atlas.paste(image.convert('RGBA'), (0, 0))
    with Image.open(SOURCE / godot.res_path(beam.props['texture'], nodes[0])) as image:
        assert image.size == (8, 48)
        atlas.paste(image.convert('RGBA'), (120, 0))
    steps = []
    duration = 0.0
    for frame in clip['frames']:
        duration += frame['duration']
        steps.append((*rects.get(frame['texture'], (0, 0, 0, 0)), round(60 * duration / clip['speed'])))
    assert len(steps) == 26 and steps[-1][2] == 0
    export_texture(find_tex3ds(find_devkitpro()), 'stage_respawn', atlas)
    return table('ReadyStep readySteps[]', steps)


if __name__ == '__main__':
    data = ''.join(results_assets()) + ''.join(save_indicator_assets())
    (ROOT / 'generated/results_menu_data.h').write_text(
        '// Generated by tools/make_results_menu_assets.py.\n#pragma once\n\n' + data, encoding='utf-8')
    (ROOT / 'generated/stage_respawn_data.h').write_text(
        '// Generated by tools/make_results_menu_assets.py.\n#pragma once\n\n' + respawn_assets(), encoding='utf-8')
