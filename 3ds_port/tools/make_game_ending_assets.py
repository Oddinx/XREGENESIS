"""Pack the original ending layers, labels, sprites and timeline for the 3DS."""
import csv
import json
import re
from dataclasses import replace

from PIL import Image, ImageDraw, ImageFont

import audit_godot_stage as godot
from cutscene_tiles import read_tiles
from godot_timeline import numbers, read_tracks
from make_fire_boss_assets import BossAtlas
from make_gameplay_assets import sections, table_rows
from make_loc_assets import LANGUAGES, LATIN_LANGUAGES, bitmap_advances, read_catalogue, wrap_localized
from loc_font_assets import LocaleFont
from make_sigma_boss_assets import floats, resource, scene_resources
from make_stage_assets import find_devkitpro, find_tex3ds
from make_swamp_stage_assets import cpp_float
from make_water_stage_assets import export_texture
from make_x_assets import SHEET_JSON, load_atlas_margins
from sigma4_boss_assets import ROOT, SOURCE, frames_for, sprite_set

SCENE = 'scenes/Cutscenes/game_ending.tscn'
SPRITES = {'Valley': 'VALLEY_', **{f'Fortress/DistantExplosion{i}': f'EXPLOSION_{i}_' for i in range(1, 4)}}
LAYERS = ('Sky', 'Mountains', 'Mountains2', 'Mountains3', 'Ground')
SCROLL = 'EndingDialog/MainScroll'
BLAST_PASSES = 5
PORT_CREDIT = 'creditsPort'
CREDIT_HAN_SIZE = 11
# Monochrome Noto Sans JP rasters for the two glyphs missing from Godot's CJKFallback.ttf.
# Entries are left and top offsets relative to the baseline, followed by pixel rows.
CREDIT_HAN_SUPPLEMENT = {
    '飞': (0, -9, ('#######....', '......#....', '......#.#..', '......##...',
                  '......#....', '......###..', '......#....', '.......#.#.',
                  '.......#.#.', '........##.')),
    '宇': (0, -9, ('.....#.....', '.##########', '.#........#', '.########.#',
                  '.....#.....', '.##########', '.....#.....', '.....#.....',
                  '.....#.....', '...###.....')),
}
# The reference Artwork screen has a 16 px row rhythm with a blank row below the title.
ARTWORK_ROWS = {'credits6': (3, 4, 5, 7, 9, 11), 'credits6/Name': (2, 6, 8, 10), 'credits6/Title': (0,)}
# Some authored name labels land on top of their track or artwork descriptions
# with the current fonts. Place those names on the corresponding empty body rows.
CREDIT_NAME_ROWS = {
    'credits4/Name': (None, 6),
    'credits5/Name': (None, 2),
    'credits5/Name2': (6, 11),
}


def table(declaration, rows):
    return f'constexpr {declaration} = {{\n{table_rows(rows)}\n}};\n'


def unpack_scene():
    exts, _, _ = godot.parse(SOURCE / SCENE)
    nodes, resources = scene_resources(SCENE)
    animation, = (raw for raw in resources.values() if raw.startswith('resource_name = "endingScene"'))
    return exts, nodes, resources, *read_tracks(animation)


def tiles(atlas, exts, nodes, resources, tracks):
    camera = tracks['../Camera:position'].values
    left, right = min(x for x, _ in camera) - 192, max(x for x, _ in camera) + 192
    top, bottom = min(y for _, y in camera) - 108, max(y for _, y in camera) + 108
    extent = (int(left), int(top - 16), int(right), int(bottom + 16))
    for layer in LAYERS:
        node = nodes[layer]
        dx, dy = map(int, godot.vec(node, 'position'))
        tint = numbers(node.props.get('modulate', 'Color(1, 1, 1, 1)'))
        canvas = Image.new('RGBA', (extent[2] - extent[0], extent[3] - extent[1]))
        for x, y, tex, _ in read_tiles(node, resources, exts):
            x += dx - extent[0]
            y += dy - extent[1]
            if x >= canvas.width or y >= canvas.height or x + tex.width <= 0 or y + tex.height <= 0:
                continue
            if tint != (1, 1, 1, 1):
                tex = Image.merge('RGBA', tuple(c.point(lambda value: round(value * a)) for c, a in zip(tex.split(), tint)))
            canvas.alpha_composite(tex, (x, y))
        rects = []
        for y in range(0, canvas.height, 128):
            for x in range(0, canvas.width, 128):
                chunk = canvas.crop((x, y, min(x + 128, canvas.width), min(y + 128, canvas.height)))
                bounds = chunk.getbbox()
                if bounds:
                    rects.append((atlas.add(chunk.crop(bounds)), x + extent[0] + bounds[0], y + extent[1] + bounds[1]))
        yield table(f'EndingTile ending{layer}[]', rects)


def wrap_lines(text, font, width):
    lines = []
    for paragraph in text.split('\n'):
        line = ''
        for word in paragraph.split():
            combined = f'{line} {word}'.lstrip()
            if line and font.getlength(combined) > width:
                lines.append(line)
                line = word
            else:
                line = combined
        lines.append(line)
    return lines


def credit_font(ref, size, exts, resources):
    spacing_top = 0
    spacing_bottom = 0
    while True:
        if ref.startswith('SubResource'):
            variation = resource(resources, ref)
        else:
            path = SOURCE / godot.res_path(ref, exts)
            if path.suffix != '.tres':
                break
            variation = path.read_text(encoding='utf-8')
            exts, _, _ = godot.parse(path)
        spacing = dict(re.findall(r'^spacing_(top|bottom) = (-?\d+)', variation, re.M))
        spacing_top += int(spacing.get('top', 0))
        spacing_bottom += int(spacing.get('bottom', 0))
        ref = re.search(r'^base_font = (.+)', variation, re.M)[1]
    return ImageFont.truetype(str(path), size), spacing_top, spacing_bottom


def mixed_credit_line(atlas, font, han_font, text, color, shadow, x, y, centered_width):
    runs = []
    advance = 0.0
    for run in re.split(r'([\u3400-\u9fff])', text):
        if not run:
            continue
        is_han = re.fullmatch(r'[\u3400-\u9fff]', run) is not None
        if run in CREDIT_HAN_SUPPLEMENT:
            left, top, rows = CREDIT_HAN_SUPPLEMENT[run]
            mask = Image.frombytes('L', (len(rows[0]), len(rows)),
                                   bytes(255 if value == '#' else 0 for row in rows for value in row))
            width = CREDIT_HAN_SIZE
        else:
            face = han_font if is_han else font
            mode = '1' if is_han else 'L'
            glyph = face.getmask(run, mode=mode)
            if is_han and bytes(glyph) == bytes(face.getmask('\U0010ffff', mode=mode)):
                raise ValueError(f'No ending credits glyph for {run!r}')
            left, top, _, _ = face.getbbox(run, mode=mode, anchor='ls')
            mask = Image.frombytes('L', glyph.size, bytes(glyph))
            width = face.getlength(run)
        runs.append((round(advance) + left, top + int(is_han), mask))
        advance += width

    left = min(rx for rx, _, _ in runs)
    top = min(ry for _, ry, _ in runs)
    right = max(rx + mask.width for rx, _, mask in runs)
    bottom = max(ry + mask.height for _, ry, mask in runs)
    sprite = Image.new('RGBA', (right - left + 1, bottom - top + 1))
    for rgba, offset in ((shadow, 1), (color, 0)):
        for rx, ry, mask in runs:
            glyph = Image.new('RGBA', mask.size, rgba)
            glyph.putalpha(mask.point(lambda value: round(value * rgba[3] / 255)))
            sprite.alpha_composite(glyph, (rx - left + offset, ry - top + offset))
    if centered_width:
        x += (centered_width - advance) / 2
    return atlas.add(sprite), round(x + left), round(y + font.getmetrics()[0] + top)


def label_line(atlas, font, text, color, shadow, x, y, centered_width=0, han_font=None):
    if han_font is not None and re.search(r'[\u3400-\u9fff]', text):
        return mixed_credit_line(atlas, font, han_font, text, color, shadow, x, y, centered_width)
    box = font.getbbox(text)
    sprite = Image.new('RGBA', (max(1, box[2] - box[0] + 1), max(1, box[3] - box[1] + 1)))
    draw = ImageDraw.Draw(sprite)
    draw.text((1 - box[0], 1 - box[1]), text, font=font, fill=shadow)
    draw.text((-box[0], -box[1]), text, font=font, fill=color)
    if centered_width:
        x += (centered_width - font.getlength(text)) / 2
    return atlas.add(sprite), round(x + box[0]), round(y + box[1])


def make_labels(atlas, exts, nodes, resources):
    title_keys = dict(zip(('credits1/credits1', 'credits2/Title', 'credits6/Title', 'credits7/Title',
                           'credits8/Title', 'credits9'), (f'creditsTitle{i}' for i in range(1, 7))))
    with (SOURCE / 'translations/translations.csv').open(encoding='utf-8', newline='') as file:
        translations = {row[0]: row[1] for row in csv.reader(file) if len(row) >= 2}
    raw = (SOURCE / SCENE).read_text(encoding='utf-8')
    labels, parts, body_lines = [], [], {}
    artwork_styles = {}
    localized_scroll = ''
    for section, values in sections(raw):
        node = re.match(r'node name="([^"]+)" type="Label" parent="(EndingDialog[^\"]*)"', section)
        if not node:
            continue
        path = f'{node[2]}/{node[1]}'
        group = path.split('/')[1]
        props = nodes[path].props
        item = path.removeprefix('EndingDialog/')
        raw_text = re.search(r'^text = "((?:[^"\\]|\\.)*)"', values, re.M)[1]
        text = translations['endingScroll'] if path == SCROLL else translations.get(title_keys.get(item), raw_text)
        text = text.replace('\\n', '\n').replace('\\"', '"')
        size = int(props['theme_override_font_sizes/font_size'])
        font, top, bottom = credit_font(props['theme_override_fonts/font'], size, exts, resources)
        han_font = (ImageFont.truetype(str(SOURCE / 'assets/fonts/CJKFallback.ttf'), CREDIT_HAN_SIZE)
                    if item == 'credits8' else None)
        height = sum(font.getmetrics()) + top + bottom + int(props.get('theme_override_constants/line_spacing', 0))
        if item in ('credits5', 'credits7'):
            height = 15
        width = round(float(props['offset_right']) - float(props['offset_left']))
        lines = wrap_lines(text, font, width) if path == SCROLL else text.split('\n')
        if node[2] == 'EndingDialog':
            body_lines[group] = (lines, height)
        name_rows = iter(CREDIT_NAME_ROWS.get(item, ()))
        artwork_rows = iter(ARTWORK_ROWS.get(item, ()))
        centered = props.get('horizontal_alignment') == '1'
        color = tuple(round(value * 255) for value in numbers(props.get('theme_override_colors/font_color', 'Color(1, 1, 1, 1)')))
        shadow = tuple(round(value * 255) for value in numbers(props['theme_override_colors/font_shadow_color']))
        if item in ARTWORK_ROWS:
            artwork_styles[item] = (font, width, color, shadow)
        local_x = float(props.get('offset_left', 0)) if node[2] != 'EndingDialog' else 0
        local_y = float(props.get('offset_top', 0)) if node[2] != 'EndingDialog' else 0
        first = len(parts)
        for row, line in enumerate(lines):
            if not line.strip():
                continue
            y = local_y + top + height * row
            if item in ARTWORK_ROWS:
                y = 16 * next(artwork_rows) + top
            elif item in CREDIT_NAME_ROWS:
                slot = next(name_rows)
                if slot is not None:
                    body, body_height = body_lines[group]
                    assert not body[slot].strip(), (item, slot)
                    y = body_height * slot
            parts.append(label_line(atlas, font, line, color, shadow, local_x, y, width if centered else 0, han_font))
        key = 'endingScroll' if path == SCROLL else title_keys.get(item)
        if path == SCROLL:
            localized_scroll = scroll_rows(width, (len(lines) - 1) * height)
        rgba = int.from_bytes(bytes(color), 'little')
        caption = ("LocKey::" + (key or 'Count'), round(local_x), parts[first][2], width,
                   'true' if centered else 'false', f'0x{rgba:08X}u')
        labels.append((group, first, len(parts), caption))
    first = len(parts)
    font, width, _, shadow = artwork_styles['credits6/Title']
    parts.append(label_line(atlas, font, '- 3DS PORT -', (244, 119, 184, 255), shadow, 0, 0, width))
    font, width, _, shadow = artwork_styles['credits6/Name']
    parts.append(label_line(atlas, font, '-Oddinx-', (255, 255, 255, 255), shadow, 0, 32, width))
    labels.append((PORT_CREDIT, first, len(parts), ('LocKey::Count', 0, 0, 0, 'false', 0)))
    dialog = (SOURCE / 'scripts/Cutscenes/Dialogs/Credits/credits_zero.tres').read_text(encoding='utf-8')
    lines = [('DLG_ZERO', f"LocKey::{key}") for key in re.findall(r'text = "([^\"]+)"', dialog)]
    bottoms = {}
    for group, first, last, _ in labels:
        bottoms[group] = max(bottoms.get(group, 0), *(y + atlas.images[rect].height for rect, _, y in parts[first:last]))
    art = table('EndingTile endingText[]', parts) + table('DialogLine endingZeroDialog[]', lines)
    return art + localized_scroll, labels, bottoms


def scroll_rows(width, height):
    rows, ranges = [], []
    for lang, text in zip(LANGUAGES, read_catalogue()['endingScroll']):
        font = bitmap_advances() if lang in LATIN_LANGUAGES else LocaleFont(lang)
        wrapped = wrap_localized(text, lang, font, (width,))
        ranges.append((len(rows), len(rows) + len(wrapped)))
        rows.extend((json.dumps(line), round(index * height / max(1, len(wrapped) - 1)))
                    for index, line in enumerate(wrapped))
    return table('EndingScrollRow endingScrollRows[]', rows) + table('EndingScrollRange endingScrollRanges[]', ranges)


def timelines(tracks, events, labels, bottoms):
    last_page = tracks['../EndingDialog/credits8:position']
    thanks = tracks['../EndingDialog/credits9:position'].times[0]
    extra = thanks - last_page.times[0]
    tracks = dict(tracks)
    tracks[f'../EndingDialog/{PORT_CREDIT}:position'] = replace(last_page, times=tuple(t + extra for t in last_page.times))
    for group, bottom in bottoms.items():
        if not group.startswith('credits'):
            continue
        path = '../EndingDialog/' + group + ':position'
        track = tracks[path]
        x, y = track.values[-1]
        if y < 0 and y + bottom > 0:
            tracks[path] = replace(track, values=[*track.values[:-1], (x, -bottom)])
    for path in ('../EndingDialog/credits9:position', '../EndingDialog/credits9:modulate',
                 '../Valley:modulate', '../LeftHill:self_modulate', '../Ground:self_modulate'):
        track = tracks[path]
        tracks[path] = replace(track, times=tuple(t + extra if t >= thanks else t for t in track.times))
    events = [(t + extra if t >= thanks else t, method) for t, method in events]

    def motion(name, path):
        track = tracks[path]
        return table(f'EndingKey {name}[]', (map(cpp_float, (t, *value, ease)) for t, value, ease in
                                            zip(track.times, track.values, track.transitions)))

    def power(name, path):
        track = tracks[path]
        return table(f'EndingKey {name}[]', (map(cpp_float, (t, value[0] if isinstance(value, tuple) else value, 0, ease))
                     for t, value, ease in zip(track.times, track.values, track.transitions)))

    output = ''
    for name, path in (('endingCamera', 'Camera'), ('endingFortress', 'Fortress'), ('endingValley', 'Valley'),
                       ('endingTeleport', 'Teleport'), ('endingTextOrigin', 'EndingDialog'),
                       ('endingFarMountainShift', 'Mountains2'), ('endingNearMountainShift', 'Mountains3')):
        output += motion(name, '../' + path + ':position')
    output += power('endingBlastLight', '../ExplosionLight:energy')
    output += power('endingGroundShade', '../Ground:self_modulate')
    output += power('endingHillShade', '../LeftHill:self_modulate')
    for name, path, key in (('endingBeamStart', 'Teleport:visible', 0), ('endingBeamEnd', 'Teleport:visible', 1),
                            ('endingPlayerReveal', 'PlayerSprite:visible', 2), ('endingPlayerIdle', 'PlayerSprite:animation', 1)):
        output += f'constexpr int {name} = {round(tracks["../" + path].times[key] * 60)};\n'
    teleport = tracks['../PlayerSprite:frame']
    output += table('EndingFrame endingPlayerTeleport[]', ((round(t * 60), int(frame)) for t, frame in
                    zip(teleport.times, teleport.values) if t < teleport.times[-1]))
    output += table('EndingKey endingValleyTint[]', (map(cpp_float, (t, value[0], value[3], ease)) for t, value, ease in
        zip(tracks['../Valley:modulate'].times, tracks['../Valley:modulate'].values, tracks['../Valley:modulate'].transitions)))
    groups = sorted(set(group for group, _, _, _ in labels))
    for group in groups:
        output += motion('ending_' + group, '../EndingDialog/' + group + ':position')
    output += table('EndingLabel endingLabels[]', ((f'ending_{group}', f'endingCount(ending_{group})', first, last,
                                                    *caption) for group, first, last, caption in labels))
    for method, name in (('_play_music', 'endingMusic'), ('_fade_music', 'endingMusicOut'),
                         ('_stop_explosion_sfx', 'endingBlast'),
                         ('_check_purist_achievement', 'endingPurist'),
                         ('_play_kneel_anim', 'endingKneel'), ('_start_zero_run', 'endingZeroRun'), ('_zero_message', 'endingFinish')):
        time, = [t for t, m in events if m == method]
        output += f'constexpr int {name} = {round(time * 60)};\n'
    output += table('EndingKey endingThanksAlpha[]', (map(cpp_float, (t, color[3], 0, ease)) for t, color, ease in
        zip(tracks['../EndingDialog/credits9:modulate'].times, tracks['../EndingDialog/credits9:modulate'].values,
            tracks['../EndingDialog/credits9:modulate'].transitions)))
    return output


def player_placement(nodes):
    x, y = godot.vec(nodes['PlayerSprite'], 'position')
    animations = json.loads(SHEET_JSON.read_text(encoding='utf-8'))['animations']
    margins = load_atlas_margins()
    assert nodes['PlayerSprite'].props['flip_h'] == 'true'
    assert margins
    output = ''
    for anim in animations:
        if anim['name'] not in ('idle', 'kneelDown', 'teleportIn'):
            continue
        offsets = []
        for frame in anim['frames']:
            rect = tuple(frame[k] for k in ('x', 'y', 'w', 'h'))
            _, _, w, h = rect
            mx, my, mw, mh = margins[rect]
            offsets.append(cpp_float((w + mw) / 2 - mx - w / 2))
            if anim['name'] == 'idle' and len(offsets) == 1:
                # drawSprite uses a feet anchor, while this scene places the centered Aseprite canvas.
                output += floats('endingPlayerFeet', (x, round(y + my + h - (h + mh) / 2)))
        output += f'constexpr float ending_{anim["name"]}_x[] = {{ {", ".join(offsets)} }};\n'
    return output


def blast_light(atlas, exts, nodes, tracks):
    node = nodes['ExplosionLight']
    scene = godot.instance_path(node, exts).removeprefix('res://')
    light_exts, _, light_nodes = godot.parse(SOURCE / scene)
    light = light_nodes['.']
    assert light.props.get('range_item_cull_mask', '1') == '1'
    assert nodes['Sky'].props.get('light_mask', '1') == nodes['Fortress'].props.get('light_mask', '1') == '1'
    assert all(nodes[name].props['light_mask'] == '2' for name in LAYERS[1:])
    texture = godot.res_path(light.props['texture'], light_exts)
    peak = max(tracks['../ExplosionLight:energy'].values)
    with Image.open(SOURCE / texture) as asset:
        size = tuple(side * float(node.props['texture_scale']) for side in asset.size)
        gradient = asset.convert('L').resize((128, 128), Image.Resampling.BILINEAR)
    # Repeated dst * (1 + contribution) passes preserve the 16x light without clipping its falloff.
    single_pass = gradient.point(lambda v: round(((1 + peak * v / 255) ** (1 / BLAST_PASSES) - 1) * 255))
    rect = atlas.add(single_pass.convert('RGBA'))
    return (floats('endingExplosionLightSize', size)
            + f'constexpr int endingBlastLightRect = {rect}, endingBlastLightPasses = {BLAST_PASSES};\n'
            + f'constexpr float endingBlastLightPeak = {cpp_float(peak)};\n')


def explosion_audio(nodes, script):
    rows = []
    for i in range(1, 4):
        start = float(nodes[f'explosionSFXTimer{i}'].props['wait_time'])
        low, high = map(float, re.search(rf'explosion_sfx_timer_{i}\.wait_time = rng\.randf_range\(([^,]+), ([^)]+)\)', script).groups())
        rows.append((round(60 * start), cpp_float(low), cpp_float(high)))
    return table('EndingSoundTimer endingExplosionAudio[]', rows)


def main():
    exts, nodes, resources, tracks, events = unpack_scene()
    atlas = BossAtlas(1024, 1024)
    zero_source, = (SOURCE / '.godot/imported').glob('MMX Character Sprites Zero.aseprite-*.tscn')
    zero_scene = zero_source.relative_to(SOURCE).as_posix()
    wanted, poses, specs = sprite_set({SCENE: SPRITES, zero_scene: {'.': 'ZERO_'}}, 'ENDING_')
    wanted[zero_scene] = {key: name for key, name in wanted[zero_scene].items() if key[1] in ('idle', 'run', 'startStopRun')}
    steps, clips = frames_for(atlas, wanted, specs, canvas_margins=(zero_scene,))
    art = ''.join(tiles(atlas, exts, nodes, resources, tracks))
    text, labels, bottoms = make_labels(atlas, exts, nodes, resources)
    for name in ('Fortress', 'LeftHill', 'Teleport'):
        with Image.open(SOURCE / godot.res_path(nodes[name].props['texture'], exts)) as asset:
            image = asset.convert('RGBA')
        if nodes[name].props.get('flip_h') == 'true':
            image = image.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
        rect = atlas.add(image)
        art += f'constexpr int ending{name}Rect = {rect};\n'
    for name in ('LeftHill', 'PlayerSpriteZero', 'ExplosionLight'):
        art += floats('ending' + name + 'Position', godot.vec(nodes[name], 'position'))
    art += player_placement(nodes)
    panel = nodes['EndingDialog'].props
    art += floats('endingCreditsSize', tuple(float(panel['offset_' + end]) - float(panel['offset_' + start])
                                            for start, end in (('left', 'right'), ('top', 'bottom'))))
    zero_script = (SOURCE / 'scripts/Cutscenes/game_ending.gd').read_text(encoding='utf-8')
    art += explosion_audio(nodes, zero_script)
    destination, speed = re.search(r'player_sprite_zero\.global_position.x > (\d+):\n\s*player_sprite_zero\.global_position.x -= (\d+) \* delta', zero_script).groups()
    art += floats('endingZeroMovement', tuple(map(float, (destination, speed))))
    art += blast_light(atlas, exts, nodes, tracks)
    offsets = []
    for path, node in nodes.items():
        match = re.fullmatch(r'Fortress/DistantExplosion([123])(?:/DistantExplosion[123]-\d+)?', path)
        if match:
            x, y = godot.world_pos(node, nodes)
            fx, fy = godot.vec(nodes['Fortress'], 'position')
            offsets.append((f'ENDING_EXPLOSION_{match[1]}_DEFAULT', cpp_float(x - fx), cpp_float(y - fy)))
    art += table('EndingExplosion endingExplosions[]', offsets)
    for width, height in ((512, 512), (1024, 512), (1024, 1024)):
        try:
            atlas.layout(bounds=(width - 1, height - 1))
            break
        except ValueError:
            continue
    else:
        raise ValueError('Ending atlas overflow')
    assert all(0 <= x < x + w < width and 0 <= y < y + h < height for x, y, w, h in atlas.rects)
    export_texture(find_tex3ds(find_devkitpro()), 'game_ending', atlas.image.crop((0, 0, width, height)))
    (ROOT / 'generated/game_ending_data.h').write_text('// Generated by tools/make_game_ending_assets.py.\n#pragma once\n'
        + 'enum {\n' + ''.join(f'    {name},\n' for name, *_ in clips) + '};\n'
        + table('BossRect endingRects[]', atlas.rects) + table('BossStep endingSteps[]', steps)
        + table('BossClip endingClips[]', (clip[1:] for clip in clips))
        + table('BossPose endingPoses[]', (poses[name] for name, *_ in clips))
        + art + text + timelines(tracks, events, labels, bottoms), encoding='utf-8')


if __name__ == '__main__':
    main()
