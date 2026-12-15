"""Build the Nintendo 3DS frontend of the native Mega Man X4 engine.

Windows-native: the devkitPro installation on this machine drives GNU make
from its bundled MSYS2 runtime. No WSL, no Linux SDK and no custom CIA
builder are involved; the output is a plain ``.3dsx`` plus an optional
RomFS image.

The shared engine lives in ``native/src`` and is compiled here with the same
ABI flags as the frontend, so the DSi build in ``native/dsi`` stays the
reference implementation.
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
NATIVE = ROOT.parent
PROJECT = NATIVE.parent

# devkitPro locations probed when the environment does not name one.
DEVKITPRO_CANDIDATES = (
    "C:/devkitPro",
    "D:/devkitPro",
    "/opt/devkitpro",
    "/c/devkitPro",
)

TARGET = "mmx4_3ds"


def find_devkitpro(explicit=None):
    if explicit:
        candidate = Path(explicit)
        if candidate.is_dir():
            return candidate
        raise SystemExit(f"DEVKITPRO not found: {explicit}")
    env = os.environ.get("DEVKITPRO")
    if env:
        candidate = Path(env)
        if candidate.is_dir():
            return candidate
    for raw in DEVKITPRO_CANDIDATES:
        candidate = Path(raw)
        if candidate.is_dir():
            return candidate
    raise SystemExit(
        "devkitPro was not found. Install it or pass --devkitpro <path>."
    )


def find_make(devkitpro):
    """Prefer the MSYS2 make that ships with devkitPro.

    The copy of make on the Windows PATH is usually GNU Make 3.81, which is
    too old for the devkitPro rule files.
    """
    candidates = [
        devkitpro / "msys2" / "usr" / "bin" / "make.exe",
        devkitpro / "msys2" / "mingw64" / "bin" / "mingw32-make.exe",
    ]
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    found = shutil.which("make")
    if found:
        return Path(found)
    raise SystemExit("GNU make was not found next to devkitPro nor on PATH.")


def msys_path(path):
    """Translate a Windows path into the MSYS2 spelling used inside make."""
    text = str(path).replace("\\", "/")
    if len(text) > 1 and text[1] == ":":
        return "/" + text[0].lower() + text[2:]
    return text


def build_environment(devkitpro):
    """Environment handed to make.

    The MSYS2 runtime inherits PATH as a POSIX list, so the toolchain
    directories are spelled the way its shell expects them.
    """
    env = dict(os.environ)
    bins = [
        devkitpro / "msys2" / "usr" / "bin",
        devkitpro / "devkitARM" / "bin",
        devkitpro / "tools" / "bin",
    ]
    path = ":".join(msys_path(b) for b in bins) + ":/usr/bin:/bin"
    env["PATH"] = path
    env["DEVKITPRO"] = str(devkitpro).replace("\\", "/")
    env["DEVKITARM"] = str(devkitpro / "devkitARM").replace("\\", "/")
    env["MSYS2_PATH_TYPE"] = "inherit"
    env.pop("MAKEFLAGS", None)
    return env


def stage_romfs():
    """Copy the RomFS tree into the directory the makefile embeds.

    The 3DSX tool refuses an empty RomFS directory, so a marker file keeps
    the packaging step valid while the real game assets are still absent.
    """
    source = ROOT / "romfs_src"
    target = ROOT / "romfs"
    if target.exists():
        shutil.rmtree(target)
    target.mkdir(parents=True)
    if source.is_dir():
        for item in source.rglob("*"):
            relative = item.relative_to(source)
            destination = target / relative
            if item.is_dir():
                destination.mkdir(parents=True, exist_ok=True)
            else:
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(item, destination)
    marker = target / "build.txt"
    marker.write_text(
        "Native Mega Man X4 engine - Nintendo 3DS frontend.\n"
        "The RomFS holds the prepared game assets when they are available.\n",
        encoding="utf-8",
    )
    return target


def run_make(devkitpro, make, jobs, targets):
    env = build_environment(devkitpro)
    command = [
        str(make),
        "-f",
        "Makefile.3ds",
        f"-j{max(1, jobs)}",
        f"DEVKITPRO={env['DEVKITPRO']}",
        f"DEVKITARM={env['DEVKITARM']}",
    ]
    command.extend(targets)
    print("+ " + " ".join(command))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--devkitpro", help="path to the devkitPro installation")
    parser.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--clean", action="store_true", help="remove build output")
    parser.add_argument("--romfs-only", action="store_true",
                        help="only stage the RomFS tree")
    args = parser.parse_args()

    devkitpro = find_devkitpro(args.devkitpro)
    make = find_make(devkitpro)
    print(f"devkitPro: {devkitpro}")
    print(f"make:      {make}")

    stage_romfs()
    if args.romfs_only:
        return

    if args.clean:
        run_make(devkitpro, make, args.jobs, ["clean"])

    run_make(devkitpro, make, args.jobs, ["all"])

    output = ROOT / (TARGET + ".3dsx")
    if output.is_file():
        print(f"Built: {output} ({output.stat().st_size} bytes)")
    else:
        print(f"Build finished but {output} is missing.", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
