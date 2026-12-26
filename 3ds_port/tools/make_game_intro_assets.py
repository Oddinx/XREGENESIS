"""Export the message timeline and its artwork from the local Godot scene."""
import csv
import re
import wave

from PIL import Image, ImageDraw

import audit_godot_stage as godot
from godot_timeline import numbers, property_value, read_tracks
from make_fire_boss_assets import BossAtlas
from make_game_ending_assets import credit_font, label_line, table, wrap_lines
from make_sigma_boss_assets import resource, scene_resources
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image
from sigma4_boss_assets import SOURCE, ROOT, atlas_output, frames_for, sprite_set

SCENE = 'scenes/Cutscenes/game_intro.tscn'
SCROLL = 'introduction/introDescription'
LOGOS = {'CapcomLogo': 'CAPCOM_', 'AFanGame/JustinRoss': 'JUSTIN_'}
EVENT_NAMES = {
    '_play_justin_anim': 'JustinPlay',
    '_player_capcom_song': 'CapcomSong',
    '_play_capcom_animation': 'CapcomPlay',
    '_play_music': 'DialogSong',
    '_play_intro_data_sfx': 'DataSound',
    '_text_is_on_scren': 'GlitchStart',
    '_text_is_not_on_scren': 'GlitchStop',
    '_fade_music': 'MusicFade',
    '_return_to_main_screen': 'Exit',
}

# After normalizing the PC capture to the game viewport, the baselines are
# 20 pixels apart. FreeType's metrics alone give 16 with this FontVariation.
SCROLL_LINE_PITCH = 20
SCREEN_HEIGHT = 240

def named_animation(resources, name):
    animation, = (raw for raw in resources.values()
                  if property_value(raw, 'resource_name') == f'"{name}"')
    return animation


def dual_scroll_extra_time(tracks):
    scroll = tracks[f'{SCROLL}:position']
    assert len(scroll.times) == 2 and scroll.interpolation == 1 and scroll.transitions[0] == 1
    distance = scroll.values[0][1] - scroll.values[1][1]
    assert distance > 0
    return SCREEN_HEIGHT * (scroll.times[1] - scroll.times[0]) / distance


def sound_duration(name):
    with wave.open(str(SOURCE / 'assets/sounds' / f'{name}.wav')) as clip:
        return cpp_float(clip.getnframes() / clip.getframerate())


def sample_gradient(stops, u):
    stop = next((i for i, row in enumerate(stops) if row[0] >= u), len(stops) - 1)
    a, b = stops[max(0, stop - 1)], stops[stop]
    t = max(0, min(1, (u - a[0]) / (b[0] - a[0]))) if b[0] != a[0] else 0
    return tuple(l + (r - l) * t for l, r in zip(a[1:], b[1:]))


def scroll_line(atlas, font, text, color, shadow, center, y, gradient):
    left, top, right, bottom = font.getbbox(text)
    size = (right - left, bottom - top)
    alpha = Image.new('L', size)
    ImageDraw.Draw(alpha).text((-left, -top), text, fill=255, font=font)
    sprite = Image.new('RGBA', (size[0] + 1, size[1] + 1))
    shaded = Image.new('RGBA', size)
    for row in range(size[1]):
        # The ShaderMaterial samples its front gradient from bottom to top.
        rgb = sample_gradient(gradient, 1 - row / max(1, size[1] - 1))
        shade = tuple(round(c * v) for c, v in zip(color[:3], rgb))
        shaded.paste((*shade, 255), (0, row, size[0], row + 1))
    shaded.putalpha(alpha)
    cast = Image.new('RGBA', size, shadow)
    cast.putalpha(alpha)
    sprite.alpha_composite(cast, (1, 1))
    sprite.alpha_composite(shaded)
    return atlas.add(sprite), round(center - font.getlength(text) / 2 + left), round(y + top)


def labels(atlas, nodes, resources, exts):
    with (SOURCE / 'translations/translations.csv').open(encoding='utf-8-sig', newline='') as file:
        english = {row['key']: row['en'] for row in csv.DictReader(file)}
    for path, name, key in ((SCROLL, 'introScrollLines', 'introScroll'),
                            ('InspiredBy', 'introInspiredLabel', 'introInspiredBy'),
                            ('AFanGame', 'introFanLabel', 'introFanGameBy')):
        props = nodes[path].props
        font, top, bottom = credit_font(props['theme_override_fonts/font'],
                                        int(props['theme_override_font_sizes/font_size']), exts, resources)
        color, shadow = (tuple(round(255 * v) for v in numbers(props[f'theme_override_colors/{prop}']))
                         for prop in ('font_color', 'font_shadow_color'))
        left = float(props.get('offset_left', 0))
        width = float(props['offset_right']) - left
        text = english[key]
        if path == SCROLL:
            width = numbers(props['custom_maximum_size'])[0]
            parent = nodes['introduction'].props
            x, y = float(parent['offset_left']), float(parent['offset_top']) + top
            material = resource(resources, props['material'])
            gradient = gradient_keys(resources, property_value(material, 'shader_parameter/front_tex'))
            # This width reproduces the wrap in the Compatibility renderer while
            # centering in the full Label bounds.
            wrap_width = width - float(props['theme_override_font_sizes/font_size'])
            rows = [scroll_line(atlas, font, line, color, shadow, x + width * 0.5,
                                y + index * SCROLL_LINE_PITCH, gradient)
                    for index, line in enumerate(wrap_lines(text, font, wrap_width)) if line]
        else:
            y = float(props['offset_top']) + top
            if path == 'AFanGame':
                x = left + (width - font.getlength(text)) * 0.5
                rows = [label_line(atlas, font, char, color, shadow, x + font.getlength(text[:index]), y)
                        if char != ' ' else (-1, 0, 0) for index, char in enumerate(text)]
            else:
                rows = [label_line(atlas, font, text, color, shadow, left, y, width)]
        yield table(f'IntroImage {name}[]', rows)


def key_table(tracks, name, path, component=None):
    track = tracks[path]
    assert not track.discrete and track.interpolation == 1 and all(t == 1 for t in track.transitions)
    values = track.values if component is None else [v[component] for v in track.values]
    return table(f'IntroKey {name}[]', [tuple(map(cpp_float, row)) for row in zip(track.times, values)])


def gradient_keys(resources, ref):
    gradient = resource(resources, property_value(resource(resources, ref), 'gradient'))
    times = numbers(property_value(gradient, 'offsets'))
    rgba = numbers(property_value(gradient, 'colors'))
    assert len(rgba) == 4 * len(times)
    return [(time, *rgba[4 * i:4 * i + 4]) for i, time in enumerate(times)]


def particle_layers(atlas, nodes, resources, exts, tracks, end):
    layers = []
    names = ('BackgroundFX2', 'BackgroundFX3', 'BackgroundFX', 'GPUParticles2D')
    for index, name in enumerate(names):
        node = nodes[name]
        material = resource(resources, node.props['process_material'])
        visual = node.props['texture']
        ramp = property_value(material, 'color_ramp')
        colors = gradient_keys(resources, ramp) if ramp else [(0, 1, 1, 1, 1), (1, 1, 1, 1, 1)]
        speed = float(property_value(material, 'anim_speed_min', '0'))
        if name == 'BackgroundFX3':
            path = SOURCE / godot.res_path(visual, exts)
            animation = resource(resources, node.props['material'])
            count = int(property_value(animation, 'particles_anim_h_frames'))
            with Image.open(path) as image:
                w = image.width // count
                rects = [add_image(atlas, path, (i * w, 0, (i + 1) * w, image.height)) for i in range(count)]
            curve_tex = resource(resources, property_value(material, 'anim_speed_curve'))
            curve = resource(resources, property_value(curve_tex, 'curve'))
            points = re.findall(r'Vector2\(([^)]+)\), 0\.0, 0\.0, 0, 0', property_value(curve, '_data'))
            assert len(points) == int(property_value(curve, 'point_count'))
            yield table('IntroKey introBubbleCurve[]',
                        [tuple(cpp_float(float(value)) for value in point.split(',')) for point in points])
        elif name == 'GPUParticles2D':
            # Preserve the dim warm stops below RGBA5551's one-bit alpha cutoff.
            # The 3DS adds the premultiplied light over the scene.
            stops = gradient_keys(resources, visual)
            pixels = []
            width = 256
            for x in range(width):
                r, g, b, a = sample_gradient(stops, x / (width - 1))
                pixels.append((round(r * a * 255), round(g * a * 255), round(b * a * 255), 255))
            image = Image.new('RGBA', (width, 1))
            image.putdata(pixels)
            rects = [atlas.add(image)]
        else:
            if visual.startswith('SubResource'):
                imported = property_value(resource(resources, visual), 'load_path').strip('"')
                visual = nodes['BackgroundFX'].props['texture']
                assert imported.split('/')[-1].startswith((SOURCE / godot.res_path(visual, exts)).name + '-')
            rects = [add_image(atlas, SOURCE / godot.res_path(visual, exts))]
        yield table(f'int introParticleRects{index}[]', [(rect,) for rect in rects])
        yield table(f'IntroColorKey introParticleColors{index}[]',
                    [tuple(map(cpp_float, row)) for row in colors])
        track = tracks[f'{name}:emitting']
        start = track.times[track.values.index(True)]
        stop = next((time for time, active in zip(track.times, track.values)
                     if time > start and not active), end)
        extent_x, extent_y, _ = numbers(property_value(material, 'emission_box_extents'))
        sx, sy, _ = numbers(property_value(material, 'emission_shape_scale', 'Vector3(1, 1, 1)'))
        gravity = numbers(property_value(material, 'gravity', 'Vector3(0, 98, 0)'))[1]
        values = (*godot.vec(node, 'position'), extent_x * sx, extent_y * sy, gravity,
                  float(property_value(material, 'scale_min', '1')),
                  float(property_value(material, 'scale_max', '1')),
                  float(node.props.get('lifetime', 1)), start, stop, speed)
        layers.append((f'introParticleRects{index}', len(rects), f'introParticleColors{index}', len(colors),
                       int(node.props.get('amount', 8)), *map(cpp_float, values)))
    yield table('IntroParticleLayer introParticleLayers[]', layers)


def main():
    exts, _, _ = godot.parse(SOURCE / SCENE)
    nodes, resources = scene_resources(SCENE)
    tracks, events = read_tracks(named_animation(resources, 'message'))
    scroll = tracks[f'{SCROLL}:position']
    extra_time = dual_scroll_extra_time(tracks)
    assert set(EVENT_NAMES) == {method for _, method in events}
    times = dict((method, time) for time, method in events)
    transitions = 'scenes/Menu/transition_screen.tscn'
    _, resources_transition = scene_resources(transitions)
    fade, finish = read_tracks(named_animation(resources_transition, 'transition'))
    constants = {EVENT_NAMES[method]: cpp_float(time) for time, method in events}
    constants.update(
        FadeDuration=cpp_float(fade['ColorRect:modulate'].times[1]),
        RevealStart=cpp_float(fade['ColorRect:modulate'].times[2]),
        Covered=cpp_float(dict((method, time) for time, method in finish)['_change_scene']),
        GlitchInterval=cpp_float(float(nodes['textFXHowOftenTimer'].props['wait_time'])),
        GlitchDuration=cpp_float(float(nodes['textFXHowLongTimer'].props['wait_time'])),
        ShineTail=sound_duration('shine'), DataTail=sound_duration('IntroDataScreen'),
        ClickTail=sound_duration('click'),
    )
    atlas = BossAtlas(512, 512)
    wanted, poses, specs = sprite_set({SCENE: LOGOS}, 'INTRO_')
    steps, clips = frames_for(atlas, wanted, specs)
    fan = nodes['AFanGame'].props
    justin = poses['INTRO_JUSTIN_DEFAULT']
    poses['INTRO_JUSTIN_DEFAULT'] = (justin[0], cpp_float(float(fan['offset_top']) +
                                     float(justin[1].rstrip('f'))), *justin[2:])
    light_scene = SOURCE / godot.instance_path(nodes['AFanGame/JustinRoss/SmallLight'], exts).removeprefix('res://')
    light_exts, _, light_nodes = godot.parse(light_scene)
    light = next(iter(light_nodes.values()))
    gradient = add_image(atlas, SOURCE / godot.res_path(light.props['texture'], light_exts))
    data = [
        '#pragma once\n\n// Generated from game_intro.tscn and the English translation.\n',
        *(f'constexpr float intro{k} = {v};\n' for k, v in constants.items()),
        f'constexpr int introScreenHeight = {SCREEN_HEIGHT};\n',
        f'constexpr float introDualScrollSeconds = {cpp_float(extra_time)};\n',
        table('IntroKey introDualScrollY[]', [
            tuple(map(cpp_float, (scroll.times[0], scroll.values[0][1] + SCREEN_HEIGHT))),
            tuple(map(cpp_float, (scroll.times[1] + extra_time, scroll.values[1][1]))),
        ]),
        'enum IntroClip { ' + ', '.join(name for name, *_ in clips) + ' };\n',
        table('BossStep introSteps[]', steps),
        table('BossClip introClips[]', [clip[1:] for clip in clips]),
        table('BossPose introPoses[]', [poses[name] for name, *_ in clips]),
        f'constexpr int introLightRect = {gradient};\n',
        *labels(atlas, nodes, resources, exts),
        *particle_layers(atlas, nodes, resources, exts, tracks, times['_return_to_main_screen']),
    ]
    for name, path, component in (
        ('ScrollX', f'{SCROLL}:position', 0), ('ScrollY', f'{SCROLL}:position', 1),
        ('CapcomColor', 'CapcomLogo:modulate', 0), ('CapcomAlpha', 'CapcomLogo:modulate', 3),
        ('InspiredAlpha', 'InspiredBy:modulate', 3), ('FanAlpha', 'AFanGame:modulate', 3),
        ('FanReveal', 'AFanGame:visible_ratio', None),
        ('JustinAlpha', 'AFanGame/JustinRoss:modulate', 3),
        ('LightX', 'AFanGame/JustinRoss/SmallLight:position', 0),
        ('LightY', 'AFanGame/JustinRoss/SmallLight:position', 1),
    ):
        data.append(key_table(tracks, f'intro{name}', path, component))
    atlas_output(atlas, 'game_intro')
    data.append(table('BossRect introRects[]', atlas.rects))
    output = ROOT / 'generated/game_intro_data.h'
    content = '\n'.join(data)
    if not output.is_file() or output.read_text(encoding='utf-8') != content:
        output.write_text(content, encoding='utf-8')


if __name__ == '__main__':
    main()
