#!/usr/bin/env python3
"""Build the offline pause-icon atlas renderer for the Windows host tools.

The DSi flow renders the original pause icons with a POSIX gcc: it compiles
the decompiled gamecore together with the portable flow glue, the shared
native/src core and native/lower_icons_bake.c, and links the result into
build/native/lower-assets/bake.

This module reproduces that build for Windows with MSVC. Three sources need
a host specific copy because MSVC has no GNU attribute syntax:

    native/src/x4_video.c       trailing __attribute__((aligned(N)))
    native/src/x4_lower_ui.c    trailing __attribute__((aligned(N)))
    native/dsi/n05_tasks.c      trailing __attribute__((aligned(N)))
    native/dsi/n05_flow_ui.c    GNU typeof()

The copies live in build/native-3ds/atlas/host and are regenerated on every
run. The DSi tree and native/src are never modified.
"""

from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from build_host_tools import link_exe  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
REF = ROOT / "referencias/mmx4-decomp"
PSYZ = REF / "tools/psyz"
SHIMS = Path(__file__).resolve().parent / "shims"
WORK = ROOT / "build/native-3ds/atlas"
HOST = WORK / "host"
CORE = ROOT / "build/native-3ds/gamecore/include"
OBJ = WORK / "obj"

# The gamecore files that the native flow replaces with a portable version.
# The list mirrors native/probe_n05_flow.py so that both builds drive the
# very same game logic.
REPLACEMENTS = {
    "55C4.c": ["stop_sound", "func_8001663C", "func_80016F0C", "func_80016448", "is_sound_finished",
               "func_800160F4", "func_80016124", "func_800170B0", "func_800170E0", "func_80017100",
               "func_800169D8", "func_80015284", "func_800153D4", "func_80015C10", "func_80017340",
               "func_800179BC", "func_80018000"],
    "3D88.c": ["func_80013AD8", "func_80013890"],
    "323C.c": ["func_80012A3C"],
    "144A4.c": ["func_80023CE0", "func_80023D68", "init_objects"],
    "165A0.c": ["func_80026118"],
    "E47C.c": ["func_8001E980"],
    "102FC.c": [], "1EC20.c": [], "11184.c": [], "game_info.c": [],
    "14A60.c": ["func_80024260", "func_80024E70"],
}

GLUE = ("n05_flow.c", "n05_flow_loading.c", "n05_flow_ui.c", "n05_platform.c",
        "n05_render.c", "stage_spawn.c", "n05_save.c", "n08_media.c")
CORE_SRC = ("x4_archive.c", "x4_content.c", "x4_graphics_decode.c", "x4_music.c",
            "x4_sfx.c", "x4_audio.c", "x4_video.c")

ALIGNED = re.compile(
    r"(?P<decl>\b(?:static\s+|const\s+)*[A-Za-z_][A-Za-z0-9_]*\s+[A-Za-z_][A-Za-z0-9_]*(?:\s*\[[^\]]*\])*)"
    r"\s+__attribute__\(\(aligned\((?P<align>\d+)\)\)\)")


def patch_aligned(text: str) -> str:
    """Move a trailing GNU alignment attribute to the MSVC prefix position."""
    return ALIGNED.sub(lambda m: "__declspec(align(%s)) %s" % (m.group("align"), m.group("decl")), text)


def patch_typeof(text: str) -> str:
    """Replace the one GNU typeof() use with the concrete gauge type."""
    text = text.replace(
        "static struct {int x0,y0,x1,y1,x2,y2,x3,y3;} gauges[14];",
        "struct X4MovieHudGauge {int x0,y0,x1,y1,x2,y2,x3,y3;};\n"
        "static struct X4MovieHudGauge gauges[14];")
    return text.replace("typeof(gauges[0])", "struct X4MovieHudGauge")


def host_copy(source: Path, name: str) -> Path:
    """Copy a portable source into the host build and apply the MSVC patches."""
    text = source.read_text()
    text = patch_aligned(text)
    text = patch_typeof(text)
    HOST.mkdir(parents=True, exist_ok=True)
    target = HOST / name
    target.write_text(text)
    return target


def prepare_core_include() -> None:
    """Copy the upstream headers and make the packed union MSVC friendly."""
    if CORE.exists():
        shutil.rmtree(CORE)
    shutil.copytree(REF / "include", CORE)
    obj_header = CORE / "obj.h"
    text = obj_header.read_text()
    subs = [
        ("#ifdef MMX4_WIN32\n#pragma pack(push, 1)\n#endif",
         "#if defined(MMX4_WIN32) || defined(_MSC_VER)\n#pragma pack(push, 1)\n#endif"),
        ("#if !defined(MMX4_WIN32) && !defined(MMX4_SHC)\n    __attribute((packed))\n#endif",
         "#if !defined(MMX4_WIN32) && !defined(MMX4_SHC) && !defined(_MSC_VER)\n    __attribute((packed))\n#endif"),
        ("#ifdef MMX4_WIN32\n#pragma pack(pop)\n#endif",
         "#if defined(MMX4_WIN32) || defined(_MSC_VER)\n#pragma pack(pop)\n#endif"),
    ]
    for old, new in subs:
        if old not in text:
            raise RuntimeError("obj.h no longer matches the expected packed union layout")
        text = text.replace(old, new)
    obj_header.write_text(text)


def generate_flow_sources() -> list[Path]:
    """Rewrite the gamecore files that the native flow replaces."""
    WORK.mkdir(parents=True, exist_ok=True)
    sources: list[Path] = []
    for name, names in REPLACEMENTS.items():
        text = (REF / "src/main" / name).read_text()
        if name in ("102FC.c", "1EC20.c"):
            text = re.sub(r"(?m)^\s*(?:MoveImage\([^;]+|DrawSync\(0\));",
                          "\n    /* Native framebuffer: source textures remain intact. */", text)
        if name == "11184.c":
            text = text.replace("SetDispMask(0);",
                                "/* Native frontend retains ownership of display during menu reset. */")
        if name == "game_info.c":
            text = text.replace("(u8*)0x80178000", "MAIN_ARCHIVE_ARENA")
        for function in names:
            text, count = re.subn(r"(?m)^((?:void|s32) )" + function + r"(?=\([^;]*\)\s*\{)",
                                  r"\1unused_flow_" + function, text)
            if count < 1:
                raise RuntimeError("could not rename " + function + " in " + name)
        target = WORK / (name[:-2] + "_native.c")
        target.write_text(text)
        sources.append(target)
    text = (REF / "src/pc/placeholder.c").read_text()
    for function in ("func_8001540C", "func_80028FEC", "func_800175AC"):
        text, count = re.subn(r"(?m)^((?:void|s32) )" + function + r"(?=\([^;]*\)\s*\{)",
                              r"\1unused_flow_" + function, text)
        if count != 1:
            raise RuntimeError("could not rename " + function + " in placeholder.c")
    target = WORK / "portable_game.c"
    target.write_text(text)
    sources.append(target)
    return sources


def collect_sources() -> list[Path]:
    sources: list[Path] = []
    for folder in ("", "data", "effects", "items", "layers", "mains", "misc",
                   "quads", "shots", "unks", "visuals", "weapons"):
        for path in sorted((REF / "src/main" / folder).glob("*.c")):
            if path.name in REPLACEMENTS:
                continue  # replaced by the portable native version below
            sources.append(path)
    sources.extend(generate_flow_sources())
    for name in GLUE:
        sources.append(host_copy(ROOT / "native/dsi" / name, name))
    for name in CORE_SRC:
        sources.append(host_copy(ROOT / "native/src" / name, name))
    sources.append(host_copy(ROOT / "native/dsi/n05_tasks.c", "n05_tasks.c"))
    sources.append(REF / "src/pc/scratchpad.c")
    sources.append(SHIMS / "calico_host_shim.c")
    sources.append(ROOT / "native/lower_icons_bake.c")
    return sources


FLAGS = [
    "/nologo", "/std:c11", "/O2", "/c",
    "/DMMX4_PC=1", "/D__psyz=1", "/DSKIP_MDEC=1", "/DVERSION_US=1", "/DX4_FULL_FLOW=1",
    "/D__builtin_offsetof=offsetof", "/D__SIZEOF_POINTER__=8",
    "/D_CRT_SECURE_NO_WARNINGS",
    "/wd4005", "/wd4996", "/wd4244", "/wd4267", "/wd4018", "/wd4146", "/wd4706",
]

# The PS1 services that the native flow replaces with native/src. They are
# data objects, not functions, so they need their own definitions.
# The types are spelled out in plain C because the generated stub file does
# not include the decompiled headers.
SERVICE_DATA = {
    "mmx4_pc_xa_stops": "unsigned int",
    "mmx4_pc_xa_starts": "unsigned int",
    "mmx4_pc_xa_start_sample": "unsigned int",
    "mmx4_pc_xa_stop_sample": "unsigned int",
    "mmx4_pc_sfx_group": "int",
    "mmx4_pc_sfx_index": "unsigned int",
    "mmx4_pc_sfx_raw": "const char*",
    "mmx4_pc_sfx_frames": "unsigned int",
}

# Services that the host build has to answer for real. The native flow owns
# the controller state, so the host only has to leave the pad packet alone.
SERVICE_IMPLEMENTATIONS = {
    "mmx4_pc_input_update":
        "void mmx4_pc_input_update(unsigned char* pad_buffer){(void)pad_buffer;}",
}

UNRESOLVED = re.compile(r"LNK20(?:01|19):[^\n]*?externo (\S+) sin resolver")
UNRESOLVED_EN = re.compile(r"LNK20(?:01|19):[^\n]*?unresolved external symbol (\S+)")


def unresolved_symbols(log: str) -> list[str]:
    names = set(UNRESOLVED.findall(log)) | set(UNRESOLVED_EN.findall(log))
    names.discard("__builtin_ctz")
    return sorted(names)


def service_stub_source(symbols: list[str]) -> str:
    """Emit the host stubs for the PS1 services the native flow replaces.

    The native flow drives rendering through x4_video and sound through
    native/src, so none of the original PS1 services are reached. They are
    trapped so that a regression shows up immediately instead of silently
    drawing the wrong picture.
    """
    lines = [
        "/* Generated by native/3ds/tools/atlas_build.py. Do not edit.",
        " * Host stubs for the original PS1 services. The native flow replaces",
        " * the graphics and sound paths, so reaching one of these is a bug. */",
        "#include <stdio.h>",
        "#include <stdlib.h>",
        "",
    ]
    for name in symbols:
        kind = SERVICE_DATA.get(name)
        if kind:
            initializer = {"mmx4_pc_sfx_group": " = -1", "mmx4_pc_sfx_frames": " = 360"}.get(name, "")
            lines.append("%s %s%s;" % (kind, name, initializer))
            continue
        implementation = SERVICE_IMPLEMENTATIONS.get(name)
        if implementation:
            lines.append(implementation)
            continue
        lines.append("void %s(void){fprintf(stderr,\"atlas: unreachable PS1 service %%s\\n\",\"%s\");abort();}"
                     % (name, name))
    lines.append("")
    return "\n".join(lines)


def build(env, target: Path) -> dict:
    prepare_core_include()
    sources = collect_sources()
    OBJ.mkdir(parents=True, exist_ok=True)
    includes = [
        CORE,
        REF / "src/pc",
        PSYZ / "psyz/include",
        ROOT / "native/src",
        ROOT / "native/dsi",
        SHIMS,
        ROOT / "build/native/content-index",
    ]
    flags = [*FLAGS, "/FI" + str(SHIMS / "msvc_posix.h")]
    for path in includes:
        flags.append("/I" + str(path))

    def compile_one(source: Path) -> Path:
        stem = re.sub(r"[^A-Za-z0-9_]", "_", str(source.relative_to(ROOT)))
        obj = OBJ / (stem + ".obj")
        result = subprocess.run(["cl", *flags, str(source), "/Fo" + str(obj)],
                                env=env, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError("compiling " + str(source) + " failed:\n"
                               + (result.stdout + result.stderr)[-4000:])
        return obj

    print("atlas: compiling %d host units" % len(sources), flush=True)
    with ThreadPoolExecutor(max_workers=max(1, (os.cpu_count() or 4) // 2)) as pool:
        objects = list(pool.map(compile_one, sources))

    services = HOST / "services.c"
    service_object = None
    for attempt in range(6):
        objects_now = list(objects)
        if service_object is not None:
            objects_now.append(service_object)
        # The object list is far too long for the Windows command line, so the
        # linker is driven through a response file.
        response = WORK / "link.rsp"
        response.write_text("\n".join(str(o) for o in objects_now) + "\n")
        link = subprocess.run([link_exe(env), "/nologo", "/SUBSYSTEM:CONSOLE", "@" + str(response),
                               "/OUT:" + str(target)],
                              env=env, capture_output=True, text=True)
        log = WORK / "link.log"
        log.write_text(link.stdout + link.stderr)
        if link.returncode == 0:
            return {"sources": len(sources), "bytes": target.stat().st_size,
                    "sha256": hashlib.sha256(target.read_bytes()).hexdigest()}
        missing = unresolved_symbols(link.stdout + link.stderr)
        if not missing:
            raise RuntimeError("linking atlas.exe failed:\n" + (link.stdout + link.stderr)[-6000:])
        print("atlas: %d unresolved services, generating host stubs" % len(missing), flush=True)
        services.write_text(service_stub_source(missing))
        service_object = compile_one(services)
    raise RuntimeError("linking atlas.exe did not converge:\n"
                       + (WORK / "link.log").read_text(errors="replace")[-4000:])
