"""Compile decompiled game C for the Nintendo 3DS (ARM11, ARM mode, hard-float).

Mirrors native/build_gamecore.py. Does not link a playable binary.
"""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[3]
REF = ROOT / 'referencias/mmx4-decomp'
OUT = ROOT / 'build/native-3ds/gamecore-arm'
_dka = Path(os.environ.get('DEVKITARM', ''))
SDK = (_dka if (_dka / 'bin').is_dir() else Path('C:/devkitPro/devkitARM')) / 'bin'


# spawn_explosion_at returns NULL when the visual object pool is full and
# these callers write through the result without checking it.
NULL_GUARDS = {
    'src/main/mains/main_00_background_dragon.c': [(
        "spawn_explosion_at(0, x, arg0->y_pos.i.hi + D_800F98EC[(get_random() & 0x1F) * 2 + 1], spawn)->unk16 = 0x21;",
        "{ struct VisualObj* fx = spawn_explosion_at(0, x, arg0->y_pos.i.hi + D_800F98EC[(get_random() & 0x1F) * 2 + 1], spawn); if (fx) fx->unk16 = 0x21; }")],
    'src/main/mains/main_55_jet_stingray_flyby.c': [(
        "explosion->unk16 = VISUAL_SATURN_LAYER(5);",
        "if (explosion) explosion->unk16 = VISUAL_SATURN_LAYER(5);")],
}

def tool(name):
    return str(SDK / ('arm-none-eabi-' + name + '.exe'))


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    includes = OUT / 'include'
    shutil.copytree(REF / 'include', includes, dirs_exist_ok=True)
    obj_header = includes / 'obj.h'
    text = obj_header.read_text()
    if '__SIZEOF_POINTER__ == 8' not in text:
        for marker in ('pc_object_header_size', 'pc_effect_object_size'):
            old = '#ifdef MMX4_PC\nMMX4_STATIC_ASSERT(' + marker
            assert text.count(old) == 1, marker
            text = text.replace(old, '#if defined(MMX4_PC) && __SIZEOF_POINTER__ == 8\nMMX4_STATIC_ASSERT(' + marker)
        obj_header.write_text(text)
    sources = []
    for folder in ('', 'data', 'effects', 'items', 'layers', 'mains', 'misc', 'quads', 'shots', 'unks', 'visuals', 'weapons'):
        sources.extend(sorted((REF / 'src/main' / folder).glob('*.c')))
    flags = ['-std=gnu11', '-O3', '-march=armv6k', '-mtune=mpcore', '-mfloat-abi=hard', '-mtp=soft',
             '-fno-strict-aliasing', '-ffunction-sections', '-fdata-sections',
             '-DMMX4_PC=1', '-D__psyz=1', '-DSKIP_MDEC=1', '-DVERSION_US=1', '-DX4_N06_GPU=1',
             '-Wno-incompatible-pointer-types', '-Wno-int-conversion',
             '-I' + includes.as_posix(), '-I' + (REF / 'tools/psyz/psyz/include').as_posix()]
    key = hashlib.sha256(json.dumps(flags).encode())
    for folder in (includes, REF / 'tools/psyz/psyz/include'):
        for header in sorted(folder.rglob('*.h')):
            key.update(str(header.relative_to(folder)).encode())
            key.update(header.read_bytes())
    build_key = key.hexdigest()
    old_path = OUT / 'report.json'
    old = json.loads(old_path.read_text()) if old_path.is_file() else {}
    cached = {r['source']: r for r in old.get('sources', [])} if old.get('build_key') == build_key else {}

    def compile(path):
        name = path.relative_to(REF / 'src').as_posix().replace('/', '_')
        obj = OUT / (name + '.o')
        digest = hashlib.sha256(path.read_bytes() + repr(NULL_GUARDS.get(path.relative_to(REF).as_posix())).encode()).hexdigest()
        rel = path.relative_to(REF).as_posix()
        previous = cached.get(rel)
        if previous and previous['ok'] and previous['sha256'] == digest and obj.is_file():
            return {**previous, 'reused': True}
        source = path
        if rel in NULL_GUARDS:
            text = path.read_text(encoding='utf-8', errors='surrogateescape')
            for old, new in NULL_GUARDS[rel]:
                assert text.count(old) == 1, (rel, old)
                text = text.replace(old, new)
            patched = OUT / 'patched'
            patched.mkdir(exist_ok=True)
            source = patched / path.name
            source.write_text(text, encoding='utf-8', errors='surrogateescape')
        p = subprocess.run([tool('gcc'), *flags, '-c', source.as_posix(), '-o', obj.as_posix()],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        (OUT / (name + '.log')).write_text(p.stdout)
        return {'source': rel, 'sha256': digest, 'object': str(obj), 'ok': p.returncode == 0,
                'diagnostic': p.stdout[-1600:] if p.returncode else ''}

    results = []
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        for i, result in enumerate(pool.map(compile, sources), 1):
            results.append(result)
            if i % 50 == 0 or i == len(sources):
                print(f'ARM11: {i}/{len(sources)} sources checked', flush=True)
    failures = [r for r in results if not r['ok']]
    report = {'build_key': build_key, 'reused': sum(bool(r.get('reused')) for r in results),
              'revision': subprocess.check_output(['git', '-C', str(REF), 'rev-parse', 'HEAD'], text=True).strip(),
              'compiled': len(results) - len(failures), 'failed': len(failures),
              'runtime_linked': False, 'playable': False, 'sources': results}
    if not failures:
        obj = OUT / 'gamecore.o'
        subprocess.run([tool('ld'), '-r', '-o', str(obj), *[r['object'] for r in results]], check=True)
        undefined = subprocess.check_output([tool('nm'), '-u', str(obj)], text=True)
        (OUT / 'required_services.txt').write_text(undefined)
        report['size'] = subprocess.check_output([tool('size'), str(obj)], text=True)
        report['undefined_count'] = len(undefined.splitlines())
    (OUT / 'report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({k: v for k, v in report.items() if k != 'sources'}, indent=2))
    for failure in failures[:5]:
        print(failure['source'] + '\n' + failure['diagnostic'])
    if failures:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
