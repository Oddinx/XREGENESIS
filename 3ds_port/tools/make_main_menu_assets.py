"""Pack the Godot title sequence and the options art used by the 3DS."""
import json
import math
import re
from collections import Counter

from PIL import Image, ImageOps

import audit_godot_stage as godot
from godot_timeline import numbers, property_value, read_tracks
from make_fire_boss_assets import BossAtlas
from make_game_ending_assets import table
from make_game_intro_assets import gradient_keys, named_animation
from make_gameplay_assets import sections
from loc_arabic import visual_line
from loc_font_assets import LocaleFont
from make_loc_assets import LANGUAGES, LATIN_LANGUAGES, read_catalogue
from make_save_slots_assets import label_style, position
from make_sigma_boss_assets import resource, scene_resources
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image, sprite_animation_specs
from make_x_assets import CACHED_TSCN, SHEET_JSON, build_table, load_atlas_margins
from make_zero_assets import imported_scene
from sigma4_boss_assets import ROOT, SOURCE, atlas_output, frames_for, sprite_set
from text_style_assets import bake_text_line, shade_glyphs, text_style

MAIN = 'scenes/Menu/main_menu.tscn'
SHOT = 'scenes/FX/main_menu_charge_shot.tscn'
OPTIONS = 'scenes/Menu/options_menu.tscn'
VIEW_SIZE = 384, 216
TICK_RATE = 60
TRAIL_NAMES = ('MegaManLogo', 'MegaManLogo2', 'MegaManLogo3', 'MegaManLogo4', 'MegaManLogo5')
TITLE_CHOICES = (('StartGame', 'startGame'), ('ContinueGame', 'continueGame'), ('Options', 'optionMode'),
                 ('Achievements', 'achievements'), ('Quit', 'quit'))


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
    shot = sprite_set({SHOT: {'.': 'SHOT_'}}, 'TITLE_')
    cursor = scene_position(nodes, 'MenuPlayer/PlayerSprite')
    for name, (x_pos, y_pos, *tail) in tuple(poses.items()):
        poses[name] = (cpp_float(float(x_pos[:-1]) + camera_offset[0]),
                       cpp_float(float(y_pos[:-1]) + camera_offset[1]), *tail)

    x_scene = '../3ds_port/' + CACHED_TSCN.relative_to(ROOT).as_posix()
    zero_scene = imported_scene('')
    script = (SOURCE / 'scripts/Menu/menu_player.gd').read_text(encoding='utf-8')
    zero_offset = numbers(re.search(r'player_sprite_zero\.position = player_sprite\.position \+ (Vector2\([^\n]+\))',
                                    script)[1])
    for path, prefix, (dx, dy) in ((x_scene, 'TITLE_CURSOR_', (0, 0)),
                                   (zero_scene, 'TITLE_ZERO_CURSOR_', zero_offset)):
        for key, spec in sprite_animation_specs(path).items():
            if key[1] not in ('idle', 'shooting'):
                continue
            name = prefix + ('IDLE' if key[1] == 'idle' else 'SHOOT')
            wanted.setdefault(path, {})[key] = name
            specs[name] = spec
            poses[name] = (*map(cpp_float, (dx, dy, 0, 0, 1)), 'false')
    # Godot displays the same cursor frame for both characters.
    for action in ('IDLE', 'SHOOT'):
        assert specs['TITLE_CURSOR_' + action] == specs['TITLE_ZERO_CURSOR_' + action], action
    wanted.update(shot[0])
    poses.update(shot[1])
    specs.update(shot[2])
    steps, clips = frames_for(atlas, wanted, specs, canvas_margins=(x_scene, zero_scene))
    frames, animations = build_table(json.loads(SHEET_JSON.read_text(encoding='utf-8')))
    margins = load_atlas_margins()
    for name, action in (('idle', 'IDLE'), ('shooting', 'SHOOT')):
        anim = next(anim for anim in animations if anim['name'] == name)
        _, start, count, _ = next(clip for clip in clips if clip[0] == 'TITLE_CURSOR_' + action)
        assert count == anim['count']
        for frame, (rect, _, cx2, cy2) in zip(frames[anim['start']:anim['start'] + count],
                                             steps[start:start + count], strict=True):
            x, y, w, h = (frame[k] for k in ('x', 'y', 'w', 'h'))
            mx, my, mw, mh = margins[x, y, w, h]
            # The title body and gameplay armor share the same top-left reference for each cel.
            assert atlas.images[rect].size == (w, h) and (cx2, cy2) == (2 * mx - mw, 2 * my - mh)
    yield 'enum MainMenuClip { ' + ', '.join(name for name, *_ in clips) + ' };\n'
    yield table('BossStep titleSteps[]', steps)
    yield table('BossClip titleClips[]', [clip[1:] for clip in clips])
    yield table('BossPose titlePoses[]', [poses[name] for name, *_ in clips])
    yield f'constexpr MenuPoint titleCursor = {{ {round(cursor[0] + camera_offset[0])}, {round(cursor[1] + camera_offset[1])} }};\n'


def confirmation_data(nodes):
    menu_script = (SOURCE / 'scripts/Menu/menu_player.gd').read_text(encoding='utf-8')
    offsets = re.search(r'instance\.global_position = player_sprite\.global_position \+ '
                        r'(Vector2\([^\n]+\)) \+ (Vector2\([^\n]+\))', menu_script).groups()
    # The new shot is positioned before add_child(), so its assigned position becomes local.
    anchor = godot.world_pos(nodes['MenuPlayer'], nodes)
    dx, dy = (sum(values) for values in zip(anchor, *map(numbers, offsets), strict=True))
    yield f'constexpr MenuPoint titleShotOffset = {{ {round(dx)}, {round(dy)} }};\n'
    shot_script = (SOURCE / 'scripts/FX/main_menu_charge_shot.gd').read_text(encoding='utf-8')
    speed = int(re.search(r'var speed: int = (\d+)', shot_script)[1])
    launch_frame = int(re.search(r'animation == "startingShot" and frame == (\d+)', shot_script)[1])
    yield f'constexpr int titleShotSpeed = {speed};\n'
    yield f'constexpr int titleShotLaunchFrame = {launch_frame};\n'
    for name, timer in (('titleShotImpactTick', 'createShotTimer1'), ('titleConfirmDelay', 'transitionTimer')):
        duration = float(nodes[f'MenuPlayer/{timer}'].props.get('wait_time', 1.0))
        yield f'constexpr int {name} = {round(duration * TICK_RATE)};\n'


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


def title_label_mask(font, text):
    masks = []
    pen = 0
    for char in text:
        glyph = font.glyph(char)
        if glyph.mask.width:
            masks.append((glyph.mask, pen + glyph.x, glyph.y))
        pen += glyph.advance
    left = min(x for _, x, _ in masks)
    top = min(y for _, _, y in masks)
    right = max(x + mask.width for mask, x, _ in masks)
    bottom = max(y + mask.height for mask, _, y in masks)
    face = Image.new('L', (right - left, bottom - top))
    for mask, x, y in masks:
        face.paste(mask, (x - left, y - top), mask)
    return face


def title_label_art(face, reference):
    colors = Counter(pixel for pixel in reference.getdata() if pixel[3] > 127)
    shadow, middle, shine = sorted((color for color, _ in colors.most_common(3)), key=lambda color: sum(color[:3]))
    w, h = face.size
    sprite = Image.new('RGBA', (w + 1, h + 1))
    sprite.paste(shadow, (0, 1, w, h + 1), face)
    sprite.paste(shadow, (1, 1, w + 1, h + 1), face)
    for y in range(h):
        color = shine if 2 * h <= 7 * y < 4 * h else middle
        sprite.paste(color, (0, y, w, y + 1), face.crop((0, y, w, y + 1)))
    return sprite


def main_choices(atlas, nodes, exts, camera_offset):
    translations = read_catalogue()
    by_language = [[] for _ in LANGUAGES]
    fonts = {}
    for base, key in TITLE_CHOICES:
        references = []
        for color in ('Blue', 'Gold'):
            path = f'MenuPlayer/{base}{color}'
            node = nodes[path]
            at = tuple(a + b for a, b in zip(scene_position(nodes, path), camera_offset))
            source = SOURCE / godot.res_path(node.props['texture'], exts)
            original = centered(atlas, node, exts, at)
            references.append((source, original, at[1]))
        for i, lang in enumerate(LANGUAGES):
            entries = []
            face = None
            for source, original, center_y in references:
                localized = source.parent / lang / source.name
                if lang == 'en':
                    entries.append(original)
                    continue
                if localized.is_file():
                    rect = add_image(atlas, localized)
                else:
                    if face is None:
                        if lang not in fonts:
                            fonts[lang] = LocaleFont(lang, menu=True)
                        text = translations[key][i].upper()
                        face = title_label_mask(fonts[lang], visual_line(text) if lang == 'ar' else text)
                    rect = atlas.add(title_label_art(face, atlas.images[original[0]]))
                sprite = atlas.images[rect]
                # Godot keeps the left edge fixed when it swaps the translated sprite.
                x, y = original[1], math.floor(center_y - sprite.height / 2)
                assert 0 <= x < x + sprite.width <= VIEW_SIZE[0]
                assert 0 <= y < y + sprite.height <= VIEW_SIZE[1]
                entries.append((rect, x, y))
            by_language[i].append('{ ' + ', '.join('{ ' + ', '.join(map(str, entry)) + ' }'
                                                  for entry in entries) + ' }')
    yield table(f'TitleChoice titleChoices[][{len(TITLE_CHOICES)}]', by_language)
    origin = godot.vec(nodes['MenuPlayer/StartGameGold'], 'position')[1]
    yield table('int titleCursorOffsets[]', [
        (round(godot.vec(nodes[f'MenuPlayer/{name}Gold'], 'position')[1] - origin),)
        for name in ('StartGame', 'Options', 'Achievements', 'Quit')
    ])


def option_labels(atlas, nodes, exts, resources):
    translations = read_catalogue()
    style_resources = dict(sections((SOURCE / OPTIONS).read_text(encoding='utf-8')))
    stops, bands, depth = text_style(nodes['Text/Language'].props, style_resources)
    text_origin = position(nodes, 'Text')[0]
    extra_fonts = {lang: LocaleFont(lang, menu=True) for lang in LANGUAGES if lang not in LATIN_LANGUAGES}

    def width(font, text):
        return font.width(text) if isinstance(font, LocaleFont) else font.getlength(text)

    def styled(font, value, lang):
        if lang == "ar":
            return extra_fonts[lang], visual_line(value.upper())
        return extra_fonts.get(lang, font), value.upper()

    def render(font, text, color, x, y):
        # Leave room around the first and last glyph for the shader's outline and depth.
        pad = 2
        tinted = [tuple(round(a * b / 255) for a, b in zip(band, color)) for band in bands]
        if isinstance(font, LocaleFont):
            masks = []
            pen = 0
            for char in text:
                glyph = font.glyph(char)
                if glyph.mask.width:
                    masks.append((glyph.mask, pen + glyph.x, glyph.y))
                pen += glyph.advance
            left_margin = max(0, -min(gx for _, gx, _ in masks))
            top_margin = max(0, -min(gy for _, _, gy in masks))
            size = (max(pen, max(gx + mask.width for mask, gx, _ in masks)) + left_margin + 2 * pad + depth,
                    max(gy + mask.height for mask, _, gy in masks) + top_margin + 2 * pad)
            image = shade_glyphs([(mask, gx + left_margin + pad, gy + top_margin + pad)
                                  for mask, gx, gy in masks], size, stops, tinted, depth)
            x -= left_margin
            y -= top_margin
        else:
            size = (math.ceil(font.getlength(text)) + 2 * pad + depth, font.getbbox(text)[3] + 2 * pad)
            image = bake_text_line(text, font, size, pad, stops, tinted, depth, left=pad)
        left, top, right, bottom = bounds = image.getbbox()
        x, y = round(x) - pad + left, round(y) - pad + top
        if not (x >= 0 and x + right - left <= VIEW_SIZE[0] and y >= 0 and y + bottom - top <= VIEW_SIZE[1]):
            raise ValueError(f"Options label falls outside the game viewport: {text!r}")
        return atlas.add(image.crop(bounds)), x, y

    def image_initializer(placement):
        return '{ ' + ', '.join(map(str, placement)) + ' }'

    groups = (
        ('optionCategories', (('VideoOptions', 'optionsVideoOptions'), ('Language', 'optionsLanguage'),
                              ('SaveManagement', 'optionsSaveManagement'), ('Exit', 'optionsExit'))),
        ('optionVideoRows', (('Particles', 'optionsParticles'), ('Lighting', 'optionsLighting'),
                             ('DisplayFps', 'optionsDisplayFps'), ('LowHealthPulse', 'optionsLowHealthPulse'),
                             ('VideoExit', 'optionsExit'))),
    )
    white = (255, 255, 255, 255)
    pitch = 14

    for group, rows in groups:
        first_y = position(nodes, 'Text/' + rows[0][0])[1]
        by_language = [[] for _ in LANGUAGES]
        for i, (name, key) in enumerate(rows):
            node = nodes['Text/' + name]
            font, top, _, _, _ = label_style(node, resources, exts)
            right = text_origin + float(node.props['offset_right'])
            y = first_y + i * pitch
            for lang, labels, value in zip(LANGUAGES, by_language, translations[key]):
                face, text = styled(font, value, lang)
                x = right - width(face, text)
                labels.append(image_initializer(render(face, text, white, x, y + top)))
        yield table(f'MenuImage {group}[][{len(rows)}]', [tuple(labels) for labels in by_language])
        if group == 'optionVideoRows':
            yield table('int optionVideoY[]', [(first_y + i * pitch,) for i in range(len(rows))])

    node = nodes['Text/LanguageSet']
    font, top, _, blue, _ = label_style(node, resources, exts)
    yield 'constexpr u32 optionBlue = 0x{:08X}u;\n'.format(int.from_bytes(bytes(blue), 'little'))
    x = position(nodes, 'Text/LanguageSet')[0]
    y = position(nodes, 'Text/VideoOptions')[1] + pitch + top
    values = []
    for i, lang in enumerate(LANGUAGES):
        label = lang if lang in LATIN_LANGUAGES else translations['optionsLanguageSet'][i]
        face, text = styled(font, label, lang)
        values.append(render(face, text, white, x, y))
    # The language code uses the same blue as the rows and gold when selected.
    yield table('MenuImage optionLanguageValues[]', values)

    warning = (255, 181, 111, 255)
    notices = []
    for i, lang in enumerate(LANGUAGES):
        labels = []
        for key, y in (('saveFailed', 145), ('saveRetryDiscard', 159)):
            face, text = styled(font, translations[key][i], lang)
            labels.append(image_initializer(render(face, text, warning, (VIEW_SIZE[0] - width(face, text)) / 2, y)))
        notices.append(tuple(labels))
    yield table('MenuImage optionSaveNotice[][2]', notices)


def options_art(atlas, nodes, exts, resources):
    title = centered(atlas, nodes['Title'], exts, position(nodes, 'Title'))
    yield table('MenuImage optionsTitle[1]', [title])
    box = [add_image(atlas, SOURCE / godot.res_path(nodes[f'particlesCheckbox{variant}'].props['texture'], exts))
           for variant in ('Blue', 'Gold', 'CheckedBlue', 'CheckedGold')]
    yield table('int optionsCheckboxes[]', [(rect,) for rect in box])
    checkbox_x = position(nodes, 'particlesCheckboxBlue')[0]
    yield f'constexpr int optionsCheckboxX = {checkbox_x};\n'
    yield from option_labels(atlas, nodes, exts, resources)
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
            *confirmation_data(nodes),
            *logo_timeline(atlas, nodes, exts, tracks, events, offset)]
    animated_rects = set(range(len(atlas.images)))
    data.extend(main_choices(atlas, nodes, exts, offset))
    data.extend(options_art(atlas, option_nodes, option_exts, option_resources))
    for label, path in (('titleBarRect', 'GPU_FX_Bars'), ('menuDustRect', 'GPUParticles2D4')):
        rect = add_image(atlas, SOURCE / godot.res_path(nodes[path].props['texture'], exts))
        animated_rects.add(rect)
        data.append(f'constexpr int {label} = {rect};\n')
    data.append(title_bars(nodes, resources, tracks, offset))
    # Keep the margin for moving and scaled art. The labels are drawn at 1:1 with nearest filtering.
    for rect in animated_rects:
        atlas.images[rect] = ImageOps.expand(atlas.images[rect], border=1)
    atlas_output(atlas, 'main_menu')
    for rect in animated_rects:
        x, y, w, h = atlas.rects[rect]
        atlas.rects[rect] = (x + 1, y + 1, w - 2, h - 2)
    data.append(table('BossRect mainMenuRects[]', atlas.rects))
    output = ROOT / 'generated/main_menu_data.h'
    content = '\n'.join(data)
    if not output.is_file() or output.read_text(encoding='utf-8') != content:
        output.write_text(content, encoding='utf-8')


if __name__ == '__main__':
    main()
