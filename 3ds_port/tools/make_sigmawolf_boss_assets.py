"""Export Sigma Wolf's scenes, collision and AnimationPlayer tracks."""
import math
import re
import struct

import audit_godot_stage as godot
from cutscene_tiles import read_tiles
from godot_timeline import numbers, property_value, read_tracks, sample
from make_sigma_boss_assets import floats, health_geometry, ramp_data, resource, scene_resources
from make_sigma3_stage_assets import GRADIENT_SIZE, sample_gradient
from make_swamp_stage_assets import cpp_float
from make_train_boss_assets import add_image
from sigma4_boss_assets import ROOT, SOURCE, encounter_spawns, export, table_rows
from sprite_lighting import bake_sprite_frames, scene_light

LEVEL = 'scenes/Levels/sigma4_level.tscn'
FOLDER = 'scenes/Enemies/Sigma/'
BODY = FOLDER + 'sigma_wolf.tscn'
SPRITES = ('AnimatedSprite2D', 'AnimatedSprite2D/Body', 'AnimatedSprite2D/SigmaHead',
           'PawLeft/PawLeftAnim', 'PawRight/PawRightAnim')
SCENES = {BODY: dict(zip(SPRITES, ('MASK_', 'BODY_', 'HEAD_', 'LEFT_', 'RIGHT_')))}
SCENES[BODY]['HealthBarBoss/CanvasLayer/Control/oneHealth1'] = 'PIP_'
SCENES['scenes/Menu/health_bar_boss.tscn'] = {'CanvasLayer/Control/oneHealth33': 'PIP2_'}
for name, prefix in (('sigma_wolf_shot', 'ORB_'), ('paw_attack', 'CLAW_'), ('paw_electricity', 'BOLT_'),
                     ('ground_fire', 'GROUND_'), ('down_fire', 'DOWN_'), ('enemy_spawn_flash', 'SUMMON_')):
    SCENES[FOLDER + name + '.tscn'] = {'Shot' if name == 'sigma_wolf_shot' else '.': prefix}
SCENES['scenes/FX/boss_shot_flash.tscn'] = {'.': 'FLASH_'}


def clip_id(prefix, name):
    return 'SW_' + prefix + re.sub(r'([a-z0-9])([A-Z])', r'\1_\2', name).upper()


def cpp_table(kind, name, rows):
    return f'constexpr {kind} {name}[] = {{\n{table_rows(rows)}\n}};\n'


def clip(resources, library, name):
    key = property_value(library, f'&"{name}"')
    if key is None:
        key = re.search(rf'^&"{name}": (SubResource\("[^\"]+"\))', library, re.M)[1]
    return resource(resources, key)


def export_motion(nodes, resources):
    actions = resource(resources, nodes['Actions'].props['libraries/'])
    paws = resource(resources, nodes['PawActions'].props['libraries/'])
    tracks = []
    frames, events, spans = [], [], []
    bolt_lengths = set()
    body_idle = round(60 * float(property_value(clip(resources, actions, 'idle'), 'length')))
    paw_idle = round(60 * float(property_value(clip(resources, paws, 'idle'), 'length')))
    methods = {'_end_intro': 'IntroEnd', '_create_electricity': 'Electricity', '_create_wolf_shot': 'Orb',
               '_create_down_fire': 'DownFire', '_reset_action_to_idle': 'Idle',
               '_pause_actions_player': 'Hold', '_pause_paw_actions_player': 'Hold'}
    pairs = [('intro', 'intro'), ('idle', 'idle'), ('idle', 'electricity'), ('moveUp', 'moveUp'),
             ('shotAttack', 'smallPawAttack1'), ('shotAttack', 'smallPawAttack2'), ('dying', 'dying')]
    for action, paw in pairs:
        body_clip, paw_clip = clip(resources, actions, action), clip(resources, paws, paw)
        body_tracks, body_events = read_tracks(body_clip)
        paw_tracks, paw_events = read_tracks(paw_clip)
        bolt_cuts = {}
        if paw == 'electricity':
            bolts = sorted(round(t * 60) for t, method in paw_events if method == '_create_electricity')
            bolt_cuts = {tick: next_tick - tick for tick, next_tick in zip(bolts, bolts[1:])}
            bolt_lengths.update(bolt_cuts.values())
        event_start, start = len(events), len(frames)
        for t, method in sorted(body_events + paw_events):
            tick = round(60 * t)
            sound = 'SFX_SIGMAWOLF_BOLT'
            if method == '_create_electricity' and tick in bolt_cuts:
                sound += f'_{bolt_cuts[tick]}'
            events.append((tick, 'WolfEvent::' + methods[method], sound))
        duration = max(float(property_value(body_clip, 'length', '1')), float(property_value(paw_clip, 'length', '1')))
        # The two idle AnimationPlayers loop independently at 5 s and 3 s.
        ticks = math.lcm(body_idle, paw_idle) if action == paw == 'idle' else round(duration * 60)
        clip_tracks = (body_tracks, body_tracks, body_tracks, paw_tracks, paw_tracks)
        for tick in range(ticks + 1):
            t = tick / 60
            row = []
            position_tracks = ('AnimatedSprite2D', 'AnimatedSprite2D/Body', 'AnimatedSprite2D/SigmaHead', 'PawLeft', 'PawRight')
            for path, pos, track, prefix in zip(SPRITES, position_tracks, clip_tracks, SCENES[BODY].values()):
                t = tick / 60
                if action == 'idle' and prefix in ('MASK_', 'BODY_', 'HEAD_'):
                    t %= float(property_value(body_clip, 'length', '1'))
                sprite = nodes[path]
                default = {'MASK_': 'dying' if action in ('intro', 'dying') else 'idle', 'BODY_': 'intro' if action in ('intro', 'dying') else 'idle',
                           'HEAD_': 'default', 'LEFT_': 'idle', 'RIGHT_': 'idle'}[prefix]
                frame_track = track.get(path + ':frame')
                anim_track = track.get(path + ':animation')
                has_anim_key = anim_track and t + 1e-7 >= anim_track.times[0]
                anim = anim_track.sample(t) if has_anim_key else default
                if frame_track and t + 1e-7 >= frame_track.times[0] and (anim != 'idle' or prefix == 'BODY_'):
                    frame = int(frame_track.sample(t))
                else:
                    frame = -1 if anim in ('intro', 'dying') else 0
                fallback = godot.vec(nodes[pos], 'position')
                x, y = sample(track, pos + ':position', t, fallback)
                color = sample(track, path + ':modulate', t, (1, 1, 1, 1))
                # Idle and electricity never change the AnimatedSprite2D mask clip.
                number = clip_id('RIGHT_' if prefix == 'LEFT_' else prefix, anim)
                if prefix == 'MASK_' and action not in ('intro', 'dying') and not has_anim_key:
                    number, frame = -1, -1
                row.extend((round(x * 16), round(y * 16), number, frame, round(color[0] * 255)))
            frames.append(row)
        spans.append((start, ticks, event_start, len(events)))
        tracks.append((action, paw, ticks))
    print('  Sigma Wolf action tracks:', tracks)
    (ROOT / 'generated/sigmawolf_bolt_audio.h').write_text(
        '// Generated by tools/make_sigmawolf_boss_assets.py.\n'
        + ''.join(f'SIGMAWOLF_BOLT_CUT({ticks})\n' for ticks in sorted(bolt_lengths)), encoding='utf-8')
    return (f'constexpr int wolfBodyIdleTicks = {body_idle}, wolfPawIdleTicks = {paw_idle};\n'
            + cpp_table('WolfCel', 'wolfTimeline', (row[i:i + 5] for row in frames for i in range(0, 25, 5)))
            + cpp_table('WolfSequence', 'wolfSequences', spans) + cpp_table('WolfCue', 'wolfCues', events))


def collision(node, resources):
    raw = resource(resources, node.props['shape'])
    scale = godot.vec(node, 'scale', (1, 1))
    size = property_value(raw, 'size')
    radius = float(property_value(raw, 'radius', '0'))
    height = float(property_value(raw, 'height', str(radius * 2)))
    half = tuple(n / 2 for n in numbers(size)) if size else (radius, height / 2)
    return (*godot.vec(node, 'position'), half[0] * scale[0], half[1] * scale[1])


def float_table(kind, name, rows):
    return cpp_table(kind, name, (map(cpp_float, row) for row in rows))


def texture_path(exts, node):
    path = godot.res_path(node.props.get('texture'), exts)
    if path is None:
        template = godot.instance_path(node, exts).removeprefix('res://')
        inputs, _, nodes = godot.parse(SOURCE / template)
        path = godot.res_path(nodes['.'].props['texture'], inputs)
    return SOURCE / path


def lighting_data():
    paths, profiles = [], []

    def light(scene, path, ambient=0):
        exts, _, nodes = godot.parse(SOURCE / scene)
        node = nodes[path]
        texture = texture_path(exts, node)
        if texture not in paths:
            paths.append(texture)
            profiles.append(sample_gradient(texture))
        i = paths.index(texture)
        w, h = profiles[i][0]
        sx, sy = godot.vec(node, 'scale', (1, 1))
        scale = float(node.props.get('texture_scale', 1))
        red, green, blue, alpha = numbers(node.props.get('color', 'Color(1, 1, 1, 1)'))
        energy = (float(node.props.get('energy', 1)) + ambient) * alpha
        return (*map(cpp_float, (*godot.world_pos(node, nodes), w * sx * scale / 2, h * sy * scale / 2,
                                 red * energy, green * energy, blue * energy)),
                int(node.props.get('range_item_cull_mask', 1)), i)

    # Only the orb, muzzle flash and Hunter shot add GameManager.ambient_level.
    ambient = ambient_level()
    shot_nodes = ((FOLDER + 'sigma_wolf_shot.tscn', 'Shot/WorldLight', ambient),
                  (FOLDER + 'paw_electricity.tscn', 'WorldLight', 0), (FOLDER + 'down_fire.tscn', 'WorldLight', 0),
                  (FOLDER + 'ground_fire.tscn', 'WorldLight', 0), (FOLDER + 'paw_attack.tscn', 'WorldLight', 0),
                  ('scenes/FX/boss_shot_flash.tscn', 'WorldLight', ambient),
                  (FOLDER + 'enemy_spawn_flash.tscn', 'SelfLight', 0))
    output = cpp_table('WolfLight', 'wolfShotLights', (light(*definition) for definition in shot_nodes))
    # These two lights reach the scenery or X. The colored body lights are baked on the sprite.
    output += cpp_table('WolfLight', 'wolfBodyLights', (light(BODY, path) for path in ('SelfLight', 'AnimatedSprite2D/Body/BottomLight')))
    output += cpp_table('WolfLight', 'wolfEnemyLights', (light(scene, path, offset) for scene, path, offset in (
        ('scenes/Enemies/phunter.tscn', 'WorldLight', ambient - 0.1), ('scenes/Enemies/phunter.tscn', 'GlowLight', 0),
        ('scenes/Enemies/telly.tscn', 'WorldLight', ambient), ('scenes/Enemies/telly.tscn', 'GlowLight', 0),
        ('scenes/FX/hunter_shot.tscn', 'WorldLight', ambient))))
    values = ',\n'.join('    { ' + ', '.join(map(str, profile)) + ' }' for _, profile in profiles)
    return output + f'constexpr int wolfLightSize = {GRADIENT_SIZE};\nconstexpr unsigned char wolfLightProfiles[][wolfLightSize * wolfLightSize] = {{\n{values}\n}};\n'


def ambient_level():
    lights = (ROOT / 'generated/sigma4_lights.h').read_text(encoding='utf-8')
    return float(re.search(r'SIGMA4_ENTRY_AMBIENT = ([\d.]+)f', lights)[1])


def lit_sprites():
    _, _, arena = godot.parse(SOURCE / LEVEL)
    ambient = float(arena['AmbientLight'].props['energy'])
    fill = arena['FX/BackgroundLight1']
    _, _, wolf = godot.parse(SOURCE / BODY)
    assert all(int(wolf[path].props['light_mask']) == int(fill.props['range_item_cull_mask']) for path in SPRITES)
    # The arena's uniform fill reaches the Wolf sprite layer during combat.
    body_ambient = ambient - float(fill.props['energy'])
    atlas_lights = {}
    definitions = [
        (BODY, SPRITES[0], ('AnimatedSprite2D/SelfLight',), 0),
        (BODY, SPRITES[1], tuple(f'{SPRITES[1]}/{name}' for name in ('ShoulderLight', 'ShoulderLight2', 'WaistLight', 'WaistLight2', 'BottomLight')), 0),
        (BODY, SPRITES[2], ('AnimatedSprite2D/SelfLight',), 0),
        (BODY, SPRITES[4], (f'{SPRITES[4]}/PawLight',), 0),
        (FOLDER + 'sigma_wolf_shot.tscn', 'Shot', ('Shot/SelfLight',), ambient_level()),
        *((FOLDER + name + '.tscn', '.', ('SelfLight',), 0) for name in ('paw_electricity', 'paw_attack', 'down_fire', 'ground_fire')),
    ]
    for scene, sprite, paths, energy_offset in definitions:
        exts, _, nodes = godot.parse(SOURCE / scene)
        sprite_frames = re.fullmatch(r'SubResource\("([^\"]+)"\)', nodes[sprite].props['sprite_frames'])[1]
        atlas_lights[scene, sprite_frames] = (exts, nodes, sprite, paths, energy_offset)

    def bake(scene, key, index, image):
        definition = atlas_lights.get((scene, key[0]))
        if definition is None:
            return image
        exts, nodes, sprite, paths, energy_offset = definition
        if scene.endswith('/paw_electricity.tscn'):
            energy = 1.2 if 8 <= index < 13 else 0.4 if index == 13 else 0.1 if index >= 14 else 1.0
            energy_offset = energy - 1.0
        origin = (0, -13.415) if sprite == SPRITES[2] else None
        lights = [scene_light(SOURCE, exts, nodes, path, energy_offset=energy_offset) for path in paths]
        # The AnimationPlayers own the live modulation. Keep it out of the baked art.
        shade = body_ambient if scene == BODY else 0.0
        return next(bake_sprite_frames((image,), nodes, sprite, lights, ambient_energy=shade,
                                       modulate=(1, 1, 1, 1), origin=origin))

    return bake


def extra(atlas):
    exts, _, nodes = godot.parse(SOURCE / BODY)
    _, resources = scene_resources(BODY)
    spawn, = encounter_spawns('sigmawolf')
    assert spawn == (1120, -830)
    _, _, sound_nodes = godot.parse(SOURCE / 'scenes/sound_manager.tscn')
    bolt_sound = sound_nodes['electricBoltSFX'].props
    assert bolt_sound.get('max_polyphony', '1') == '1'
    bolt_falloff = floats('wolfBoltAttenuation', tuple(float(bolt_sound[key]) for key in ('max_distance', 'attenuation')))
    base = (ROOT / 'romfs/sigma4_stage.bin').read_bytes()
    _, _, tile_size, width, height, x0, y0 = struct.unpack_from('<4sHHHHhh', base)
    assert tile_size == 16
    for x, y in (spawn, (spawn[0] - 86, spawn[1] + 62), (spawn[0] + 86, spawn[1] + 62)):
        assert x0 <= x // 16 < x0 + width and y0 <= y // 16 < y0 + height
    final = nodes['Final']
    fx, fy = godot.vec(final, 'position')
    tiles, solids, tile_frames = [], [], []
    for x, y, frames, points in read_tiles(final, resources, exts, animated=True):
        x += fx + spawn[0]
        y += fy + spawn[1]
        first = len(tile_frames)
        tick = 0
        for image, duration in frames:
            tick += max(1, round(duration * 60))
            tile_frames.append((atlas.add(image), tick))
        tiles.append((int(x), int(y), first, len(tile_frames)))
        if points:
            px, py = zip(*points)
            solids.append((x + 8 + min(px), y + 8 + min(py), x + 8 + max(px), y + 8 + max(py)))
    print(f'  Sigma Wolf at {spawn}, {len(tiles)} arena tiles, {len(solids)} solid tile shapes')
    times = {name: round(60 * float(nodes[name].props.get('wait_time', '1'))) for name in
             ('idleTimer', 'damageTimer', 'modTimer', 'dyingTimer', 'dyingExplosionTimer', 'dialogTimer',
              'pawsDyingTimer', 'whiteTimer', 'playerCheckTimer', 'startPawAttack', 'downwardShotTimer')}
    script = (SOURCE / 'scripts/Enemies/Sigma/sigma_wolf.gd').read_text(encoding='utf-8')
    groups = re.findall(r'GameManager.player_position.x ([<>]) (\d+):\s*var enemy_spawn_pos = Vector2\((-?\d+), (-?\d+)\)', script)
    assert len(groups) == 6
    dialog = (SOURCE / 'scripts/Cutscenes/Dialogs/Sigma4_Level/sigma4_sigma_wolf.tres').read_text(encoding='utf-8')
    lines = [(('DLG_SIGMA_WOLF' if who == 'sigmawolf' else 'DLG_X'), f"LocKey::{key}")
             for who, key in re.findall(r'speaker = "([^\"]+)"\s+text = "([^\"]+)"', dialog)]
    paw_boxes, watch, colliders = [], [], []
    for side in ('Left', 'Right'):
        paw = 'Paw' + side
        watch.append(collision(nodes[f'{paw}/PlayerCheck{side}/CollisionShape2D'], resources))
        paw_boxes.append(collision(nodes[f'{paw}/Damage/PawDamageArea'], resources))
        poly = nodes[paw + '/PawWorldAreaCollision']
        x, y = godot.vec(poly, 'position')
        points = numbers(poly.props['polygon'])
        colliders.append((x + min(points[::2]), y + min(points[1::2]), x + max(points[::2]), y + max(points[1::2])))
    shapes, starts = [], []
    for scene, shape in (('sigma_wolf_shot', 'Shot/Damage/CollisionShape2D'), ('paw_electricity', 'Damage/CollisionShape2D'),
                         ('down_fire', 'Damage/CollisionShape2D'), ('ground_fire', 'Damage/CollisionShape2D'),
                         ('paw_attack', 'Damage/CollisionShape2D')):
        n, res = scene_resources(FOLDER + scene + '.tscn')
        node = n[shape]
        box = collision(node, res)
        shapes.append((*godot.world_pos(node, n), *box[2:]))
        props = n['Shot' if scene == 'sigma_wolf_shot' else '.'].props
        # PawAttack was saved at its blank terminal cel. Play its authored attack
        # from frame zero so it cannot create an invisible damage area.
        starts.append((0, '0.0f') if scene == 'paw_attack' else
                      (int(props.get('frame', 0)), cpp_float(float(props.get('frame_progress', 0)))))
    guard = collision(nodes['AnimatedSprite2D/ProtectedArea/BlockShotCollision'], resources)
    gx, gy = godot.vec(nodes['AnimatedSprite2D/ProtectedArea'], 'position')
    guard = (guard[0] + gx, guard[1] + gy, *guard[2:])
    emitter = nodes['PawLeft/ChargeParticlesLeft']
    material = resource(resources, emitter.props['process_material'])
    charge = (*godot.vec(emitter, 'position'), float(emitter.props.get('lifetime', '1')),
              float(emitter.props['speed_scale']), float(property_value(material, 'emission_ring_radius')),
              float(property_value(material, 'emission_ring_inner_radius')))
    charge_gradient = resource(resources, property_value(resource(resources, property_value(material, 'color_ramp')), 'gradient'))
    dying_speed = float(re.search(r'animated_sprite_2d.play\("dying", ([\d.]+)\)', script)[1])
    gates = set(map(float, re.findall(r'paw_actions.current_animation_position < ([\d.]+)', script)))
    gate, = gates
    portrait = SOURCE / 'assets/sprites/Dialog/sigmaWolfMugshot.png'
    portraits = [add_image(atlas, portrait, (i * 32, 0, (i + 1) * 32, 32)) for i in range(2)]
    return (f'constexpr float wolfSpawnX = {cpp_float(spawn[0])}, wolfSpawnY = {cpp_float(spawn[1])};\n'
            + f'constexpr int wolfPortrait[] = {{ {portraits[0]}, {portraits[1]} }};\n'
            + ''.join(f'constexpr int wolf_{name} = {value};\n' for name, value in times.items())
            + cpp_table('WolfTile', 'wolfArenaTiles', tiles) + cpp_table('WolfTileFrame', 'wolfTileFrames', tile_frames)
            + float_table('collision::Rect', 'wolfArenaSolids', solids)
            + float_table('collision::Rect', 'wolfPawSolids', colliders) + float_table('WolfBox', 'wolfPawDamage', paw_boxes)
            + float_table('WolfBox', 'wolfPawCheck', watch) + float_table('WolfBox', 'wolfShotBoxes', shapes)
            + float_table('WolfBox', 'wolfHeadBox', [collision(nodes['AnimatedSprite2D/Damage/CollisionShape2D'], resources)])
            + float_table('WolfBox', 'wolfGuardBox', [guard])
            + floats('wolfCharge', charge)
            + ramp_data('wolfChargeRamp', charge_gradient)
            + f'constexpr int wolfDyingStep = {round(dying_speed * 10000)};\n'
            + f'constexpr int wolfActionGateTicks = {math.ceil(60 * gate)};\n'
            + f"constexpr int wolfChargeCount = {int(emitter.props['amount'])};\n"
            + cpp_table('WolfShotStart', 'wolfShotStarts', starts)
            + bolt_falloff
            + lighting_data()
            + cpp_table('WolfSummon', 'wolfSummons', ((int(x), int(y), int(cutoff), 'true' if side == '>' else 'false')
                                                      for side, cutoff, x, y in groups))
            + cpp_table('DialogLine', 'wolfDialog', lines) + health_geometry().replace('sigmaHud', 'wolfHud')
            + export_motion(nodes, resources))


if __name__ == '__main__':
    export('sigmawolf', SCENES, 'SW_', extra, alternate=lit_sprites(), padding=1)
