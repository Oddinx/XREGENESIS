"""Convert the Intro Stage audio to ROMFS-ready 22050 Hz mono PCM."""

import math
import re
import shutil
import struct
import subprocess
from pathlib import Path
from tempfile import NamedTemporaryFile


ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT.parent / "Regenesisresources/assets"
OUTPUT = ROOT / "romfs/audio"
SAMPLE_RATE = 22050
SAMPLE_BYTES = 2

# File, playback gain, and end time after the audible part. Most source WAVs
# have quiet tails. The charge start is only used until the 1.3 s full-charge
# transition, and the loop uses the sample range of the original WAV import.
SFX = (
    ("LEMON", "regularShot", 0.52, 0.70),
    ("CHARGE_MID", "chargeShotLvl1", 0.60, 0.84),
    ("CHARGE_FULL", "chargeShotLvl2", 0.63, 1.08),
    ("CHARGE_START", "chargingShot", 0.25, 1.50),
    ("CHARGE_LOOP", "chargingShotLoop", 0.25, None),
    ("JUMP", "jump", 0.42, 0.52),
    ("LAND", "land", 0.28, 0.12),
    ("DASH", "dash", 0.42, 0.68),
    ("HURT", "hurt", 0.78, 0.76),
    ("ENEMY_HIT", "smallHit", 0.58, 0.62),
    ("ENEMY_EXPLOSION", "enemyDieSmall", 0.63, 0.84),
    ("DEFLECT", "deflectShot", 0.60, 0.70),
    ("WARNING", "alert1", 0.55, 1.08),
    ("BAR_TICK", "smallEnergyGain", 0.45, 0.045),
    ("HEAVY_STEP", "suitLand2", 0.45, 0.50),
    ("VILE_DASH", "suitDash", 0.45, 0.80),
    ("VILE_PUNCH", "suitPunch", 0.55, 0.70),
    ("VILE_SHOT", "enemyShotFired", 0.50, 0.70),
    ("BOSS_CRASH", "bigExplosion", 0.65, 1.60),
    ("BIG_HIT", "bigHit", 0.55, 1.20),
    ("DOOR_OPEN", "doorOpen", 0.50, 0.40),
    ("DOOR_CLOSE", "doorClosed", 0.70, 1.70),
    ("MOTOR_START", "motorStart", 0.45, 2.20),
    ("MOTOR_STOP", "motorStop", 0.45, 1.90),
    ("HEAVY_MACHINE", "heavyMachine1", 0.56, 1.78),
    ("MENU_CURSOR", "browseMenu", 0.45, 0.20),
    ("MENU_CONFIRM", "upgradeAndStageSelect", 0.55, 1.60),
    ("MENU_DENY", "cantExit", 0.55, 0.80),
    ("FIRE1", "fire1", 0.50, 0.19),
    ("FIRE2", "fire2", 0.50, 0.19),
    ("FIRE3", "fire3", 0.55, 0.55),
    ("ENEMY_SOUND3", "enemySound3", 0.50, 0.38),
    ("ENEMY_SOUND5", "enemySound5", 0.50, 1.06),
    ("ENEMY_SHOT_FIRED3", "enemyShotFired3", 0.50, 0.60),
    ("TELEPORT_OUT", "teleportIn", 0.55, 1.00),
    ("ETANK_FILL", "eTankFilling", 0.45, 0.60),
    ("UPGRADE_POD", "upgradePod", 0.55, 1.30),
    ("UPGRADE_CAPSULE", "upgradeCapsule", 0.55, 4.63),
    ("UPGRADE_BOLT", "electricBolt", 0.55, 1.82),
    ("SPLASH", "splash", 0.50, 1.014),
    ("ENEMY_SMALL_SHOT", "enemySmallShot", 0.50, 0.332),
    ("ENEMY_SHOT_FIRED2", "enemyShotFired2", 0.50, 0.597),
    ("ENEMY_SOUND2", "enemySound2", 0.50, 0.553),
    ("ENEMY_SOUND1", "enemySound1", 0.45, 0.873),
    ("BULLDOZER", "bulldozer", 0.42, 1.277),
    ("SWAMP_CRY", "cry", 0.55, 0.754),
    ("SWAMP_LASER_CHARGE", "bigShotChargeUp", 0.50, 0.798),
    ("SWAMP_LASER", "hugeBlast", 0.54, 2.182),
    ("SWAMP_SHOT", "enemySound4", 0.50, 0.379),
    ("SMALL_BOMB", "smallBomb", 0.50, 0.873),
    ("SWAMP_SMASH", "smashing1", 0.50, 1.138),
    ("SWAMP_SHIELD_END", "enemySound10", 0.50, 0.688),
    ("ICE_BREAK", "iceBreak", 0.55, 1.58),
    ("ICE_BREAK2", "iceBreak2", 0.55, 1.11),
    ("WING_FLAP", "wingFlap", 0.50, 0.595),
    ("FALLING_BLOCK", "fallingBlock", 0.56, 0.247),
    ("DESERT_MECHANICAL", "mechanical", 0.79, 0.432),
    ("DESERT_CHARGE_UP", "desertChargeUp", 0.55, 0.85),
    ("DESERT_BOSS_BLAST", "shot", 0.60, 0.85),
    ("TRAIN_ELECTRICAL", "electrical2", 0.71, 0.554),
    ("CHARGE_BEAM", "chargeShotLvl3", 0.63, 2.144),
    ("AIR_JET_START", "jetStartup", 0.53, 1.978),
    ("AIR_BOSS_WIND", "windSFX", 0.55, 1.252),
    ("AIR_BOSS_LEAP", "enemyLeap", 0.55, 0.554),
    ("AIR_BOSS_LAND", "suitLand2", 0.55, 0.889),
    ("AIR_BOSS_FLY_LOW_RIGHT", "enemySound12", 0.55, 0.425),
    ("AIR_BOSS_FLY_LOW_LEFT", "enemySound12", 0.55, 0.425),
    ("AIR_BOSS_FLY_HIGH_RIGHT", "enemySound12", 0.55, 0.425),
    ("AIR_BOSS_FLY_HIGH_LEFT", "enemySound12", 0.55, 0.425),
    ("AIR_BOSS_IMPACT", "enemySound11", 0.55, 0.686),
    ("X_PUNCH", "xPunch", 0.55, 0.470),
    ("WATER_SHIP_SETTLE", "enemyShotFired", 0.60, 1.917),
    ("WATER_BOMB_HIGH", "heavyMachine1", 0.56, 1.78),
    ("WATER_BOMB_LOW", "heavyMachine1", 0.56, 1.78),
    ("WATER_EARTH_CRACK", "cracking", 0.63, 0.203),
    ("WATER_LIGHT_BEEP", "lightBeep", 0.55, 0.248469),
    ("WATER_BOSS_DASH", "enemySound6", 0.56, 0.336),
    ("WATER_BOSS_SLAM", "enemySound7", 0.63, 2.171),
    ("WATER_BOSS_SHOT", "waterSound1", 0.45, 0.159),
    ("WATER_BOSS_VOLLEY", "waterSound1", 0.45, 0.10),  # shootingTimer restarts the sample on each pair.
    ("WATER_BOSS_STOMP_SHORT", "heavyMachine1", 0.56, 38 / 60),  # Ticks between stomps at 60 FPS.
    ("SPACE_LIFT_HINT", "IntroDataScreen", 0.45, 0.71),
    ("ENEMY_LAND", "enemyLand", 0.45, 0.45),
    ("ENEMY_SOUND13", "enemySound13", 0.45, 0.45),
    ("BEEP", "beep", 0.63, 0.50),
    ("SPACE_PLATFORM_BEEP_MID", "beep", 0.63, 0.50),
    ("SPACE_PLATFORM_BEEP_HIGH", "beep", 0.63, 0.50),
    ("SPACE_PLATFORM_EXPLOSION_2", "enemyDieSmall2", 0.63, "full"),
    ("SPACE_PLATFORM_EXPLOSION_3", "enemyDieSmall3", 0.63, "full"),
    ("RIDE_ARMOR_ACTIVATE", "rideArmorActivate", 0.55, 0.90),
    ("RIDE_ARMOR_DEACTIVATE", "rideArmorActivate", 0.55, 0.90),
    ("SUIT_JUMP", "suitJump", 0.50, 0.55),
    ("SUIT_LAND", "suitLand", 0.45, 0.50),
    ("SPACE_ELECTRICAL", "electrical", 0.55, 0.33),
    ("SPACE_BOSS_SHOT_1", "spaceShot", 0.55, 0.64),
    ("SPACE_BOSS_SHOT_2", "spaceShot", 0.55, 0.64),
    ("SPACE_BOSS_SHOT_3", "spaceShot", 0.55, 0.64),
    ("SPACE_BOSS_SHOT_4", "spaceShot", 0.55, 0.64),
    ("SPACE_BOSS_SHOT_5", "spaceShot", 0.55, 0.64),
    ("SPACE_BOSS_SHOT_6", "spaceShot", 0.55, 0.64),
    ("SPACE_BOSS_SHOT_7", "spaceShot", 0.55, 0.64),
    ("SPACE_SHIELD_END", "enemySound9", 0.55, "full"),
    ("PUNCH_KICK", "punchKick", 0.60, "full"),
    ("ENEMY_DASH", "enemyDash", 0.50, "full"),
    ("PHASE_IN", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_1", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_2", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_3", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_4", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_5", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_6", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_7", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_8", "phaseIn", 0.45, "phase_step"),
    ("PHASE_IN_9", "phaseIn", 0.45, "phase_step"),
    ("HADOUKEN", "hadouken", 0.60, "full"),
    ("SIGMA2_PHASE_IN", "phaseIn", 0.50, "full"),
    ("PHASE_OUT", "phaseOut", 0.50, "full"),
    ("BABY_PHASE", "BabyPhase", 0.48, "full"),
    ("SIGMA2_LASER", "laser", 0.56, "full"),
    ("LIGHTNING_STRIKE", "LightningStrike", 0.56, "full"),
    ("VELGUARDER_HOWL", "howl", 0.50, "full"),
    ("VELGUARDER_ICE1", "enemySound8", 0.45, "full"),
    ("VELGUARDER_ICE2", "enemySound9", 0.45, "full"),
    ("SIGMA_CHARGE_UP", "sigmaChargeUp", 0.55, "full"),
    ("SIGMAWOLF_BOLT", "electricBolt", 0.71, "full"),  # Player -1 dB, default SFX bus -2 dB.
    ("SIGMAWOLF_PAW_CHARGE", "bigShotChargeUp", 0.71, "full"),
    ("SIGMA_DEATH_EXPLOSION", "enemyDieSmall", 0.63, "full"),
    ("ENDING_FORTRESS_BLAST", "bigExplosion", 0.45, "full"),  # Player -5 dB, default SFX bus -2 dB.
    ("INTRO_DATA_SCREEN", "IntroDataScreen", 0.35, "full"),
    ("SHINE", "shine", 0.20, "full"),
    ("CLICK", "click", 0.20, "full"),
    ("PLAYER_DYING", "playerDying", 0.42, "full"),
    ("SIGMA_BIG_SWING", "bigEnemySound", 0.55, "full"),
    ("ENEMY_SHOT_FIRED", "enemyShotFired", 0.47, "full"),  # Player -4.5 dB and default SFX bus -2 dB.
    ("SABER_SWING1", "saber1", 0.56, "full"),
    ("SABER_SWING2", "saber2", 0.56, "full"),
    ("SABER_SWING3", "saber3", 0.56, "full"),
    ("SABER_HIT", "saberHit", 0.56, "full"),
    ("SABER_HIT2", "saberHit2", 0.56, "full"),
    ("SABER_GUARD1", "saberProtectedHit1", 0.56, "full"),
    ("SABER_GUARD2", "saberProtectedHit2", 0.56, "full"),
    ("SABER_LAND", "saberProtected", 0.56, "full"),
    ("ZERO_CHARGE_START", "chargingShotFast", 0.25, 1.0),
    ("ZERO_DIVE_LAND", "kickLand", 0.63, "full"),
    ("ACHIEVEMENT", "achievement", 0.71, "full"),
    ("HEALTH_REFILL", "smallEnergyGain", 0.46, "full"),
    ("ROTOR_LOOP", "helicopter", 0.22, None),
    ("GUN_LOOP", "machineGun", 0.22, None),
    ("MOTOR_LOOP", "motorLoop", 0.35, None),
    ("FIRE_LOOP", "fireLoop", 0.58, None),
    ("TEXT", "text", 0.40, 0.08),
    ("TEXT_ADVANCE", "text2", 0.45, 0.05),
    ("EXTRA_LIFE", "extraLife", 0.50, 2.60),
    ("POWER_UP", "powerUp", 0.58, 3.00),
    ("CHIP_COLLECT", "chipCollect", 0.70, 0.59),
)
OPTIONAL_SFX = {"LAND", "CHARGE_START", "CHARGE_LOOP"}
SFX_PITCH = {
    "WATER_BOMB_HIGH": 1.2,
    "WATER_BOMB_LOW": 0.8,
    "AIR_BOSS_FLY_LOW_RIGHT": 0.5,
    "AIR_BOSS_FLY_LOW_LEFT": 0.4,
    "AIR_BOSS_FLY_HIGH_LEFT": 0.9,
    "SPACE_PLATFORM_BEEP_MID": 1.4,
    "SPACE_PLATFORM_BEEP_HIGH": 1.8,
    "SPACE_BOSS_SHOT_1": 1.4,
    "SPACE_BOSS_SHOT_2": 1.3,
    "SPACE_BOSS_SHOT_3": 1.2,
    "SPACE_BOSS_SHOT_4": 1.1,
    "SPACE_BOSS_SHOT_6": 0.9,
    "SPACE_BOSS_SHOT_7": 0.8,
    "RIDE_ARMOR_ACTIVATE": 1.1,
    "RIDE_ARMOR_DEACTIVATE": 0.8,
    "PHASE_IN": 1.0,
    "PHASE_IN_1": 0.9,
    "PHASE_IN_2": 0.8,
    "PHASE_IN_3": 0.7,
    "PHASE_IN_4": 0.6,
    "PHASE_IN_5": 0.5,
    "PHASE_IN_6": 0.4,
    "PHASE_IN_7": 0.3,
    "PHASE_IN_8": 0.2,
    "PHASE_IN_9": 0.1,
}


def smooth_loop_join(path, loop_offset_bytes=0):
    # Match the endpoint samples with a short tapered correction. The
    # original loop length, phase, and playback rate stay intact.
    file_size = path.stat().st_size
    loop_len = file_size - loop_offset_bytes
    samples = min(64, loop_len // (2 * SAMPLE_BYTES))
    if samples < 2:
        return
    layout = struct.Struct(f"<{samples}h")
    with path.open("r+b") as pcm:
        pcm.seek(loop_offset_bytes)
        first = layout.unpack(pcm.read(layout.size))
        pcm.seek(-layout.size, 2)
        last = layout.unpack(pcm.read(layout.size))
        join = (first[0] + last[-1]) // 2
        head = []
        tail = []
        for i in range(samples):
            weight = 0.5 * (1 + math.cos(math.pi * i / (samples - 1)))
            head.append(round(first[i] + (join - first[0]) * weight))
            tail.append(round(last[-1 - i] + (join - last[-1]) * weight))
        if loop_offset_bytes == 0:
            pcm.seek(0)
            pcm.write(layout.pack(*(min(32767, max(-32768, value)) for value in head)))
        pcm.seek(-layout.size, 2)
        pcm.write(layout.pack(*(min(32767, max(-32768, value)) for value in reversed(tail))))


def convert(ffmpeg, source, output, audio_filter, *dependencies, looping=False, loop_offset_bytes=0, repeats=0):
    newest_input = max(path.stat().st_mtime_ns
                       for path in (source, Path(__file__), *dependencies))
    if output.is_file():
        info = output.stat()
        if info.st_size > 0 and info.st_size % SAMPLE_BYTES == 0 and info.st_mtime_ns >= newest_input:
            return info.st_size, False

    if not ffmpeg:
        raise SystemExit(f"ffmpeg was not found on PATH. It is needed to convert {source.name}.")
    with NamedTemporaryFile(dir=OUTPUT, prefix=output.stem + "_", delete=False) as temp:
        temporary = Path(temp.name)
    try:
        subprocess.run([
            ffmpeg, "-nostdin", "-v", "error", "-y", "-stream_loop", str(repeats), "-i", str(source),
            "-map", "0:a:0", "-af", audio_filter, "-ac", "1", "-ar", str(SAMPLE_RATE),
            "-c:a", "pcm_s16le", "-f", "s16le", str(temporary),
        ], check=True)
        size = temporary.stat().st_size
        if size == 0 or size % SAMPLE_BYTES:
            raise ValueError(f"Invalid PCM output for {source.name}: {size} bytes")
        if looping:
            smooth_loop_join(temporary, loop_offset_bytes)
        temporary.replace(output)
        return size, True
    finally:
        temporary.unlink(missing_ok=True)


def import_value(settings, name):
    match = re.search(rf"^{re.escape(name)}=([\d.]+)$", settings.read_text(encoding="utf-8"), re.M)
    if not match:
        raise ValueError(f"{settings.name} is missing {name}")
    return match[1]


def convert_intro_dialog(ffmpeg, source):
    # Keep the DialogSong fade independent of the data and click sounds. Only
    # the intro cue gets the level adjustment measured against the PC capture.
    from make_game_intro_assets import SCENE, SOURCE, dual_scroll_extra_time, named_animation, read_tracks, scene_resources

    _, resources = scene_resources(SCENE)
    tracks, events = read_tracks(named_animation(resources, "message"))
    timeline = {method: time for time, method in events}
    length = timeline["_return_to_main_screen"] - timeline["_play_music"] + dual_scroll_extra_time(tracks) + 1.0
    # SoundManager raises the music bus from -30 to -6.5 dB over seven seconds.
    fade = "volume='pow(10,(-11.5-23.5*(1-min(t/7,1)))/20)':eval=frame"
    size, _ = convert(ffmpeg, source, OUTPUT / "intro_dialog_bgm.pcm",
                      f"atrim=end={length:.6f},{fade}", SOURCE / SCENE,
                      Path(__file__).with_name("make_game_intro_assets.py"), repeats=1)
    print(f"Intro Dialog BGM: {size:,} bytes")


def write_manifest(rows, fire_loop_offset_bytes, boss_loop_offset_bytes, swamp_loop_offset_bytes,
                   snow_loop_offset_bytes, desert_loop_offset_bytes, train_loop_offset_bytes,
                   sigma1_loop_offset_bytes, fortress_boss1_loop_offset_bytes, sigma2_loop_offset_bytes,
                   fortress_boss2_loop_offset_bytes, sigma3_loop_offset_bytes, sigma4_loop_offset_bytes,
                   credits_loop_offset_bytes, achievements_loop_offset_bytes):
    header = ROOT / "generated/audio_manifest.h"
    contents = f"""// Generated by tools/make_audio_assets.py.
#pragma once

#include <stddef.h>

constexpr int AUDIO_SAMPLE_RATE = {SAMPLE_RATE};
constexpr const char* INTRO_BGM_PATH = "romfs:/audio/intro_bgm.pcm";
constexpr const char* BOSS_BGM_PATH = "romfs:/audio/boss_bgm.pcm";
constexpr const char* INTRO_BOSS_BGM_PATH = "romfs:/audio/intro_boss_bgm.pcm";
constexpr const char* DIALOG_BGM_PATH = "romfs:/audio/dialog_bgm.pcm";
constexpr const char* TITLE_BGM_PATH = "romfs:/audio/title_bgm.pcm";
constexpr const char* STAGE_SELECT_BGM_PATH = "romfs:/audio/stage_select_bgm.pcm";
constexpr const char* FIRE_BGM_PATH = "romfs:/audio/fire_bgm.pcm";
constexpr const char* FIRE_BOSS_BGM_PATH = "romfs:/audio/fire_boss_bgm.pcm";
constexpr const char* BOSS_DEFEATED_BGM_PATH = "romfs:/audio/boss_defeated_bgm.pcm";
constexpr const char* PRE_BOSS_BGM_PATH = "romfs:/audio/pre_boss_bgm.pcm";
constexpr const char* WEAPON_OBTAIN_BGM_PATH = "romfs:/audio/weapon_obtain_bgm.pcm";
constexpr const char* SWAMP_BGM_PATH = "romfs:/audio/swamp_bgm.pcm";
constexpr const char* SNOW_BGM_PATH = "romfs:/audio/snow_bgm.pcm";
constexpr int DESERT_BGM_TRACK = 13;
constexpr const char* DESERT_BGM_PATH = "romfs:/audio/desert_bgm.pcm";
constexpr int TRAIN_BGM_TRACK = 14;
constexpr const char* TRAIN_BGM_PATH = "romfs:/audio/train_bgm.pcm";
constexpr int AIR_BGM_TRACK = 15;
constexpr const char* AIR_BGM_PATH = "romfs:/audio/air_bgm.pcm";
constexpr int WATER_BGM_TRACK = 16;
constexpr const char* WATER_BGM_PATH = "romfs:/audio/water_bgm.pcm";
constexpr int SPACE_BGM_TRACK = 17;
constexpr const char* SPACE_BGM_PATH = "romfs:/audio/space_bgm.pcm";
constexpr int SIGMA1_BGM_TRACK = 18;
constexpr const char* SIGMA1_BGM_PATH = "romfs:/audio/sigma1_bgm.pcm";
constexpr int FORTRESS_BOSS1_BGM_TRACK = 19;
constexpr const char* FORTRESS_BOSS1_BGM_PATH = "romfs:/audio/fortress_boss1_bgm.pcm";
constexpr int SIGMA2_BGM_TRACK = 20;
constexpr const char* SIGMA2_BGM_PATH = "romfs:/audio/sigma2_bgm.pcm";
constexpr int FORTRESS_BOSS2_BGM_TRACK = 21;
constexpr const char* FORTRESS_BOSS2_BGM_PATH = "romfs:/audio/fortress_boss2_bgm.pcm";
constexpr int SIGMA3_BGM_TRACK = 22;
constexpr const char* SIGMA3_BGM_PATH = "romfs:/audio/sigma3_bgm.pcm";
constexpr int SIGMA4_BGM_TRACK = 23;
constexpr const char* SIGMA4_BGM_PATH = "romfs:/audio/sigma4_bgm.pcm";
constexpr int SIGMA_BATTLE_BGM_TRACK = 24;
constexpr const char* SIGMA_BATTLE_BGM_PATH = "romfs:/audio/sigma_battle_bgm.pcm";
constexpr int SIGMA_WOLF_BGM_TRACK = 25;
constexpr const char* SIGMA_WOLF_BGM_PATH = "romfs:/audio/sigma_wolf_bgm.pcm";
constexpr int CREDITS_BGM_TRACK = 26;
constexpr const char* CREDITS_BGM_PATH = "romfs:/audio/credits_bgm.pcm";
constexpr int CAPCOM_BGM_TRACK = 27;
constexpr const char* CAPCOM_BGM_PATH = "romfs:/audio/capcom_bgm.pcm";
constexpr int INTRO_DIALOG_BGM_TRACK = 28;
constexpr const char* INTRO_DIALOG_BGM_PATH = "romfs:/audio/intro_dialog_bgm.pcm";
constexpr int BOSS_TITLE_BGM_TRACK = 29;
constexpr const char* BOSS_TITLE_BGM_PATH = "romfs:/audio/boss_title_bgm.pcm";
constexpr int ACHIEVEMENTS_BGM_TRACK = 30;
constexpr const char* ACHIEVEMENTS_BGM_PATH = "romfs:/audio/achievements_bgm.pcm";
constexpr int CAPSULE_BGM_TRACK = 31;
constexpr const char* CAPSULE_BGM_PATH = "romfs:/audio/capsule_bgm.pcm";
constexpr size_t ACHIEVEMENTS_BGM_LOOP_OFFSET_BYTES = {achievements_loop_offset_bytes};
constexpr size_t CREDITS_BGM_LOOP_OFFSET_BYTES = {credits_loop_offset_bytes};
constexpr size_t FIRE_BOSS_BGM_LOOP_OFFSET_BYTES = {boss_loop_offset_bytes};
constexpr size_t FIRE_BGM_LOOP_OFFSET_BYTES = {fire_loop_offset_bytes};
constexpr size_t SWAMP_BGM_LOOP_OFFSET_BYTES = {swamp_loop_offset_bytes};
constexpr size_t SNOW_BGM_LOOP_OFFSET_BYTES = {snow_loop_offset_bytes};
constexpr size_t DESERT_BGM_LOOP_OFFSET_BYTES = {desert_loop_offset_bytes};
constexpr size_t TRAIN_BGM_LOOP_OFFSET_BYTES = {train_loop_offset_bytes};
constexpr size_t SIGMA1_BGM_LOOP_OFFSET_BYTES = {sigma1_loop_offset_bytes};
constexpr size_t FORTRESS_BOSS1_BGM_LOOP_OFFSET_BYTES = {fortress_boss1_loop_offset_bytes};
constexpr size_t SIGMA2_BGM_LOOP_OFFSET_BYTES = {sigma2_loop_offset_bytes};
constexpr size_t FORTRESS_BOSS2_BGM_LOOP_OFFSET_BYTES = {fortress_boss2_loop_offset_bytes};
constexpr size_t SIGMA3_BGM_LOOP_OFFSET_BYTES = {sigma3_loop_offset_bytes};
constexpr size_t SIGMA4_BGM_LOOP_OFFSET_BYTES = {sigma4_loop_offset_bytes};

struct AudioSfxAsset
{{
    SfxId id;
    const char* path;
    float gain;
}};

constexpr AudioSfxAsset AUDIO_SFX_ASSETS[] =
{{
""" + "\n".join(rows) + "\n};\n"
    header.parent.mkdir(parents=True, exist_ok=True)
    if not header.is_file() or header.read_text(encoding="utf-8") != contents:
        header.write_text(contents, encoding="utf-8")


def main():
    ffmpeg = shutil.which("ffmpeg")
    OUTPUT.mkdir(parents=True, exist_ok=True)

    bgm = ASSETS / "music/IntroLevelSong.ogg"
    bgm_import = bgm.with_suffix(".ogg.import")
    loop_start = import_value(bgm_import, "loop_offset")
    size, converted = convert(ffmpeg, bgm, OUTPUT / "intro_bgm.pcm",
                              f"atrim=start={loop_start}", bgm_import, looping=True)
    boss = ASSETS / "music/Vile.ogg"
    boss_import = boss.with_suffix(".ogg.import")
    size2, _ = convert(ffmpeg, boss, OUTPUT / "boss_bgm.pcm",
                       f"atrim=start={import_value(boss_import, 'loop_offset')}", boss_import, looping=True)
    print(f"Boss BGM: {size2:,} bytes")
    alt = ASSETS / "music/AlternateBossBattleSong.ogg"
    alt_import = alt.with_suffix(".ogg.import")
    size3, _ = convert(ffmpeg, alt, OUTPUT / "intro_boss_bgm.pcm",
                       f"atrim=start={import_value(alt_import, 'loop_offset')}", alt_import, looping=True)
    print(f"Intro boss BGM: {size3:,} bytes")
    dlg = ASSETS / "music/Dialog.ogg"
    dlg_import = dlg.with_suffix(".ogg.import")
    size4, _ = convert(ffmpeg, dlg, OUTPUT / "dialog_bgm.pcm",
                       f"atrim=start={import_value(dlg_import, 'loop_offset')}", dlg_import, looping=True)
    convert_intro_dialog(ffmpeg, dlg)
    convert(ffmpeg, ASSETS / "music/BossIntro.ogg", OUTPUT / "boss_title_bgm.pcm", "volume=-6dB")
    capcom = ASSETS / "music/Capcom.ogg"
    capcom_size, _ = convert(ffmpeg, capcom, OUTPUT / "capcom_bgm.pcm",
                             "volume=-5dB,afade=t=in:d=0.03")
    print(f"Capcom BGM: {capcom_size:,} bytes")
    ttl = ASSETS / "music/MainMenu.ogg"
    size5, _ = convert(ffmpeg, ttl, OUTPUT / "title_bgm.pcm",
                       "atrim=end=60,afade=t=out:st=59.5:d=0.5", ttl.with_suffix(".ogg.import"), looping=True)
    achievements = ASSETS / "music/AchievementsSong.ogg"
    achievements_import = achievements.with_suffix(".ogg.import")
    achievements_loop_bytes = round(float(import_value(achievements_import, "loop_offset")) * SAMPLE_RATE) * SAMPLE_BYTES
    achievements_size, _ = convert(ffmpeg, achievements, OUTPUT / "achievements_bgm.pcm", "volume=-5dB",
                                    achievements_import, looping=True, loop_offset_bytes=achievements_loop_bytes)
    assert 0 <= achievements_loop_bytes < achievements_size
    sel = ASSETS / "music/StageSelect.ogg"
    sel_import = sel.with_suffix(".ogg.import")
    size6, _ = convert(ffmpeg, sel, OUTPUT / "stage_select_bgm.pcm",
                       f"atrim=start={import_value(sel_import, 'loop_offset')}", sel_import, looping=True)
    fire = ASSETS / "music/FireSong.ogg"
    fire_import = fire.with_suffix(".ogg.import")
    fire_loop_sec = float(import_value(fire_import, "loop_offset"))
    fire_loop_bytes = round(fire_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    size7, _ = convert(ffmpeg, fire, OUTPUT / "fire_bgm.pcm",
                       "anull", fire_import, looping=True, loop_offset_bytes=fire_loop_bytes)
    if fire_loop_bytes >= size7:
        fire_loop_bytes = 0
    print(f"Fire BGM: {size7:,} bytes (loop offset {fire_loop_sec:.2f}s = {fire_loop_bytes:,} bytes)")
    swamp = ASSETS / "music/Swamp.ogg"
    swamp_import = swamp.with_suffix(".ogg.import")
    swamp_loop_sec = float(import_value(swamp_import, "loop_offset"))
    swamp_loop_bytes = round(swamp_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    swamp_size, _ = convert(ffmpeg, swamp, OUTPUT / "swamp_bgm.pcm",
                            "anull", swamp_import, looping=True, loop_offset_bytes=swamp_loop_bytes)
    if swamp_loop_bytes >= swamp_size:
        swamp_loop_bytes = 0
    print(f"Swamp BGM: {swamp_size:,} bytes (loop offset {swamp_loop_sec:.2f}s = {swamp_loop_bytes:,} bytes)")
    snow = ASSETS / "music/Snow.ogg"
    snow_import = snow.with_suffix(".ogg.import")
    snow_loop_sec = float(import_value(snow_import, "loop_offset"))
    snow_loop_bytes = round(snow_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    snow_size, _ = convert(ffmpeg, snow, OUTPUT / "snow_bgm.pcm",
                           "anull", snow_import, looping=True, loop_offset_bytes=snow_loop_bytes)
    if snow_loop_bytes >= snow_size:
        snow_loop_bytes = 0
    print(f"Snow BGM: {snow_size:,} bytes (loop offset {snow_loop_sec:.2f}s = {snow_loop_bytes:,} bytes)")

    desert = ASSETS / "music/DesertSong.ogg"
    desert_import = desert.with_suffix(".ogg.import")
    desert_loop_sec = float(import_value(desert_import, "loop_offset"))
    desert_loop_bytes = round(desert_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    desert_size, _ = convert(ffmpeg, desert, OUTPUT / "desert_bgm.pcm",
                             "anull", desert_import, looping=True, loop_offset_bytes=desert_loop_bytes)
    if desert_loop_bytes >= desert_size:
        desert_loop_bytes = 0
    print(f"Desert BGM: {desert_size:,} bytes (loop offset {desert_loop_sec:.2f}s = {desert_loop_bytes:,} bytes)")

    train = ASSETS / "music/Train.ogg"
    train_import = train.with_suffix(".ogg.import")
    train_loop_sec = float(import_value(train_import, "loop_offset"))
    train_loop_bytes = round(train_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    train_size, _ = convert(ffmpeg, train, OUTPUT / "train_bgm.pcm",
                            "anull", train_import, looping=True, loop_offset_bytes=train_loop_bytes)
    if train_loop_bytes >= train_size:
        train_loop_bytes = 0
    print(f"Train BGM: {train_size:,} bytes (loop offset {train_loop_sec:.2f}s = {train_loop_bytes:,} bytes)")
    air = ASSETS / "music/Air.ogg"
    air_size, _ = convert(ffmpeg, air, OUTPUT / "air_bgm.pcm", "anull", air.with_suffix(".ogg.import"), looping=True)
    print(f"Air BGM: {air_size:,} bytes")
    water = ASSETS / "music/Water.ogg"
    water_size, _ = convert(ffmpeg, water, OUTPUT / "water_bgm.pcm", "anull",
                            water.with_suffix(".ogg.import"), looping=True)
    print(f"Water BGM: {water_size:,} bytes")
    space = ASSETS / "music/Space.ogg"
    space_size, _ = convert(ffmpeg, space, OUTPUT / "space_bgm.pcm", "anull",
                            space.with_suffix(".ogg.import"), looping=True)
    print(f"Space BGM: {space_size:,} bytes")
    sigma1 = ASSETS / "music/SigmaFortress1.ogg"
    sigma1_import = sigma1.with_suffix(".ogg.import")
    sigma1_loop_sec = float(import_value(sigma1_import, "loop_offset"))
    sigma1_loop_bytes = round(sigma1_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    sigma1_size, _ = convert(ffmpeg, sigma1, OUTPUT / "sigma1_bgm.pcm", "anull",
                             sigma1_import, looping=True, loop_offset_bytes=sigma1_loop_bytes)
    if sigma1_loop_bytes >= sigma1_size:
        sigma1_loop_bytes = 0
    print(f"Sigma 1 BGM: {sigma1_size:,} bytes (loop offset {sigma1_loop_sec:.3f}s = {sigma1_loop_bytes:,} bytes)")
    fb1 = ASSETS / "music/FortressBoss1.ogg"
    fb1_import = fb1.with_suffix(".ogg.import")
    fb1_loop_sec = float(import_value(fb1_import, "loop_offset"))
    fb1_loop_bytes = round(fb1_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    fb1_size, _ = convert(ffmpeg, fb1, OUTPUT / "fortress_boss1_bgm.pcm", "anull",
                          fb1_import, looping=True, loop_offset_bytes=fb1_loop_bytes)
    if fb1_loop_bytes >= fb1_size:
        fb1_loop_bytes = 0
    print(f"Fortress Boss 1 BGM: {fb1_size:,} bytes (loop offset {fb1_loop_sec:.3f}s = {fb1_loop_bytes:,} bytes)")
    sigma2 = ASSETS / "music/SigmaFortress2.ogg"
    sigma2_import = sigma2.with_suffix(".ogg.import")
    sigma2_loop_sec = float(import_value(sigma2_import, "loop_offset"))
    sigma2_loop_bytes = round(sigma2_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    sigma2_size, _ = convert(ffmpeg, sigma2, OUTPUT / "sigma2_bgm.pcm", "anull",
                             sigma2_import, looping=True, loop_offset_bytes=sigma2_loop_bytes)
    if sigma2_loop_bytes >= sigma2_size:
        sigma2_loop_bytes = 0
    print(f"Sigma 2 BGM: {sigma2_size:,} bytes (loop offset {sigma2_loop_sec:.3f}s = {sigma2_loop_bytes:,} bytes)")
    fb2 = ASSETS / "music/FortressBoss2.ogg"
    fb2_import = fb2.with_suffix(".ogg.import")
    fb2_loop_sec = float(import_value(fb2_import, "loop_offset"))
    fb2_loop_bytes = round(fb2_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    fb2_size, _ = convert(ffmpeg, fb2, OUTPUT / "fortress_boss2_bgm.pcm", "anull",
                          fb2_import, looping=True, loop_offset_bytes=fb2_loop_bytes)
    if fb2_loop_bytes >= fb2_size:
        fb2_loop_bytes = 0
    print(f"Fortress Boss 2 BGM: {fb2_size:,} bytes (loop offset {fb2_loop_sec:.3f}s = {fb2_loop_bytes:,} bytes)")
    sigma3 = ASSETS / "music/SigmaFortress3.ogg"
    sigma3_import = sigma3.with_suffix(".ogg.import")
    sigma3_loop_sec = float(import_value(sigma3_import, "loop_offset"))
    sigma3_loop_bytes = round(sigma3_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    sigma3_size, _ = convert(ffmpeg, sigma3, OUTPUT / "sigma3_bgm.pcm", "anull",
                             sigma3_import, looping=True, loop_offset_bytes=sigma3_loop_bytes)
    if sigma3_loop_bytes >= sigma3_size:
        sigma3_loop_bytes = 0
    print(f"Sigma 3 BGM: {sigma3_size:,} bytes (loop offset {sigma3_loop_sec:.3f}s = {sigma3_loop_bytes:,} bytes)")
    sigma4 = ASSETS / "music/SigmaFortress4.ogg"
    sigma4_import = sigma4.with_suffix(".ogg.import")
    sigma4_loop_sec = float(import_value(sigma4_import, "loop_offset"))
    sigma4_loop_bytes = round(sigma4_loop_sec * SAMPLE_RATE) * SAMPLE_BYTES
    sigma4_size, _ = convert(ffmpeg, sigma4, OUTPUT / "sigma4_bgm.pcm", "anull",
                             sigma4_import, looping=True, loop_offset_bytes=sigma4_loop_bytes)
    if sigma4_loop_bytes >= sigma4_size:
        sigma4_loop_bytes = 0
    print(f"Sigma 4 BGM: {sigma4_size:,} bytes (loop offset {sigma4_loop_sec:.3f}s = {sigma4_loop_bytes:,} bytes)")
    sigma_battle = ASSETS / "music/Sigma.ogg"
    sigma_battle_size, _ = convert(ffmpeg, sigma_battle, OUTPUT / "sigma_battle_bgm.pcm", "anull",
                                  sigma_battle.with_suffix(".ogg.import"), looping=True)
    print(f"Sigma battle BGM: {sigma_battle_size:,} bytes")
    for title, name in (("SigmaWolf", "sigma_wolf"), ("Credits", "credits")):
        track = ASSETS / f"music/{title}.ogg"
        settings = track.with_suffix(".ogg.import")
        loop_bytes = round(float(import_value(settings, "loop_offset")) * SAMPLE_RATE) * SAMPLE_BYTES
        track_size, _ = convert(ffmpeg, track, OUTPUT / f"{name}_bgm.pcm", "anull", settings,
                                looping=True, loop_offset_bytes=loop_bytes)
        assert 0 <= loop_bytes < track_size
        print(f"{title} BGM: {track_size:,} bytes (loop offset {loop_bytes:,} bytes)")
    fb = ASSETS / "music/BossBattle.ogg"
    fb_import = fb.with_suffix(".ogg.import")
    fb_loop_bytes = round(float(import_value(fb_import, "loop_offset")) * SAMPLE_RATE) * SAMPLE_BYTES
    size8, _ = convert(ffmpeg, fb, OUTPUT / "fire_boss_bgm.pcm", "anull", fb_import,
                       looping=True, loop_offset_bytes=fb_loop_bytes)
    if fb_loop_bytes >= size8:
        fb_loop_bytes = 0
    print(f"Fire boss BGM: {size8:,} bytes (loop offset {fb_loop_bytes:,} bytes)")
    bd = ASSETS / "music/BossDefeated.ogg"
    size9, _ = convert(ffmpeg, bd, OUTPUT / "boss_defeated_bgm.pcm", "anull",
                       bd.with_suffix(".ogg.import"), looping=False)
    print(f"Boss defeated BGM: {size9:,} bytes")
    pb = ASSETS / "music/PreBoss.ogg"
    size10, _ = convert(ffmpeg, pb, OUTPUT / "pre_boss_bgm.pcm", "anull",
                        pb.with_suffix(".ogg.import"), looping=True)
    print(f"Pre-boss BGM: {size10:,} bytes")
    wo = ASSETS / "music/WeaponObtainSong.ogg"
    size11, _ = convert(ffmpeg, wo, OUTPUT / "weapon_obtain_bgm.pcm", "anull",
                        wo.with_suffix(".ogg.import"), looping=True)
    print(f"Weapon obtain BGM: {size11:,} bytes")
    capsule = ASSETS / "music/Capsule.ogg"
    capsule_size, _ = convert(ffmpeg, capsule, OUTPUT / "capsule_bgm.pcm",
                              "volume=-4dB", capsule.with_suffix(".ogg.import"), looping=True)
    print(f"Capsule BGM: {capsule_size:,} bytes")
    print(f"Menu BGM: {size5:,} + {size6:,} bytes")
    print(f"Dialog BGM: {size4:,} bytes")
    print(f"Intro BGM: {bgm.name}, {size:,} bytes, {size / (SAMPLE_RATE * SAMPLE_BYTES):.2f} s")

    rows = []
    sfx_bytes = 0
    converted_count = int(converted)
    lift_sfx = (ROOT / "generated/space_lift_sfx.h").read_text(encoding="utf-8")
    lift_starts = [
        (f"SPACE_LIFT_START_{ticks}", "motorStart", 0.45, int(ticks) / 60)
        for ticks in re.findall(r"^SPACE_LIFT_START\((\d+)\)$", lift_sfx, re.M)
    ]
    lift_stop = ("SPACE_LIFT_STOP", "motorStop", 0.45, "full")
    bolt_cuts = (ROOT / "generated/sigmawolf_bolt_audio.h").read_text(encoding="utf-8")
    bolt_clip = next(row for row in SFX if row[0] == "SIGMAWOLF_BOLT")
    # Godot restarts the shared bolt player on each pulse. Let the tail play on the last pulse.
    wolf_bolts = [(f"{bolt_clip[0]}_{ticks}", bolt_clip[1], bolt_clip[2], int(ticks) / 60)
                  for ticks in re.findall(r"^SIGMAWOLF_BOLT_CUT\((\d+)\)$", bolt_cuts, re.M)]
    for name, stem, gain, end in (*SFX, *lift_starts, lift_stop, *wolf_bolts):
        source = ASSETS / "sounds" / f"{stem}.wav"
        target = OUTPUT / f"sfx_{name.lower()}.pcm"
        if not source.is_file() and name in OPTIONAL_SFX:
            target.unlink(missing_ok=True)
            continue
        if end == "full":
            size, converted = convert(ffmpeg, source, target, "anull")
        elif end == "phase_step":
            # sigma_boss_1.gd: pistonGunTimer (0.1 s) restarts one phase_in_sfx player with descending pitch.
            # Pitch-shift first, then trim output to 0.10 s so consecutive ticks never overlap on 3DS voices.
            rate = round(SAMPLE_RATE * SFX_PITCH[name])
            audio_filter = (f"aresample={SAMPLE_RATE},asetrate={rate},aresample={SAMPLE_RATE},"
                            "atrim=end=0.10,afade=t=out:st=0.088:d=0.012")
            size, converted = convert(ffmpeg, source, target, audio_filter)
        elif name.startswith("SPACE_LIFT_START_"):
            samples = round(end * SAMPLE_RATE)
            fade_samples = round(0.012 * SAMPLE_RATE)
            audio_filter = (f"aresample={SAMPLE_RATE},atrim=end_sample={samples},"
                            f"afade=t=out:ss={samples - fade_samples}:ns={fade_samples - 1}")
            size, converted = convert(ffmpeg, source, target, audio_filter)
        elif end is None:
            settings = source.with_suffix(".wav.import")
            loop_end = import_value(settings, "edit/loop_end")
            size, converted = convert(ffmpeg, source, target, f"atrim=end_sample={loop_end}",
                                      settings, looping=True)
        else:
            fade = 0.012
            audio_filter = f"atrim=end={end},afade=t=out:st={end - fade:.3f}:d={fade}"
            if name in SFX_PITCH:
                rate = round(SAMPLE_RATE * SFX_PITCH[name])
                audio_filter += f",aresample={SAMPLE_RATE},asetrate={rate}"
            size, converted = convert(ffmpeg, source, target, audio_filter)
        sfx_bytes += size
        converted_count += int(converted)
        rows.append(f'    {{ SFX_{name}, "romfs:/audio/{target.name}", {gain:.2f}f }},')

    write_manifest(rows, fire_loop_bytes, fb_loop_bytes, swamp_loop_bytes, snow_loop_bytes, desert_loop_bytes,
                   train_loop_bytes, sigma1_loop_bytes, fb1_loop_bytes, sigma2_loop_bytes, fb2_loop_bytes,
                   sigma3_loop_bytes, sigma4_loop_bytes, loop_bytes, achievements_loop_bytes)
    print(f"Intro SFX: {len(rows)} clips, {sfx_bytes:,} bytes PCM, {converted_count} audio files converted")


if __name__ == "__main__":
    main()
