#!/usr/bin/env python3
"""Build the Windows host tools used by the offline asset pipeline.

The DSi flow builds three host binaries with a POSIX gcc:

    xa_to_pcm.exe   XA stream to PCM16 conversion   (native/xa_to_pcm.c)
    sfx_bake.dll    offline SPU instrument renderer  (native/sfx_bake.c)
    atlas.exe       pause icon atlas renderer        (native/lower_icons_bake.c)

On this machine the only host C compiler is MSVC, so this script drives
cl.exe through vcvars64.bat. Every portability shim lives in
native/3ds/tools/shims, so the Linux DSi scripts and native/src are never
touched.

The output directory is build/native-3ds/host-tools and is meant to be used
as X4_HOST_TOOLS:

    set X4_HOST_TOOLS=build/native-3ds/host-tools
    python native/prepare_music.py
    python native/prepare_sfx.py
    python native/prepare_lower_assets.py
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

ROOT = Path(__file__).resolve().parents[3]
REF = ROOT / "referencias/mmx4-decomp"
PSYZ = REF / "tools/psyz"
HERE = Path(__file__).resolve().parent
SHIMS = HERE / "shims"
OUT = ROOT / "build/native-3ds/host-tools"
OBJ = ROOT / "build/native-3ds/host-tools/obj"
CORE = ROOT / "build/native-3ds/gamecore/include"


# --------------------------------------------------------------------------
# MSVC toolchain discovery
# --------------------------------------------------------------------------

def _vswhere() -> Path | None:
    base = os.environ.get("ProgramFiles(x86)") or r"C:\Program Files (x86)"
    candidate = Path(base) / "Microsoft Visual Studio/Installer/vswhere.exe"
    return candidate if candidate.is_file() else None


def find_msvc() -> Path:
    """Return the Visual Studio installation that carries the x64 C compiler."""
    finder = _vswhere()
    if finder is None:
        raise RuntimeError("vswhere.exe was not found; Visual Studio 2022 is required.")
    out = subprocess.check_output(
        [str(finder), "-latest", "-products", "*", "-requires",
         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
        text=True).strip()
    if not out:
        raise RuntimeError("No Visual Studio installation with the x64 C toolchain was found.")
    return Path(out)


def msvc_environment() -> dict[str, str]:
    """Capture the environment that vcvars64.bat sets up."""
    vcvars = find_msvc() / "VC/Auxiliary/Build/vcvars64.bat"
    if not vcvars.is_file():
        raise RuntimeError("vcvars64.bat was not found next to the compiler.")
    result = subprocess.run(["cmd", "/c", "call", str(vcvars), "&&", "set"],
                            capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError("vcvars64.bat failed:\n" + result.stdout[-2000:] + result.stderr[-2000:])
    env = {}
    for line in result.stdout.splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            env[key.upper()] = value
    # Windows environment blocks are case insensitive; keeping a single
    # upper case copy avoids a stale "Path" entry shadowing the MSVC one.
    merged = {key.upper(): value for key, value in os.environ.items()}
    merged.update(env)
    # Force the English tool diagnostics; the installed VS is localized and
    # the build logs are easier to read that way.
    merged["VSLANG"] = "1033"
    for required in ("INCLUDE", "LIB"):
        if required not in merged:
            raise RuntimeError("vcvars64.bat did not export " + required)
    return merged


def cl(env: dict[str, str], arguments: list[str], cwd: Path | None = None) -> subprocess.CompletedProcess:
    return subprocess.run(["cl", *arguments], env=env, cwd=str(cwd) if cwd else None,
                          capture_output=True, text=True)


def link_exe(env: dict[str, str]) -> str:
    """Locate the MSVC linker; the shell may also provide a coreutils link."""
    found = shutil.which("link.exe", path=env.get("PATH"))
    if not found:
        raise RuntimeError("link.exe was not found in the MSVC environment.")
    return found


def compiler_version(env: dict[str, str]) -> str:
    result = subprocess.run(["cl"], env=env, capture_output=True, text=True)
    for line in result.stdout.splitlines():
        if "Version" in line:
            return line.strip()
    return "MSVC (version unknown)"


# --------------------------------------------------------------------------
# Shared compile helpers
# --------------------------------------------------------------------------

BASE_FLAGS = [
    "/nologo",
    "/std:c11",
    "/O2",
    "/D_CRT_SECURE_NO_WARNINGS",
    "/D__builtin_offsetof=offsetof",
    "/D__SIZEOF_POINTER__=8",
    "/FI" + str(SHIMS / "msvc_posix.h"),
    "/wd4005",   # NULL redefinition against <stdio.h>
    "/wd4996",   # deprecated CRT declarations
    "/wd4244",   # narrowing conversions in the decomp
    "/wd4267",   # size_t to smaller type
    "/wd4018",   # signed/unsigned mismatch
    "/wd4146",   # unary minus on unsigned
]


def include(*paths: Path) -> list[str]:
    return ["/I" + str(p) for p in paths]


# --------------------------------------------------------------------------
# Tool 1: xa_to_pcm.exe
# --------------------------------------------------------------------------

def build_xa_to_pcm(env) -> Path:
    target = OUT / "xa_to_pcm.exe"
    obj_dir = OBJ / "xa_to_pcm"
    obj_dir.mkdir(parents=True, exist_ok=True)
    source = ROOT / "native/xa_to_pcm.c"
    obj = obj_dir / "xa_to_pcm.obj"
    result = cl(env, [*BASE_FLAGS, "/c", str(source), "/Fo" + str(obj)])
    if result.returncode:
        raise RuntimeError("xa_to_pcm.c failed:\n" + (result.stdout + result.stderr)[-4000:])
    link = cl(env, ["/nologo", str(obj), "/Fe" + str(target), "/link", "/OUT:" + str(target)])
    if link.returncode:
        raise RuntimeError("linking xa_to_pcm.exe failed:\n" + (link.stdout + link.stderr)[-4000:])
    return target


# --------------------------------------------------------------------------
# Tool 2: sfx_bake.dll
# --------------------------------------------------------------------------

def build_sfx_bake(env) -> Path:
    target = OUT / "sfx_bake.dll"
    obj_dir = OBJ / "sfx_bake"
    obj_dir.mkdir(parents=True, exist_ok=True)
    sources = [
        ROOT / "native/sfx_bake.c",
        PSYZ / "psyz/src/psyz/psyz_spu.c",
        PSYZ / "decomp/src/libspu/s_rmp.c",
        PSYZ / "decomp/src/libspu/s_sra.c",
    ]
    flags = [*BASE_FLAGS, "/c", "/D__psyz=1", "/DNDEBUG=1", *include(PSYZ / "psyz/include")]
    objects = []
    for source in sources:
        obj = obj_dir / (source.stem + ".obj")
        result = cl(env, [*flags, str(source), "/Fo" + str(obj)])
        if result.returncode:
            raise RuntimeError(str(source) + " failed:\n" + (result.stdout + result.stderr)[-4000:])
        objects.append(obj)
    link = cl(env, ["/nologo", "/LD", *map(str, objects), "/link",
                    "/DEF:" + str(SHIMS / "sfx_bake.def"), "/OUT:" + str(target)])
    if link.returncode:
        raise RuntimeError("linking sfx_bake.dll failed:\n" + (link.stdout + link.stderr)[-4000:])
    return target


# --------------------------------------------------------------------------
# Tool 3: atlas.exe
# --------------------------------------------------------------------------

def build_atlas(env) -> Path:
    """Build the offline pause icon renderer (gamecore + flow glue + core)."""
    import atlas_build

    target = OUT / "atlas.exe"
    report = atlas_build.build(env, target)
    print("  atlas.exe: %d host units, %d bytes" % (report["sources"], report["bytes"]), flush=True)
    return target


TOOLS = {
    "xa_to_pcm": build_xa_to_pcm,
    "sfx_bake": build_sfx_bake,
    "atlas": build_atlas,
}


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", action="append", choices=sorted(TOOLS),
                        help="Build only the listed tools (repeatable)")
    parser.add_argument("--list", action="store_true", help="Show the tool names and exit")
    args = parser.parse_args()
    if args.list:
        for name in sorted(TOOLS):
            print(name)
        return 0
    selected = args.only or sorted(TOOLS)
    OUT.mkdir(parents=True, exist_ok=True)
    env = msvc_environment()
    print(compiler_version(env), flush=True)
    report = {}
    for name in selected:
        print("building " + name + "...", flush=True)
        target = TOOLS[name](env)
        report[name] = {"path": str(target.relative_to(ROOT)), "bytes": target.stat().st_size,
                        "sha256": sha256(target)}
        print("  -> %s (%d bytes)" % (report[name]["path"], report[name]["bytes"]), flush=True)
    (OUT / "host_tools.json").write_text(json.dumps(report, indent=2) + "\n")
    print("host tools ready in " + str(OUT.relative_to(ROOT)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
