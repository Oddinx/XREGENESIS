"""Pack the save menu art, English labels and original animation clips."""
import csv
import re

from PIL import Image

import audit_godot_stage as godot
from godot_timeline import numbers, property_value
from make_fire_boss_assets import BossAtlas
from make_game_ending_assets import credit_font, label_line, table, wrap_lines
from make_loc_assets import PORT_LABELS
from make_sigma_boss_assets import resource, scene_resources
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image, sprite_animation_specs
from make_x_assets import CACHED_TSCN
from sigma4_boss_assets import ROOT, SOURCE, atlas_output, frames_for

SCENE = 'scenes/Menu/game_save_slots_menu.tscn'
MODE_ROOT = 'SaveInfo/GameModeDisplay'
DIFFICULTIES = ('Easy', 'Normal', 'Hard')
MODES = ('Standard', 'Zero', 'Coop', 'BossRush', 'Pvp')
NUMBERS = '0123456789/%'


def position(nodes, path):
    x = y = 0
    while path is not None:
        node = nodes[path]
        px, py = godot.vec(node, 'position', (float(node.props.get('offset_left', 0)),
                                               float(node.props.get('offset_top', 0))))
        x, y = x + px, y + py
        path = node.parent
    return round(x), round(y)


def size(node):
    return tuple(round(float(node.props[f'offset_{hi}']) - float(node.props.get(f'offset_{lo}', 0)))
                 for lo, hi in (('left', 'right'), ('top', 'bottom')))


def nine_patch(atlas, node, source):
    x, y, w, h = map(int, numbers(node.props['region_rect']))
    left, top, right, bottom = (int(node.props[f'patch_margin_{side}'])
                                for side in ('left', 'top', 'right', 'bottom'))
    width, height = size(node)
    with Image.open(source) as image:
        patch = image.convert('RGBA').crop((x, y, x + w, y + h))
    canvas = Image.new('RGBA', (width, height))
    sx, sy = (0, left, w - right, w), (0, top, h - bottom, h)
    dx, dy = (0, left, width - right, width), (0, top, height - bottom, height)
    for row in range(3):
        for col in range(3):
            part = patch.crop((sx[col], sy[row], sx[col + 1], sy[row + 1]))
            canvas.paste(part.resize((dx[col + 1] - dx[col], dy[row + 1] - dy[row]), Image.Resampling.NEAREST),
                         (dx[col], dy[row]))
    return atlas.add(canvas)


def artwork(atlas, nodes, exts, resources):
    for path, name in (('SaveInfo/DifficultyInfoBox', 'InfoBox'), ('SaveInfo/ItemsBox', 'ItemsBox'),
                       ('SaveSlotTitleBox', 'TitleBox'), (f'{MODE_ROOT}/1up', 'OneUp'),
                       (f'{MODE_ROOT}/2up', 'TwoUp')):
        source = SOURCE / godot.res_path(nodes[path].props['texture'], exts)
        x, y = position(nodes, path)
        if path.endswith('DifficultyInfoBox'):
            rect = nine_patch(atlas, nodes[path], source)
        else:
            rect = add_image(atlas, source)
            x, y = round(x - atlas.images[rect].width / 2), round(y - atlas.images[rect].height / 2)
        yield f'constexpr SlotImage slot{name} = {{ {rect}, {x}, {y} }};\n'

    for path, name in (('SaveSlotBox', 'Box'), ('SaveSlotBox/SaveSlotArrow', 'ArrowDown'),
                       ('SaveSlotBox/SaveSlotArrow2', 'ArrowUp'),
                       ('SlotSelection/SlotResetArrowLeft', 'ArrowLeft'),
                       ('SlotSelection/SlotResetArrowRight', 'ArrowRight'),
                       (f'{MODE_ROOT}/PlayerSprite', 'X'), (f'{MODE_ROOT}/PlayerSpriteZero', 'Zero'),
                       (MODE_ROOT, 'ModeCenter')):
        x, y = position(nodes, path)
        yield f'constexpr SlotPoint slot{name} = {{ {x}, {y} }};\n'

    # Both emitters use the same texture (one reference is to its imported copy).
    texture = SOURCE / godot.res_path(nodes['GPUParticles2D2'].props['texture'], exts)
    yield f'constexpr int slotParticleRect = {add_image(atlas, texture)};\n'
    rows = []
    for path in ('GPUParticles2D', 'GPUParticles2D2'):
        node = nodes[path]
        material = resource(resources, node.props['process_material'])
        gravity = numbers(property_value(material, 'gravity'))[1]
        extent = numbers(property_value(material, 'emission_shape_scale'))[0]
        rows.append((*position(nodes, path), *map(cpp_float, (extent, gravity, float(node.props['lifetime'])))))
    yield table('SlotEmitter slotEmitters[]', rows)
    yield table('SlotMask slotMasks[]',
                [(*position(nodes, path), *size(nodes[path])) for path in ('BlackBackground2', 'BlackBackground3')])


def animations(atlas, nodes):
    x = '../3ds_port/' + CACHED_TSCN.relative_to(ROOT).as_posix()
    zero, = (SOURCE / '.godot/imported').glob('MMX Character Sprites Zero.aseprite-*.tscn')
    z = zero.relative_to(SOURCE).as_posix()
    wanted = {}
    specs = {}
    scene_clips = [(SCENE, nodes['SaveSlotBox'].props['sprite_frames'], {'default': 'SLOT_BOX'}),
                   (SCENE, nodes['SaveSlotBox/SaveSlotArrow'].props['sprite_frames'], {'default': 'SLOT_ARROW'}),
                   (x, None, {'run': 'SLOT_X_RUN', 'shooting': 'SLOT_X_SHOOT'}),
                   (z, None, {'run': 'SLOT_ZERO_RUN', 'shooting': 'SLOT_ZERO_SHOOT',
                              'runWhileShooting': 'SLOT_ZERO_RUN_SHOOT'})]
    for path, ref, names in scene_clips:
        res_id = ref.split('"')[1] if ref else None
        for key, spec in sprite_animation_specs(path).items():
            if key[1] in names and (res_id is None or key[0] == res_id):
                name = names[key[1]]
                wanted.setdefault(path, {})[key] = name
                specs[name] = spec
    assert len(specs) == sum(len(names) for _, _, names in scene_clips)
    steps, clips = frames_for(atlas, wanted, specs, canvas_margins=(x, z))
    yield 'enum SlotClip { ' + ', '.join(name for name, *_ in clips) + ' };\n'
    yield table('BossStep slotSteps[]', steps)
    yield table('BossClip slotClips[]', [clip[1:] for clip in clips])


def label_style(node, resources, exts):
    p = node.props
    font, top, bottom = credit_font(p['theme_override_fonts/font'], int(p['theme_override_font_sizes/font_size']),
                                    exts, resources)
    color = tuple(round(255 * v) for v in numbers(p['theme_override_colors/font_color']))
    shadow = tuple(round(255 * v) for v in numbers(
        p.get('theme_override_colors/font_shadow_color', 'Color(0, 0, 0, 0)')))
    return font, top, bottom, color, shadow


def label_art(atlas, nodes, exts, resources, slot_count):
    with (SOURCE / 'translations/translations.csv').open(encoding='utf-8-sig', newline='') as source:
        english = {row['key']: row['en'] for row in csv.DictReader(source)}
    data = []

    def add(name, path, key, *, warning=False, y_override=None):
        node = nodes[path]
        x, y = position(nodes, path)
        width, height = size(node)
        font, top, bottom, color, shadow = label_style(node, resources, exts)
        if warning:
            color, shadow = (255, 76, 56, 255), (130, 0, 19, 255)
        text = english[key].strip() if key in english else PORT_LABELS[key][0]
        lines = wrap_lines(text, font, width)
        line_height = sum(font.getmetrics()) + top + bottom
        stride = line_height + int(node.props.get('theme_override_constants/line_spacing', 0))
        # The bitmap glyphs include a one-pixel shadow. Preserve a gap between rows.
        ink_height = max((font.getbbox(line)[3] - font.getbbox(line)[1] for line in lines if line), default=0)
        stride = max(stride, ink_height + 2)
        if node.props.get('vertical_alignment') == '1':
            y += max(0, (height - (line_height + stride * (len(lines) - 1))) // 2)
        y = y + top if y_override is None else y_override
        alignment = node.props.get('horizontal_alignment')
        first = len(data)
        for i, line in enumerate(lines):
            if not line:
                continue
            left = x + width - font.getlength(line) if alignment == '2' else x
            data.append(label_line(atlas, font, line, color, shadow, left, y + i * stride,
                                   width if alignment == '1' else 0))
        align = {'1': 'Center', '2': 'Right'}.get(alignment, 'Left')
        rgba = int.from_bytes(bytes(color), 'little')
        return (f'constexpr SlotLabel {name} = {{ {first}, {len(data) - first}, LocKey::{key}, '
                f'{x}, {y}, {width}, LabelAlign::{align}, 0x{rgba:08X}u }};\n')

    for name, path, key in (
        ('TitleSlots', 'SlotSelection/Title', 'selectSaveSlot'), ('TitleDifficulty', 'SlotSelection/Title', 'selectDifficulty'),
        ('TitleMode', 'SlotSelection/Title', 'selectGameMode'), ('Reset', 'SlotSelection/Slot', 'optionsReset'),
        ('Completion', 'SaveInfo/Complete', 'saveCompletion'), ('Difficulty', 'SaveInfo/Difficulty', 'optionsDifficulty'),
        ('Type', 'SaveInfo/GameType', 'saveGameType'), ('NoFile', 'SaveInfo/Difficulty', 'saveNoFile'),
        ('NewGame', 'SaveInfo/DifficultyValue', 'saveStartNewGame'),
    ):
        yield add(f'slot{name}', path, key)
    yield add('slotResetConfirm', 'SlotSelection/Slot', 'optionsResetConfirm', warning=True)
    for name, message, y in (
        ('Locked', 'modeUnavailable', 192),
        ('DifficultyNotice', 'difficultyPending', 186),
        ('ReadError', 'saveReadError', 188),
        ('WriteError', 'saveWriteError', 199),
        ('ResetError', 'saveResetError', 199),
    ):
        yield add(f'slot{name}', 'SaveInfo/ModeInfo', message, warning=True, y_override=y)

    groups = (
        ('slotNames', 'SlotSelection/Slot', [f'saveSlot{i}' for i in range(1, slot_count + 1)]),
        ('slotDifficultyNames', 'SlotSelection/Slot', [f'optionsDifficulty{key}' for key in DIFFICULTIES]),
        ('slotDifficultyValues', 'SaveInfo/DifficultyValue', [f'optionsDifficulty{key}' for key in DIFFICULTIES]),
        ('slotDifficultyHeadings', 'SaveInfo/DifficultyInfo1', [f'difficultyInfo1{key}' for key in DIFFICULTIES]),
        ('slotDifficultyDescriptions', 'SaveInfo/DifficultyInfo2', [f'difficultyInfo2{key}' for key in DIFFICULTIES]),
        ('slotModeNames', 'SlotSelection/Slot', [f'gameMode{key}' for key in MODES]),
        ('slotModeDescriptions', 'SaveInfo/ModeInfo', [f'gameModeInfo{key}' for key in MODES]),
        ('slotModeValues', 'SaveInfo/GameTypeValue', ['saveGameTypeStandard', 'saveGameTypeZero',
                                                    'saveGameTypeCoop', 'gameModeBossRush', 'gameModePvp']),
    )
    for group, path, keys in groups:
        labels = []
        for i, key in enumerate(keys):
            name = f'{group}{i}'
            labels.append((name,))
            yield add(name, path, key)
        yield table(f'SlotLabel {group}[]', labels)
    yield table('SlotImage slotTextLines[]', data)

    for group, path in (('slotPercentGlyphs', 'SaveInfo/CompletePercent'), ('slotItemGlyphs', 'SaveInfo/Etanks')):
        font, top, bottom, color, shadow = label_style(nodes[path], resources, exts)
        valign = max(0, (size(nodes[path])[1] - sum(font.getmetrics()) - top - bottom) // 2)
        if nodes[path].props.get('vertical_alignment') != '1':
            valign = 0
        yield table(f'SlotGlyph {group}[]',
                    [(*label_line(atlas, font, c, color, shadow, 0, top + valign), round(font.getlength(c)))
                     for c in NUMBERS])
    yield table('SlotPoint slotNumbers[]', [position(nodes, 'SaveInfo/' + name)
                                           for name in ('CompletePercent', 'Etanks', 'Chips', 'Hearts', 'Upgrades')])


def main():
    exts, _, nodes = godot.parse(SOURCE / SCENE)
    _, resources = scene_resources(SCENE)
    save_load = (SOURCE / 'scripts/Functions/save_load.gd').read_text(encoding='utf-8')
    slot_count = int(re.search(r'^const SAVE_SLOT_COUNT: = (\d+)', save_load, re.M)[1])
    script = (SOURCE / 'scripts/Menu/game_save_slots_menu.gd').read_text(encoding='utf-8')
    for name, expected in (('DIFFICULTIES', DIFFICULTIES), ('GAME_MODES', MODES)):
        actual = re.search(rf'^const {name}: = \[(.+)\]', script, re.M)[1]
        assert re.findall(r'"([^"]+)"', actual) == [key.lower() for key in expected]
    atlas = BossAtlas(512, 512)
    data = ['#pragma once\n\n// Generated from game_save_slots_menu.tscn and the English translation.\n',
            *animations(atlas, nodes), *artwork(atlas, nodes, exts, resources),
            *label_art(atlas, nodes, exts, resources, slot_count)]
    atlas_output(atlas, 'save_slots_menu')
    data.append(table('BossRect slotRects[]', atlas.rects))
    output = ROOT / 'generated/save_slots_menu_data.h'
    content = '\n'.join(data)
    if not output.is_file() or output.read_text(encoding='utf-8') != content:
        output.write_text(content, encoding='utf-8')


if __name__ == '__main__':
    main()
