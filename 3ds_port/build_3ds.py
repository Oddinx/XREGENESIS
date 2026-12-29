"""Build the Nintendo 3DS viewer of the X sprite sheet.

Windows native: the devkitPro installation on this machine drives GNU make
from its bundled MSYS2 runtime.  The script first turns the extracted sprite
sheet into the texture and the animation table the C side needs, then runs
make to produce the ``.3dsx``.

    python build_3ds.py             build the viewer
    python build_3ds.py --assets    only refresh the generated assets
    python build_3ds.py --clean     remove the build output first
"""
import argparse
from io import BytesIO
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent

TARGET = "mmx3ds"

# devkitPro locations probed when the environment does not name one.
DEVKITPRO_CANDIDATES = (
    "C:/devkitPro",
    "D:/devkitPro",
    "/opt/devkitpro",
    "/c/devkitPro",
)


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


def build_assets():
    """Build the player atlases and animation tables."""
    for script in ("make_x_assets.py", "make_x_armor_assets.py", "make_zero_assets.py", "make_zero_fx_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / script)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), check=True)


def build_lighting_assets(devkitpro):
    """Export the PointLight2D tables and the shared radial light texture."""
    command = [sys.executable, str(ROOT / "tools" / "make_lighting_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)

def build_fx_assets(devkitpro):
    """Pack shared effects and special weapon sprites."""
    command = [sys.executable, str(ROOT / "tools" / "make_fx_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_stage_assets():
    """Turn the Intro Stage into its map and its texture of tiles."""
    command = [sys.executable, str(ROOT / "tools" / "make_stage_assets.py")]
    print("+ " + " ".join(command))
    subprocess.run(command, cwd=str(ROOT), check=True)


def build_bg_assets(devkitpro):
    """Pack the Intro Stage parallax backgrounds and their draw metadata."""
    command = [sys.executable, str(ROOT / "tools" / "make_bg_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_fire_assets(devkitpro):
    """Pack the traversable Fire Stage (map, tiles, backgrounds)."""
    command = [sys.executable, str(ROOT / "tools" / "make_fire_stage_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_fire_entities_assets(devkitpro):
    """Pack the Fire Stage entities (walls, blocks, boxes, doors, spawns)."""
    command = [sys.executable, str(ROOT / "tools" / "make_fire_entities_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_swamp_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_swamp_stage_assets.py", "make_swamp_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_snow_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_snow_stage_assets.py", "make_snow_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_desert_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_desert_stage_assets.py", "make_desert_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_train_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_train_stage_assets.py", "make_train_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_air_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_air_stage_assets.py", "make_air_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_water_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_water_stage_assets.py", "make_water_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_space_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_space_stage_assets.py", "make_space_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_sigma1_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_sigma1_stage_assets.py", "make_vile_boss_assets.py", "make_sigma1_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_sigma2_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_sigma2_stage_assets.py", "make_sigma2_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_sigma3_assets(devkitpro):
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    for name in ("make_sigma3_stage_assets.py", "make_vile_onfoot_boss_assets.py"):
        command = [sys.executable, str(ROOT / "tools" / name)]
        print("+ " + " ".join(command))
        subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_sigma4_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_sigma4_stage_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_gameplay_assets(devkitpro):
    """Pack the health bar and enemies and extract Intro Stage spawn markers."""
    command = [sys.executable, str(ROOT / "tools" / "make_gameplay_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_audio_assets():
    """Convert the Intro Stage music and sound effects for NDSP."""
    command = [sys.executable, str(ROOT / "tools" / "make_audio_assets.py")]
    print("+ " + " ".join(command))
    subprocess.run(command, cwd=str(ROOT), check=True)


def build_props_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_props_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_beeblader_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_beeblader_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_vile_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_vile_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_fire_boss_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_fire_boss_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_intro_boss_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_intro_boss_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)

def build_boss_warning_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_boss_warning_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)

def build_weapon_obtain_assets(devkitpro):
    """Pack the weapon obtain screens through Space."""
    command = [sys.executable, str(ROOT / "tools" / "make_weapon_obtain_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_menu_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_menu_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)


def build_dialog_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_dialog_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)

def build_upgrade_pod_assets(devkitpro):
    command = [sys.executable, str(ROOT / "tools" / "make_upgrade_pod_assets.py")]
    print("+ " + " ".join(command))
    env = dict(os.environ, DEVKITPRO=str(devkitpro))
    subprocess.run(command, cwd=str(ROOT), env=env, check=True)

def build_icon():
    """Compose the first X extra-life frame into a 48x48 launcher icon."""
    from PIL import Image

    source = ROOT.parent / "Regenesisresources/assets/sprites/Items/extraLife.png"
    with Image.open(source) as sheet:
        portrait = sheet.crop((0, 0, 16, 16)).convert("RGBA")
    portrait = portrait.resize((32, 32), Image.Resampling.NEAREST)
    icon = Image.new("RGB", (48, 48), (12, 26, 54))
    icon.paste(portrait, (8, 8), portrait)

    encoded = BytesIO()
    icon.save(encoded, format="PNG")
    data = encoded.getvalue()
    output = ROOT / "icon.png"
    if not output.is_file() or output.read_bytes() != data:
        output.write_bytes(data)


def stage_romfs():
    """Make sure the RomFS carries a marker file.

    The 3DSX tool refuses an empty RomFS directory, so a marker file keeps
    the packaging step valid.
    """
    romfs = ROOT / "romfs"
    romfs.mkdir(parents=True, exist_ok=True)
    marker = romfs / "build.txt"
    marker.write_text(
        "X sprite viewer for the Nintendo 3DS.\n"
        "The RomFS holds the packed sprite sheet of the player character,\n"
        "the texture of the effects and the map of the Intro Stage.\n",
        encoding="utf-8",
    )
    return romfs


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
    parser.add_argument(
        "--assets",
        action="store_true",
        help="only refresh the generated assets",
    )
    args = parser.parse_args()

    devkitpro = find_devkitpro(args.devkitpro)
    make = find_make(devkitpro)
    print(f"devkitPro: {devkitpro}")
    print(f"make:      {make}")

    subprocess.run([sys.executable, str(ROOT / "tools/make_loc_assets.py")], cwd=ROOT,
                   env={**os.environ, "DEVKITPRO": str(devkitpro)}, check=True)
    build_assets()
    build_fx_assets(devkitpro)
    build_lighting_assets(devkitpro)
    build_stage_assets()
    build_bg_assets(devkitpro)
    build_fire_assets(devkitpro)
    build_fire_entities_assets(devkitpro)
    build_swamp_assets(devkitpro)
    build_snow_assets(devkitpro)
    build_desert_assets(devkitpro)
    build_train_assets(devkitpro)
    build_air_assets(devkitpro)
    build_water_assets(devkitpro)
    build_space_assets(devkitpro)
    build_sigma1_assets(devkitpro)
    build_sigma2_assets(devkitpro)
    build_sigma3_assets(devkitpro)
    build_sigma4_assets(devkitpro)
    for boss in ("velguarder", "sigma", "sigmawolf"):
        command = [sys.executable, str(ROOT / "tools" / f"make_{boss}_boss_assets.py")]
        subprocess.run(command, cwd=ROOT, env={**os.environ, "DEVKITPRO": str(devkitpro)}, check=True)
    for script in ("make_game_intro_assets.py", "make_save_slots_assets.py",
                   "make_main_menu_assets.py", "make_game_ending_assets.py",
                   "make_results_menu_assets.py", "make_boss_title_assets.py", "make_achievements_assets.py",
                   "make_bottom_hud_assets.py", "make_stage_select_assets.py"):
        subprocess.run([sys.executable, str(ROOT / "tools" / script)],
                       cwd=ROOT, env={**os.environ, "DEVKITPRO": str(devkitpro)}, check=True)
    build_gameplay_assets(devkitpro)
    build_props_assets(devkitpro)
    build_beeblader_assets(devkitpro)
    build_vile_assets(devkitpro)
    build_fire_boss_assets(devkitpro)
    build_intro_boss_assets(devkitpro)
    build_boss_warning_assets(devkitpro)
    build_dialog_assets(devkitpro)
    build_upgrade_pod_assets(devkitpro)
    build_weapon_obtain_assets(devkitpro)
    build_menu_assets(devkitpro)
    build_audio_assets()
    build_icon()
    stage_romfs()
    if args.assets:
        return 0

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
