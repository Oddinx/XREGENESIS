"""Pack the Godot title sequence and the options art used by the 3DS."""
import csv
import math

import audit_godot_stage as godot
from godot_timeline import numbers, property_value, read_tracks
from make_fire_boss_assets import BossAtlas
from make_game_ending_assets import label_line, table
from make_game_intro_assets import gradient_keys, named_animation
from make_save_slots_assets import label_style, position
from make_sigma_boss_assets import resource, scene_resources
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image, sprite_animation_specs
from make_x_assets import CACHED_TSCN
from sigma4_boss_assets import ROOT, SOURCE, atlas_output, frames_for, sprite_set

MAIN = 'scenes/Menu/main_menu.tscn'
OPTIONS = 'scenes/Menu/options_menu.tscn'
VIEW_SIZE = 384, 216
TICK_RATE = 60
TRAIL_NAMES = ('MegaManLogo', 'MegaManLogo2', 'MegaManLogo3', 'MegaManLogo4', 'MegaManLogo5')


def scene_position(nodes, path):
    return tuple(a - b for a, b in zip(godot.world_pos(nodes[path], nodes), godot.vec(nodes['.'], 'position')))


def centered(atlas, node, exts, at):
    props = node.props
    crop = None
    if props.get('region_enabled') == 'true':
        x, y, w, h = map(int, numbers(props['region_rect']))
        crop = (x, y, x + w, y + h)
    rect = add_image(atlas, SOURCE / godot.res_path(props['texture'], exts), crop)
    image = atlas.images[rect]
    return rect, math.floor(at[0] - image.width * 0.5), math.floor(at[1] - image.height * 0.5)


def animation_data(atlas, nodes, camera_offset):
    wanted, poses, specs = sprite_set({MAIN: {'XLogoAnimated': 'X_LOGO_', 'Regenesis': 'REGENESIS_'}}, 'TITLE_')
    x = '../3ds_port/' + CACHED_TSCN.relative_to(ROOT).as_posix()
    x_names = {'idle': 'TITLE_CURSOR_IDLE', 'shooting': 'TITLE_CURSOR_SHOOT'}
    cursor = scene_position(nodes, 'MenuPlayer/PlayerSprite')
    # The source cursor moves its Y position per item. Store its first point
    # separately so each label can provide the row offset.
    for key, spec in sprite_animation_specs(x).items():
        if key[1] in x_names:
            name = x_names[key[1]]
            wanted.setdefault(x, {})[key] = name
            specs[name] = spec
            poses[name] = tuple(map(cpp_float, (0, 0, 0, 0, 1))) + ('false',)

    for name, (x_pos, y_pos, *tail) in tuple(poses.items()):
        if name not in x_names.values():
            poses[name] = (cpp_float(float(x_pos[:-1]) + camera_offset[0]),
                           cpp_float(float(y_pos[:-1]) + camera_offset[1]), *tail)
    steps, clips = frames_for(atlas, wanted, specs, canvas_margins=(x,))
    yield 'enum MainMenuClip { ' + ', '.join(name for name, *_ in clips) + ' };\n'
    yield table('BossStep titleSteps[]', steps)
    yield table('BossClip titleClips[]', [clip[1:] for clip in clips])
    yield table('BossPose titlePoses[]', [poses[name] for name, *_ in clips])
    yield f'constexpr MenuPoint titleCursor = {{ {round(cursor[0] + camera_offset[0])}, {round(cursor[1] + camera_offset[1])} }};\n'


def logo_timeline(atlas, nodes, exts, tracks, events, camera_offset):
    rect = add_image(atlas, SOURCE / godot.res_path(nodes['MegaManLogo'].props['texture'], exts))
    image = atlas.images[rect]
    yield f'constexpr int titleLogoRect = {rect};\n'
    starts = [tracks[f'{name}:modulate'].times[0] for name in TRAIL_NAMES]
    start = math.floor(min(starts) * TICK_RATE)
    end = math.ceil(max(tracks[f'{name}:modulate'].times[-1] for name in TRAIL_NAMES) * TICK_RATE)
    yield f'constexpr int titleTrailStart = {start};\n'
    frames = []
    for tick in range(start, end + 1):
        trail = []
        for name, first in zip(TRAIL_NAMES, starts):
            time = tick / TICK_RATE
            x, y = tracks[f'{name}:position'].sample(time)
            alpha = tracks[f'{name}:modulate'].sample(time)[3] if time >= first else 0
            trail.append(f'{{ {math.floor(x + camera_offset[0] - image.width / 2)}, '
                         f'{math.floor(y + camera_offset[1] - image.height / 2)}, {round(255 * alpha)} }}')
        frames.append(tuple(trail))
    yield table(f'TitleTrail titleTrail[][{len(TRAIL_NAMES)}]', frames)
    for path, name in (('XLogo', 'titleXStill'), ('XLogoWhite', 'titleXFlash')):
        node = nodes[path]
        at = tuple(a + b for a, b in zip(godot.vec(node, 'position'), camera_offset))
        yield table(f'MenuImage {name}[1]', [centered(atlas, node, exts, at)])
    clocks = dict((method, time) for time, method in events)
    for name, time in (('titleHitTick', clocks['_play_introsfx']),
                       ('titleRegenesisTick', clocks['_play_regenesis_anim']),
                       ('titleRedTick', clocks['_start_red_background']),
                       ('titleSkipTick', 6.0)):
        yield f'constexpr int {name} = {round(time * TICK_RATE)};\n'
    for label, path, index in (('titleFlashScale', 'XLogoWhite:scale', 0),
                               ('titleFlashAlpha', 'XLogoWhite:modulate', 3)):
        track = tracks[path]
        start = math.floor(track.times[0] * TICK_RATE)
        end = math.ceil(track.times[-1] * TICK_RATE)
        yield f'constexpr int {label}Start = {start};\n'
        yield table(f'float {label}[]', [(cpp_float(track.sample(tick / TICK_RATE)[index]),)
                                       for tick in range(start, end + 1)])


def main_choices(atlas, nodes, exts, camera_offset):
    choices = []
    for base in ('StartGame', 'ContinueGame', 'Options', 'Achievements', 'Quit'):
        entries = []
        for color in ('Blue', 'Gold'):
            path = f'MenuPlayer/{base}{color}'
            node = nodes[path]
            at = tuple(a + b for a, b in zip(scene_position(nodes, path), camera_offset))
            entries.append(centered(atlas, node, exts, at))
        choices.append((', '.join('{ ' + ', '.join(map(str, entry)) + ' }' for entry in entries),))
    yield table('TitleChoice titleChoices[]', choices)
    origin = godot.vec(nodes['MenuPlayer/StartGameGold'], 'position')[1]
    yield table('int titleCursorOffsets[]', [
        (round(godot.vec(nodes[f'MenuPlayer/{name}Gold'], 'position')[1] - origin),)
        for name in ('StartGame', 'Options', 'Achievements', 'Quit')
    ])


def options_art(atlas, nodes, exts, resources):
    title = centered(atlas, nodes['Title'], exts, position(nodes, 'Title'))
    yield table('MenuImage optionsTitle[1]', [title])
    box = [add_image(atlas, SOURCE / godot.res_path(nodes[f'particlesCheckbox{variant}'].props['texture'], exts))
           for variant in ('Blue', 'Gold', 'CheckedBlue', 'CheckedGold')]
    yield table('int optionsCheckboxes[]', [(rect,) for rect in box])
    checkbox_x = position(nodes, 'particlesCheckboxBlue')[0]
    yield f'constexpr int optionsCheckboxX = {checkbox_x};\n'
    with (SOURCE / 'translations/translations.csv').open(encoding='utf-8-sig', newline='') as file:
        english = {row['key']: row['en'] for row in csv.DictReader(file)}
    groups = (
        ('optionCategories', (('VideoOptions', 'optionsVideoOptions'), ('SaveManagement', 'optionsSaveManagement'),
                              ('Exit', 'optionsExit'))),
        ('optionVideoRows', (('Particles', 'optionsParticles'), ('Lighting', 'optionsLighting'),
                             ('DisplayFps', 'optionsDisplayFps'), ('LowHealthPulse', 'optionsLowHealthPulse'),
                             ('VideoExit', 'optionsExit'))),
    )
    for group, rows in groups:
        entries = []
        first_y = position(nodes, 'Text/' + rows[0][0])[1]
        for i, (name, key) in enumerate(rows):
            node = nodes['Text/' + name]
            font, top, _, color, shadow = label_style(node, resources, exts)
            text = english[key].upper()
            text_x = position(nodes, 'Text')[0] + float(node.props['offset_right']) - font.getlength(text)
            # Keep the source alignment and close the gaps left by PC-only rows.
            y = first_y + i * 14
            normal = label_line(atlas, font, text, color, shadow, text_x, y + top)
            active = label_line(atlas, font, text, (255, 255, 255, 255), (107, 83, 0, 255), text_x, y + top)
            entries.append(('{ ' + ', '.join(map(str, normal)) + ' }', '{ ' + ', '.join(map(str, active)) + ' }', y))
        yield table(f'OptionArt {group}[]', entries)
    font, top, _, _, shadow = label_style(nodes['Text/Exit'], resources, exts)
    for name, text, y in (
        ('titleUnavailable', 'ACHIEVEMENTS UNAVAILABLE ON 3DS', 198),
        ('optionSaveFailed', 'SAVE FAILED. A RETRIES, B DISCARDS.', 152),
    ):
        notice = label_line(atlas, font, text, (255, 181, 111, 255), shadow, 0, y + top, VIEW_SIZE[0])
        yield table(f'MenuImage {name}[1]', [notice])
    emitters = []
    for path in ('Title/GPUParticles2D3', 'Title/GPUParticles2D4'):
        node = nodes[path]
        material = resource(resources, node.props['process_material'])
        sx = numbers(property_value(material, 'emission_shape_scale'))[0]
        g = numbers(property_value(material, 'gravity'))[1]
        emitters.append((*map(cpp_float, (*position(nodes, path), sx, g, float(node.props['lifetime']))),
                         int(node.props['amount'])))
    yield table('MenuDust optionDust[]', emitters)


def title_bars(nodes, resources, tracks, offset):
    def key(track, component, shift=0):
        assert len(track.times) == 2 and track.interpolation == 1 and track.transitions[0] == 1
        values = (*track.times, *(value[component] + shift for value in track.values))
        return '{ ' + ', '.join(map(cpp_float, values)) + ' }'

    bars = []
    for path in ('GPU_FX_Bars', 'GPU_FX_Bars2'):
        node = nodes[path]
        material = resource(resources, node.props['process_material'])
        # Point emission with no initial velocity. Each particle keeps its
        # spawn position and accelerates horizontally after birth.
        assert property_value(material, 'emission_shape', '0') == '0'
        assert float(property_value(material, 'initial_velocity_max', '0')) == 0
        gx, gy, _ = numbers(property_value(material, 'gravity'))
        position_track = tracks[f'{path}:position']
        assert gy == 0 and position_track.values[0][1] == position_track.values[1][1]
        scale = tracks[f'{path}:process_material:scale']
        start, stop = tracks[f'{path}:emitting'].times[1:]
        ramp = gradient_keys(resources, property_value(material, 'color_ramp'))
        assert len(ramp) == 3 and [stop[1:] for stop in ramp] == [(0, 0, 0, 0), (1, 1, 1, 1), (0, 0, 0, 0)]
        bars.append((key(position_track, 0, offset[0]), key(scale, 0), key(scale, 1),
                     *map(cpp_float, (position_track.values[0][1] + offset[1], gx, start, stop,
                                      float(node.props['lifetime']), ramp[1][0])), int(node.props['amount'])))
    return table('TitleBar titleBars[]', bars)


def main():
    exts, _, nodes = godot.parse(SOURCE / MAIN)
    _, resources = scene_resources(MAIN)
    option_exts, _, option_nodes = godot.parse(SOURCE / OPTIONS)
    _, option_resources = scene_resources(OPTIONS)
    assert godot.res_path(nodes['.'].props['script'], exts) == 'scripts/Menu/game.gd'
    assert godot.res_path(option_nodes['.'].props['script'], option_exts) == 'scripts/Menu/options_menu.gd'
    # Read the camera in scene coordinates. Its root transform cancels out.
    offset = tuple(size / 2 - value for size, value in zip(VIEW_SIZE, scene_position(nodes, 'Camera')))
    tracks, events = read_tracks(named_animation(resources, 'default'))
    atlas = BossAtlas(1024, 512)
    data = ['#pragma once\n\n// Generated from the Godot main menu and options scenes.\n',
            *animation_data(atlas, nodes, offset),
            *logo_timeline(atlas, nodes, exts, tracks, events, offset),
            *main_choices(atlas, nodes, exts, offset),
            *options_art(atlas, option_nodes, option_exts, option_resources)]
    for label, path in (('titleBarRect', 'GPU_FX_Bars'), ('menuDustRect', 'GPUParticles2D4')):
        rect = add_image(atlas, SOURCE / godot.res_path(nodes[path].props['texture'], exts))
        data.append(f'constexpr int {label} = {rect};\n')
    data.append(title_bars(nodes, resources, tracks, offset))
    atlas_output(atlas, 'main_menu')
    data.append(table('BossRect mainMenuRects[]', atlas.rects))
    output = ROOT / 'generated/main_menu_data.h'
    content = '\n'.join(data)
    if not output.is_file() or output.read_text(encoding='utf-8') != content:
        output.write_text(content, encoding='utf-8')


if __name__ == '__main__':
    main()
