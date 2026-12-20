#pragma once

enum SfxId
{
	SFX_LEMON,
	SFX_CHARGE_MID,
	SFX_CHARGE_FULL,
	SFX_CHARGE_START,
	SFX_CHARGE_LOOP,
	SFX_JUMP,
	SFX_LAND,
	SFX_DASH,
	SFX_HURT,
	SFX_ENEMY_HIT,
	SFX_ENEMY_EXPLOSION,
	SFX_DEFLECT,
	SFX_WARNING,
	SFX_BAR_TICK,
	SFX_HEAVY_STEP,
	SFX_VILE_DASH,
	SFX_VILE_PUNCH,
	SFX_VILE_SHOT,
	SFX_BOSS_CRASH,
	SFX_BIG_HIT,
	SFX_HEAVY_MACHINE,
	SFX_DOOR_OPEN,
	SFX_DOOR_CLOSE,
	SFX_MOTOR_START,
	SFX_MOTOR_STOP,
	SFX_MENU_CURSOR,
	SFX_MENU_CONFIRM,
	SFX_MENU_DENY,
	SFX_FIRE1,
	SFX_FIRE2,
	SFX_FIRE3,
	SFX_ENEMY_SOUND3,
	SFX_ENEMY_SOUND5,
	SFX_ENEMY_SHOT_FIRED3,
	SFX_TELEPORT_OUT,
	SFX_ETANK_FILL,
	SFX_UPGRADE_POD,
	SFX_UPGRADE_CAPSULE,
	SFX_UPGRADE_BOLT,
	SFX_SPLASH,
	SFX_ENEMY_SMALL_SHOT,
	SFX_ENEMY_SHOT_FIRED2,
	SFX_ENEMY_SOUND2,
	SFX_BULLDOZER,
	SFX_SWAMP_CRY,
	SFX_SWAMP_LASER_CHARGE,
	SFX_SWAMP_LASER,
	SFX_SWAMP_SHOT,
	SFX_SMALL_BOMB,
	SFX_SWAMP_SMASH,
	SFX_SWAMP_SHIELD_END,
	SFX_ICE_BREAK,
	SFX_ICE_BREAK2,
	SFX_WING_FLAP,
	SFX_FALLING_BLOCK,
	SFX_DESERT_MECHANICAL,
	SFX_DESERT_CHARGE_UP,
	SFX_DESERT_BOSS_BLAST,
	SFX_ENEMY_SOUND1,
	SFX_TRAIN_ELECTRICAL,
	SFX_CHARGE_BEAM,
	SFX_AIR_JET_START,
	SFX_AIR_BOSS_WIND,
	SFX_AIR_BOSS_LEAP,
	SFX_AIR_BOSS_LAND,
	SFX_AIR_BOSS_FLY_LOW_RIGHT,
	SFX_AIR_BOSS_FLY_LOW_LEFT,
	SFX_AIR_BOSS_FLY_HIGH_RIGHT,
	SFX_AIR_BOSS_FLY_HIGH_LEFT,
	SFX_AIR_BOSS_IMPACT,
	SFX_X_PUNCH,
	SFX_WATER_SHIP_SETTLE,
	SFX_WATER_BOMB_HIGH,
	SFX_WATER_BOMB_LOW,
	SFX_WATER_EARTH_CRACK,
	SFX_WATER_LIGHT_BEEP,
	SFX_ROTOR_LOOP,
	SFX_GUN_LOOP,
	SFX_MOTOR_LOOP,
	SFX_FIRE_LOOP,
	SFX_TEXT,
	SFX_TEXT_ADVANCE,
	SFX_EXTRA_LIFE,
	SFX_POWER_UP,
	SFX_CHIP_COLLECT,
	SFX_COUNT
};

void audioInit();
bool audioIsEnabled();
void audioPlayBgm();
// Switch the music: -1 silence, 0 stage song, 1 Vile battle song, 2 intro boss battle song, 3 dialogue song,
// 4 title, 5 stage select, 6 Fire Stage, 7 Fire boss, 8 boss defeated, 9 pre-boss, 10 weapon obtain.
void audioSetBgm(int track);
void audioSetPaused(bool paused);
void audioUpdate();
void audioPlaySfx(SfxId id);
void audioPlaySfxAtVolume(SfxId id, float volumeScale);
// Starting or stopping the loop also ends the one-shot charge buildup.
void audioSetChargeLoop(bool active);
// Start or stop one of the looping boss sounds (SFX_ROTOR_LOOP, SFX_GUN_LOOP).
void audioSetLoop(SfxId id, bool active);
void audioStopLoops();
// Loop volume 0..1, so a boss far from X cannot be heard.
void audioSetLoopVolume(SfxId id, float volume);
void audioExit();
