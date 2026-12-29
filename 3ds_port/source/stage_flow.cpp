/* Stage flow: warps, checkpoints, the intro wake-up and the stage reset. */
#include <array>
#include <limits>

#include "achievements.h"
#include "air_progression.h"
#include "air_gimmicks.h"
#include "air_enemies.h"
#include "air_stage.h"
#include "water_stage.h"
#include "water_gimmicks.h"
#include "water_enemies.h"
#include "water_progression.h"
#include "space_enemies.h"
#include "space_gimmicks.h"
#include "space_progression.h"
#include "space_stage.h"
#include "sigma1_progression.h"
#include "sigma1_bosses.h"
#include "sigma1_enemies.h"
#include "sigma1_gimmicks.h"
#include "sigma1_stage.h"
#include "sigma2_progression.h"
#include "sigma2_bosses.h"
#include "sigma2_enemies.h"
#include "sigma2_gimmicks.h"
#include "sigma2_stage.h"
#include "sigma3_progression.h"
#include "sigma3_bosses.h"
#include "sigma3_enemies.h"
#include "sigma3_gimmicks.h"
#include "sigma3_stage.h"
#include "sigma4_progression.h"
#include "sigma4_stage.h"
#include "sigma4_bosses.h"
#include "boss_air.h"
#include "boss_water.h"
#include "boss_space.h"
#include "audio.h"
#include "boss_beeblader.h"
#include "boss_death.h"
#include "boss_intro.h"
#include "boss_vile.h"
#include "boss_fire.h"
#include "boss_swamp.h"
#include "boss_snow.h"
#include "boss_desert.h"
#include "boss_train.h"
#include "camera.h"
#include "character_swap.h"
#include "collectibles.h"
#include "desert_progression.h"
#include "desert_stage.h"
#include "train_progression.h"
#include "train_enemies.h"
#include "train_gimmicks.h"
#include "train_stage.h"
#include "dialog.h"
#include "stage_intro_dialog.h"
#include "enemies.h"
#include "enemy_system.h"
#include "fire_enemies.h"
#include "fire_entities.h"
#include "fire_intro_dialog.h"
#include "fire_progression.h"
#include "game_view.h"
#include "intro_progression.h"
#include "pickups.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_respawn.h"
#include "stage_manager.h"
#include "swamp_progression.h"
#include "swamp_enemies.h"
#include "swamp_stage.h"
#include "snow_enemies.h"
#include "snow_gimmicks.h"
#include "desert_enemies.h"
#include "desert_gimmicks.h"
#include "snow_progression.h"
#include "snow_stage.h"
#include "upgrade_pod.h"
#include "vfx.h"
#include "water.h"
#include "weapon_obtain.h"
#include "weapons.h"
#include "weapons_zero.h"

namespace gameflow {

int wakeState; // 0 none, 1 dark delay, 2 dialogue, 3 standing up.
float wakeDark;

namespace {

StageIntroDialog s_fireIntroDialog(fireIntroLines);

struct Checkpoint
{
	float spawnX, spawnY;
};

/* Respawn slots from intro_level.gd, indexed by checkpoint number minus one. */
static constexpr std::array<Checkpoint, 4> STAGE_CHECKPOINTS = {{
	{ 1125.0f, -682.0f },
	{ 4700.0f, -790.0f },
	{ 6420.0f, -765.0f },
	{ 8325.0f,   32.0f }
}};

static constexpr int WARP_INTRO_BOSS = 4;
static constexpr int WARP_ELEVATOR = 5;

/* The wake-up of the intro: X kneels in the dark room under the broken
 * capsule while Zero calls him, then the lights come up and he stands. */
static constexpr DialogLine WAKE_LINES[] = {
	{ DLG_ZERO, LocKey::introZero1 },
	{ DLG_X_CLOSED, LocKey::introX1 },
	{ DLG_ZERO, LocKey::introZero2 },
	{ DLG_X_CLOSED, LocKey::introX2 },
	{ DLG_ZERO, LocKey::introZero3 },
};
static constexpr int WAKE_DELAY_TICKS = 120;     /* startIntroDialogTimer, 2.0 s */
static constexpr int WAKE_BREAK_TICK = 51; // introCutsceneEndedTimer, 0.85 s.
int s_wakeTicks;
int s_wakeLightTicks;

struct DoorInput
{
	int direction;
	bool walking;
	bool wasActive;
	bool running;
	bool frozen;
};

DoorInput s_door;

void wakeStart()
{
	wakeState = 1;
	s_wakeTicks = 0;
	s_wakeLightTicks = 0;
	wakeDark = 1.0f;
	audioSetBgm(dialogSkipsStory() ? 0 : 3);
}

} // namespace

void wakeUpdate(int& checkpoint)
{
	if (!wakeState)
		return;
	++s_wakeTicks;
	if (wakeState < 3)
		++s_wakeLightTicks;
	if (wakeState == 1 && s_wakeTicks >= WAKE_DELAY_TICKS)
	{
		wakeState = 2;
		dialogStart(WAKE_LINES, (int)(sizeof(WAKE_LINES) / sizeof(WAKE_LINES[0])));
	}
	else if (wakeState == 2)
	{
		if (dialogFinished())
		{
			wakeState = 3;
			s_wakeTicks = 0;
			// intro_level.gd records checkpoint 1 when the opening dialogue ends.
			checkpoint = 1;
			// The existing swamp charge slot contains Godot's bigShotChargeUp sample.
			audioPlaySfx(SFX_SWAMP_LASER_CHARGE);
		}
	}
	if (wakeState == 3)
	{
		if (s_wakeTicks == WAKE_BREAK_TICK)
		{
			wakeDark = 0.0f;
			cameraShake(4.0f);
			audioSetBgm(0);
		}
		if (stageRespawn::readyFinished(s_wakeTicks))
			wakeState = 0;
	}
}

int wakeReadyAge() { return wakeState == 3 ? s_wakeTicks : -1; }
int wakeLightAge()
{
	// AmbientLightTimer restores the initial light level after 0.4 s.
	return s_wakeLightTicks > 24 ? s_wakeLightTicks - 24 : 0;
}

int wakeFlashAlpha()
{
	if (wakeState != 3 || s_wakeTicks < WAKE_BREAK_TICK)
		return 0;
	// The IntroWhite animation reaches full opacity at 4 ticks and fades from 7 to 58.
	const int age = s_wakeTicks - WAKE_BREAK_TICK;
	if (age < 4)
		return age * 255 / 4;
	if (age <= 7)
		return 255;
	return age < 58 ? (58 - age) * 255 / 51 : 0;
}

namespace {

void setIntroCamera()
{
	cameraSetZones(introCameraZones, sizeof(introCameraZones) / sizeof(introCameraZones[0]));
}

int startIntroStage()
{
	setIntroCamera();
	gameview::setupIntroBackground();
	dialogReset();
	return gameview::animIndexOf("kneeling");
}

int startFireStage()
{
	s_fireIntroDialog.reset();
	gameview::setupFireBackground();
	/* Put every Intro-only system into an inert state. */
	propsReset(false);
	for (int slot = 0; slot < 4; ++slot)
		propsSetExtraSolid(slot, false, 0.0f, 0.0f, 0.0f, 0.0f);
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(fireCameraZones, FIRE_ZONE_COUNT);
	return gameview::idleAnimation;
}

void resetIntroStage(Player& player, int activeCheckpoint, int warp)
{
	const bool startInIntroRoom = activeCheckpoint == 0;
	const bool pastBeeBlader = activeCheckpoint == (int)STAGE_CHECKPOINTS.size() ||
	                           warp == WARP_INTRO_BOSS;
	propsReset(pastBeeBlader);
	beeBladerReset(pastBeeBlader);
	vileReset();
	introBossReset(activeCheckpoint == (int)STAGE_CHECKPOINTS.size() || warp == WARP_ELEVATOR);
	if (startInIntroRoom)
		playerReset(&player);
	else
	{
		const Checkpoint& checkpoint = STAGE_CHECKPOINTS[activeCheckpoint - 1];
		playerResetAt(&player, checkpoint.spawnX, checkpoint.spawnY);
	}
	if (warp > 0)
		playerResetAt(&player, WARP_TARGETS[warp].x, WARP_TARGETS[warp].y);
	enemiesReset(startInIntroRoom);
	collectiblesReset();
}

void resetFireStage(Player& player, int activeCheckpoint, int warp)
{
	if (activeCheckpoint == 0)
		playerReset(&player);
	else
	{
		const FireCheckpoint& checkpoint = fireCheckpoints[activeCheckpoint - 1];
		playerResetAt(&player, checkpoint.x, checkpoint.y);
		if (checkpoint.faceLeft)
			player.facing = -1;
	}
	if (warp > 0)
		playerResetAt(&player, FIRE_WARP_TARGETS[warp].x, FIRE_WARP_TARGETS[warp].y);
	enemiesReset(false);
	feReset(&player);
	fireBossReset();
	upgradePodReset();
}

void afterIntroReset(int activeCheckpoint, int warp)
{
	if (activeCheckpoint == 0 && warp <= 0)
		wakeStart();
	else
		audioSetBgm(0);
}

void afterFireReset(int checkpoint, int warp)
{
	gameview::fireBgTicks = 0;
	audioSetBgm(6);
	s_fireIntroDialog.queueOnReset(checkpoint == 0 && warp <= 0 && !gameStateBossDefeated(MAV_FIRE),
	                              FIRE_INTRO_DIALOG_DELAY);
}

int startSwampStage()
{
	// The shared weapon traces can still see boss state from the previous stage.
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	swamp::start();
	return gameview::idleAnimation;
}

void resetSwampStage(Player& player, int checkpoint, int warp)
{
	swamp::reset(player, checkpoint);
	upgradePodReset();
	if (warp >= 0)
		playerResetAt(&player, SWAMP_WARP_TARGETS[warp].x, SWAMP_WARP_TARGETS[warp].y);
}

void afterSwampReset(int checkpoint, int)
{
	swamp::boss::reset();
	swamp::afterReset(checkpoint);
}

void advanceStageVisuals();

int startSnowStage()
{
	// The shared weapon traces can still see boss state from the previous stage.
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	snow::start();
	return gameview::idleAnimation;
}

void resetSnowStage(Player& player, int checkpoint, int warp)
{
	snow::enemies::reset(checkpoint);
	snow::reset(player, checkpoint);
	if (warp >= 0)
		playerResetAt(&player, SNOW_WARP_TARGETS[warp].x, SNOW_WARP_TARGETS[warp].y);
}

void afterSnowReset(int checkpoint, int)
{
	snow::boss::reset();
	snow::afterReset(checkpoint);
}

void updateSnowEnemies(const Player* player, float dt, int checkpoint)
{
	snow::enemies::update(player, dt, checkpoint);
	snow::gimmicks::update(*player, checkpoint);
}

void updateSnowBoss(Player& player, int& checkpoint, const StageFrame& frame)
{
	snow::boss::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

void snowOverrideInput(PlayerInput& input, const Player& player)
{
	snow::boss::overrideInput(input, player);
	snow::enemies::rideCaptureInput(input, player);
}

void damageFromSnow(Player* player)
{
	if (snow::enemies::rideBoarded())
	{
		snow::enemies::rideDamage(*player);
		return;
	}
	if (snow::boss::locksControls())
		return;
	snow::boss::damagePlayer(*player);
	snow::gimmicks::damagePlayer(player);
	snow::enemies::damagePlayer(player);
}

void constrainSnowPlayer(Player& player)
{
	snow::constrainPlayer(player);
	snow::enemies::rideUpdate(player);
}

void updateSnowPrePlayer(Player& player, int, u32, const StageFrame& frame)
{
	snow::updatePrePlayer(player, STEP_TIME, frame.worldFrozen);
	snow::boss::updateDialogue();
	if (frame.freezePlayer)
	{
		vfxUpdateExplosions();
		advanceStageVisuals();
		snow::updateAmbient(player, STEP_TIME);
	}
}

bool freezeSwampPlayer()
{
	return swamp::freezePlayer();
}

void advanceStageVisuals()
{
	vfxUpdate(STEP_TIME);
	stageAdvanceTileAnimations();
}

int startDesertStage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	desert::start();
	return gameview::idleAnimation;
}

void resetDesertStage(Player& player, int checkpoint, int warp)
{
	desert::enemies::reset(checkpoint);
	desert::reset(player, checkpoint);
	upgradePodReset();
	if (warp >= 0)
		playerResetAt(&player, DESERT_WARP_TARGETS[warp].x, DESERT_WARP_TARGETS[warp].y);
	desert::resetWaterEffects(player);
	desert::gimmicks::reset(player, checkpoint);
	desert::boss::reset();
}

void updateDesertBoss(Player& player, int& checkpoint, const StageFrame& frame)
{
	desert::boss::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

void damageFromDesert(Player* player)
{
	if (desert::boss::locksControls())
		return;
	desert::gimmicks::damagePlayer(player);
	desert::enemies::damagePlayer(player);
	desert::boss::damagePlayer(*player);
}

void updateDesertPrePlayer(Player& player, int, u32, const StageFrame& frame)
{
	desert::updatePrePlayer(player, frame.worldFrozen);
	desert::gimmicks::update(player, frame.worldFrozen);
	desert::boss::updateDialogue();
	if (frame.freezePlayer)
	{
		vfxUpdateExplosions();
		advanceStageVisuals();
		desert::updateAmbient(player, STEP_TIME);
	}
}

int startTrainStage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	train::start();
	return gameview::idleAnimation;
}

void resetTrainStage(Player& player, int checkpoint, int warp)
{
	train::reset(player, checkpoint);
	upgradePodReset();
	if (warp >= 0)
		playerResetAt(&player, TRAIN_WARP_TARGETS[warp].x, TRAIN_WARP_TARGETS[warp].y);
	train::gimmicks::reset(player);
	train::enemies::reset(checkpoint);
	train::boss::reset();
}

void trainOverrideInput(PlayerInput& input, const Player& player)
{
	train::boss::overrideInput(input, player);
	if (train::boss::locksControls())
		input = {};
	train::enemies::overrideInput(input, player);
}

void updateTrainBoss(Player& player, int& checkpoint, const StageFrame& frame)
{
	train::boss::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

void damageFromTrain(Player* player)
{
	train::enemies::damagePlayer(player);
	train::boss::damagePlayer(*player);
}

void updateTrainPostPlayer(Player& player)
{
	train::enemies::postPlayer(player);
	train::updatePostPlayer(player);
}

void updateTrainPrePlayer(Player& player, int, u32, const StageFrame& frame)
{
	train::updatePrePlayer(player, frame.worldFrozen);
	train::gimmicks::update(player, frame.worldFrozen);
	train::boss::updateDialogue();
	if (frame.freezePlayer)
	{
		vfxUpdateExplosions();
		advanceStageVisuals();
		train::updateAmbient(player, STEP_TIME);
	}
}

int startAirStage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	air::start();
	return gameview::idleAnimation;
}

int startWaterStage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	waterstage::start();
	return gameview::idleAnimation;
}

constexpr int WATER_FINAL_CHECKPOINT = sizeof(waterCheckpoints) / sizeof(*waterCheckpoints);

int startSpaceStage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	space::start();
	return gameview::idleAnimation;
}

int startSigma1Stage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	sigma1::start();
	sigma1::bosses::start();
	return gameview::idleAnimation;
}

int startSigma2Stage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	sigma2::start();
	sigma2::bosses::start();
	return gameview::idleAnimation;
}

int startSigma3Stage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	sigma3::start();
	sigma3::bosses::start();
	return gameview::idleAnimation;
}

int startSigma4Stage()
{
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	sigma4::start();
	return gameview::idleAnimation;
}

void sigma1OverrideInput(PlayerInput& input, const Player& player)
{
	sigma1::enemies::overrideInput(input, player);
	sigma1::bosses::overrideInput(input, player);
}

void updateSigma1Bosses(Player& player, int& checkpoint, const StageFrame& frame)
{
	sigma1::bosses::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

bool freezeSigma1Player()
{
	return sigma1::freezePlayer() && !sigma1::bosses::locksControls();
}

void updateSigma2Bosses(Player& player, int& checkpoint, const StageFrame& frame)
{
	sigma2::bosses::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

bool freezeSigma2Player()
{
	return sigma2::freezePlayer() && !sigma2::bosses::locksControls();
}

void sigma3OverrideInput(PlayerInput& input, const Player& player)
{
	sigma3::overrideInput(input, player);
	sigma3::bosses::overrideInput(input, player);
}

bool sigma3LocksControls()
{
	return sigma3::locksControls() || sigma3::bosses::locksControls();
}

void updateSigma3Bosses(Player& player, int& checkpoint, const StageFrame& frame)
{
	sigma3::bosses::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

bool freezeSigma3Player()
{
	return sigma3::freezePlayer() && !sigma3::bosses::locksControls();
}

void updateSigma3PostPlayer(Player& player)
{
	sigma3::updateBridgeFlags();
	sigma3::bosses::postPlayer(player, STEP_TIME);
}

void spaceOverrideInput(PlayerInput& input, const Player& player)
{
	space::enemies::overrideInput(input, player);
	space::boss::overrideInput(input, player);
}

void updateSpaceBoss(Player& player, int& checkpoint, const StageFrame& frame)
{
	space::boss::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

bool freezeSpacePlayer()
{
	return space::freezePlayer() && !space::boss::locksControls();
}

void resetWaterStage(Player& player, int checkpoint, int warp)
{
	waterstage::reset(player, checkpoint, warp);
	upgradePodReset();
	const bool finalCheckpoint = checkpoint == WATER_FINAL_CHECKPOINT;
	water::enemies::reset(checkpoint);
	water::gimmicks::reset(player, finalCheckpoint);
	if (finalCheckpoint)
		water::gimmicks::freeShip();
	water::boss::reset();
}

void updateWaterPrePlayer(Player& player, int checkpoint, u32, const StageFrame& frame)
{
	waterstage::updateDoors(player, frame.worldFrozen);
	water::gimmicks::update(player, frame.worldFrozen, checkpoint == WATER_FINAL_CHECKPOINT);
}

void updateWaterEnemies(const Player* player, float dt, int checkpoint)
{
	water::gimmicks::updateShots(player, dt, checkpoint);
	water::enemies::update(player, dt, checkpoint);
}

void updateWaterBoss(Player& player, int& checkpoint, const StageFrame& frame)
{
	water::boss::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

bool freezeWaterPlayer()
{
	// The boss locks X and freezes the world while its own dialogue animation runs.
	return waterstage::freezePlayer() && !water::boss::locksControls();
}

void damageFromWater(Player* player)
{
	water::gimmicks::damagePlayer(player);
	water::enemies::damagePlayer(player);
	water::boss::damagePlayer(*player);
}

void updateWaterPostPlayer(Player&)
{
	water::boss::playRockImpact();
}

void resetAirStage(Player& player, int checkpoint, int warp)
{
	air::reset(player, checkpoint, warp);
	upgradePodReset();
	air::gimmicks::reset(player);
	air::enemies::reset(checkpoint, player);
	air::boss::reset();
}

void updateAirBoss(Player& player, int& checkpoint, const StageFrame& frame)
{
	air::boss::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

void damageFromAir(Player* player)
{
	air::gimmicks::damagePlayer(player);
	air::enemies::damagePlayer(player);
	air::boss::damagePlayer(*player);
}

void updateAirPostPlayer(Player& player)
{
	air::boss::pushPlayer(player, STEP_TIME);
	air::updatePostPlayer(player);
}

void updateAirPrePlayer(Player& player, int, u32, const StageFrame& frame)
{
	air::updatePrePlayer(player, frame.worldFrozen);
	air::gimmicks::update(player, frame.worldFrozen, frame.controlsLocked);
	air::boss::updateDialogue();
	if (frame.freezePlayer)
	{
		stageAdvanceTileAnimations();
		air::updateAmbient(player, STEP_TIME);
	}
}

void updateSwampPrePlayer(Player& player, int, u32, const StageFrame& frame)
{
	swamp::updatePrePlayer(player, STEP_TIME, frame.worldFrozen);
	swamp::boss::updateDialogue();
	if (frame.freezePlayer)
	{
		// Frozen player frames return before the stage's post-player update.
		vfxUpdateExplosions();
		advanceStageVisuals();
		swamp::updateAmbient(player, STEP_TIME);
	}
}

void updateSwampPostPlayer(Player& player)
{
	swamp::updatePostPlayer(player, STEP_TIME);
}

void updateSwampBoss(Player& player, int& checkpoint, const StageFrame& frame)
{
	swamp::boss::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
}

void damageFromSwamp(Player* player)
{
	if (swamp::boss::locksControls())
		return;
	swamp::boss::damagePlayer(*player);
	swamp::enemies::damagePlayer(player);
}

bool reachedIntroCheckpoint(const Player& player, int activeCheckpoint)
{
	switch (activeCheckpoint)
	{
		case 0:
			return introCameraZones[INTRO_HIGHWAY_ZONE].activation.contains(player.x, player.y);
		case 1: return player.x >= 4700.0f;
		case 2: return player.x >= 6675.0f && player.y >= -650.0f;
		case 3: return player.x >= 8120.0f;
		default: return false;
	}
}

bool reachedFireCheckpoint(const Player& player, int activeCheckpoint)
{
	switch (activeCheckpoint)
	{
		case 0: return player.x > -544.0f;
		case 1: return player.x <= -900.0f && player.y > 1700.0f;
		case 2: return player.x <= -2100.0f && player.y >= 800.0f;
		case 3: return player.x >= -975.0f && player.y >= 2395.0f;
		default: return false;
	}
}

bool introLocksControls()
{
	// Preserve the control locks checked by the loop across stage changes.
	return beeBladerLocksControls() || vileLocksControls() ||
	       fireBossLocksControls() || introBossLocksControls();
}

void updateIntroPrePlayer(Player& player, int, u32 down, const StageFrame& frame)
{
	propsUpdate(&player, !frame.controlsLocked && (down & KEY_UP),
	            !frame.controlsLocked && (down & KEY_DOWN), STEP_TIME);
	if (wakeReadyAge() == WAKE_BREAK_TICK)
		propsBreakIntroOpening(player);
}

void updateFirePrePlayer(Player& player, int activeCheckpoint, u32, const StageFrame& frame)
{
	feUpdate(&player, STEP_TIME, activeCheckpoint, frame.worldFrozen);
}

void constrainIntroPlayer(Player& player)
{
	propsConstrainDoors(player);
	propsCheckIntroGate(player);
}

void updateIntroBosses(Player& player, int& activeCheckpoint, const StageFrame&)
{
	if (wakeState == 0)
	{
		beeBladerUpdate(player, STEP_TIME);
		introBossUpdate(player, STEP_TIME, activeCheckpoint);
	}
	vileUpdate(player, STEP_TIME);
	vileLimitPlayer(player);
}

void updateFireBoss(Player& player, int& activeCheckpoint, const StageFrame&)
{
	fireBossUpdate(player, STEP_TIME, activeCheckpoint);
	fireBossLimitPlayer(player);
}

void unlockFireWeapon()
{
	// Keep the reward if the player leaves through the pause menu during the outro.
	if (bossDeathFinished())
		gameStateDefeatBoss(MAV_FIRE);
}

void damageFromIntroBosses(Player& player)
{
	beeBladerDamagePlayer(player);
	vileDamagePlayer(player);
	introBossDamagePlayer(player);
}

void damageFromFireEntities(Player* player)
{
	feDamagePlayer(player);
	fireBossDamagePlayer(*player);
}

bool introClear()
{
	return vileStageClear();
}

bool startFireReward()
{
	if (!weaponobtain::load())
		return false;
	weaponobtain::start();
	return true;
}

bool startSwampReward()
{
	if (!weaponobtain::load(WEAPON_SWAMP))
		return false;
	weaponobtain::start();
	return true;
}

bool startSnowReward()
{
	if (!weaponobtain::load(WEAPON_SNOW))
		return false;
	weaponobtain::start();
	return true;
}

bool startDesertReward()
{
	if (!weaponobtain::load(WEAPON_DESERT))
		return false;
	weaponobtain::start();
	return true;
}

void unlockTrainWeapon()
{
	if (bossDeathFinished() && train::boss::newWeaponObtain())
		gameStateDefeatBoss(MAV_TRAIN);
}

bool startTrainReward()
{
	if (!weaponobtain::load(WEAPON_TRAIN))
		return false;
	weaponobtain::start();
	return true;
}

void unlockAirWeapon()
{
	if (bossDeathFinished() && air::boss::newWeaponObtain())
		gameStateDefeatBoss(MAV_AIR);
}

bool startAirReward()
{
	if (!weaponobtain::load(WEAPON_AIR))
		return false;
	weaponobtain::start();
	return true;
}

void unlockWaterWeapon()
{
	if (bossDeathFinished() && water::boss::newWeaponObtain())
		gameStateDefeatBoss(MAV_WATER);
}

bool startWaterReward()
{
	if (!weaponobtain::load(WEAPON_WATER))
		return false;
	weaponobtain::start();
	return true;
}

void unlockSpaceWeapon()
{
	if (bossDeathFinished() && space::boss::newWeaponObtain())
		gameStateDefeatBoss(MAV_SPACE);
}

bool startSpaceReward()
{
	if (!weaponobtain::load(WEAPON_SPACE))
		return false;
	weaponobtain::start();
	return true;
}

const char* introOutroAnim()
{
	static const char* const animations[] = { nullptr, "kneelDown", "kneeling", "kneelUp", "teleportOut" };
	return animations[vileOutroPose()];
}

struct StageWater
{
	const water::Zone* zones;
	unsigned count;
	void (*updateEffects)(const Player&, const water::Contact& previous, const water::Contact& current);
};

constexpr water::Zone DESERT_WATER_ZONES[] = {
	// The solid floor bounds the pool. player.gd uses a fall divisor of 2.
	{ DESERT_WATER_EDGE, std::numeric_limits<float>::infinity(), 0.5f },
};
constexpr StageWater DESERT_WATER = {
	DESERT_WATER_ZONES, sizeof(DESERT_WATER_ZONES) / sizeof(*DESERT_WATER_ZONES), desert::updateWaterEffects,
};
constexpr StageWater WATER_STAGE_WATER = {
	waterZones, WATER_ZONE_COUNT, waterstage::updateWaterEffects,
};
constexpr StageWater SIGMA1_WATER = {
	sigma1WaterZones, SIGMA1_WATER_ZONE_COUNT, sigma1::updateWaterEffects,
};
constexpr StageWater SIGMA2_WATER = {
	sigma2WaterZones, SIGMA2_WATER_ZONE_COUNT, sigma2::updateWaterEffects,
};
constexpr StageWater SIGMA3_WATER = {
	sigma3WaterZones, SIGMA3_WATER_ZONE_COUNT, sigma3::updateWaterEffects,
};

struct StageHooks
{
	MenuEvent launchEvent;
	const WarpTarget* warps;
	int warpCount;
	const WorldRect* killRects;
	int killRectCount;
	bool (*instantDeath)(float, float, float, float);

	int (*start)();
	void (*reset)(Player&, int checkpoint, int warp);
	void (*afterReset)(int checkpoint, int warp);
	bool (*reachedCheckpoint)(const Player&, int checkpoint);

	void (*overrideInput)(PlayerInput&, const Player&);
	bool (*locksControls)();
	bool (*doorActive)(int* direction, bool* walking);
	void (*updatePrePlayer)(Player&, int checkpoint, u32 down, const StageFrame&);
	void (*constrainPlayer)(Player&);

	void (*updateBosses)(Player&, int& checkpoint, const StageFrame&);
	void (*afterBossDeath)();
	void (*updateEnemies)(const Player*, float dt, int checkpoint);
	bool enemiesUpdatedByStageLogic;
	void (*damagePlayer)(Player*);
	void (*damagePlayerRegardlessOfControlLock)(Player&);
	void (*updateAmbient)(const Player&, float dt, bool duringRespawn);

	bool (*outroFinished)();
	bool (*startReward)();
	const char* (*outroAnim)();
	bool (*freezePlayer)();
	void (*updatePostPlayer)(Player&);
	bool (*freezeWorld)();
	const StageWater* water;
	bool (*warningActive)();
};

template<void (*Update)(const Player&, float)>
void updateAmbient(const Player& player, float dt, bool)
{
	Update(player, dt);
}

const StageHooks STAGES[] = {
	{ // STAGE_INTRO
		MENU_EVENT_LAUNCH_INTRO, WARP_TARGETS, INTRO_WARP_COUNT,
		introKillRects, (int)(sizeof(introKillRects) / sizeof(introKillRects[0])), nullptr,
		startIntroStage, resetIntroStage, afterIntroReset, reachedIntroCheckpoint,
		vileOverrideInput, introLocksControls, propsDoorActive, updateIntroPrePlayer, constrainIntroPlayer,
		updateIntroBosses, nullptr, [](const Player* p, float dt, int) { enemiesUpdate(p, dt); }, false,
		enemiesDamagePlayer, damageFromIntroBosses, updateAmbient<propsUpdateAmbient>,
		introClear, nullptr, introOutroAnim, nullptr, nullptr, nullptr, nullptr, nullptr,
	},
	{ // STAGE_FIRE
		MENU_EVENT_LAUNCH_FIRE, FIRE_WARP_TARGETS, FIRE_WARP_COUNT,
		fireKillRects, (int)(sizeof(fireKillRects) / sizeof(fireKillRects[0])), feInstantDeath,
		startFireStage, resetFireStage, afterFireReset, reachedFireCheckpoint,
		fireBossOverrideInput, fireBossLocksControls, feDoorActive, updateFirePrePlayer, feConstrainDoors,
		updateFireBoss, unlockFireWeapon,
		[](const Player* p, float dt, int checkpoint) { feEnemiesUpdate(*p, dt, checkpoint, p->x, p->y); },
		true, damageFromFireEntities, nullptr,
		[](const Player&, float, bool) { ++gameview::fireBgTicks; },
		nullptr, startFireReward, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
	},
	{ // STAGE_SWAMP
		MENU_EVENT_LAUNCH_SWAMP, SWAMP_WARP_TARGETS, SWAMP_WARP_COUNT,
		swampKillRects, (int)(sizeof(swampKillRects) / sizeof(swampKillRects[0])), nullptr,
		startSwampStage, resetSwampStage, afterSwampReset, swamp::reachedCheckpoint,
		swamp::boss::overrideInput, swamp::boss::locksControls, swamp::doorActive, updateSwampPrePlayer,
		swamp::constrainPlayer, updateSwampBoss, nullptr, swamp::enemies::update, false, damageFromSwamp, nullptr,
		updateAmbient<swamp::updateAmbient>,
		nullptr, startSwampReward, nullptr, freezeSwampPlayer, updateSwampPostPlayer, swamp::boss::freezesWorld, nullptr, swamp::boss::warningActive,
	},
	{ // STAGE_SNOW
		MENU_EVENT_LAUNCH_SNOW, SNOW_WARP_TARGETS, SNOW_WARP_COUNT,
		snowKillRects, (int)(sizeof(snowKillRects) / sizeof(snowKillRects[0])), nullptr,
		startSnowStage, resetSnowStage, afterSnowReset, snow::reachedCheckpoint,
		snowOverrideInput, snow::boss::locksControls, snow::doorActive, updateSnowPrePlayer, constrainSnowPlayer,
		updateSnowBoss, nullptr, updateSnowEnemies, false, damageFromSnow, nullptr, updateAmbient<snow::updateAmbient>,
		nullptr, startSnowReward, nullptr, snow::freezePlayer, nullptr, snow::boss::freezesWorld, nullptr, snow::boss::warningActive,
	},
	{ // STAGE_DESERT
		MENU_EVENT_LAUNCH_DESERT, DESERT_WARP_TARGETS, DESERT_WARP_COUNT,
		desertKillRects, (int)(sizeof(desertKillRects) / sizeof(desertKillRects[0])), nullptr,
		startDesertStage, resetDesertStage, [](int checkpoint, int) { desert::afterReset(checkpoint); },
		desert::reachedCheckpoint, desert::boss::overrideInput, desert::boss::locksControls, desert::doorActive, updateDesertPrePlayer,
		desert::constrainPlayer, updateDesertBoss, nullptr, desert::enemies::update, false, damageFromDesert, nullptr,
		updateAmbient<desert::updateAmbient>,
		nullptr, startDesertReward, nullptr, desert::freezePlayer, nullptr, desert::boss::freezesWorld, &DESERT_WATER, desert::boss::warningActive,
	},
	{ // STAGE_TRAIN
		MENU_EVENT_LAUNCH_TRAIN, TRAIN_WARP_TARGETS, TRAIN_WARP_COUNT,
		trainKillRects, (int)(sizeof(trainKillRects) / sizeof(trainKillRects[0])), nullptr,
		startTrainStage, resetTrainStage, [](int checkpoint, int) { train::afterReset(checkpoint); },
		train::reachedCheckpoint, trainOverrideInput, train::boss::locksControls, train::doorActive, updateTrainPrePlayer,
		train::constrainPlayer, updateTrainBoss, unlockTrainWeapon, train::enemies::update, false, damageFromTrain, nullptr,
		updateAmbient<train::updateAmbient>,
		nullptr, startTrainReward, nullptr, train::freezePlayer, updateTrainPostPlayer, train::boss::freezesWorld, nullptr, train::boss::warningActive,
	},
	{ // STAGE_AIR
		MENU_EVENT_LAUNCH_AIR, AIR_WARP_TARGETS, AIR_WARP_COUNT,
		airKillRects, (int)(sizeof(airKillRects) / sizeof(*airKillRects)), nullptr,
		startAirStage, resetAirStage, [](int checkpoint, int) { air::afterReset(checkpoint); },
		air::reachedCheckpoint, air::boss::overrideInput, air::boss::locksControls, air::doorActive, updateAirPrePlayer,
		air::constrainPlayer, updateAirBoss, unlockAirWeapon, air::enemies::update, false, damageFromAir, nullptr,
		updateAmbient<air::updateAmbient>,
		nullptr, startAirReward, nullptr, air::freezePlayer, updateAirPostPlayer, air::boss::freezesWorld, nullptr, air::boss::warningActive,
	},
	{ // STAGE_WATER
		MENU_EVENT_LAUNCH_WATER, WATER_WARP_TARGETS, WATER_WARP_COUNT,
		waterKillRects, sizeof(waterKillRects) / sizeof(*waterKillRects), nullptr,
		startWaterStage, resetWaterStage, waterstage::afterReset, waterstage::reachedCheckpoint,
		water::boss::overrideInput, water::boss::locksControls, waterstage::doorActive, updateWaterPrePlayer,
		waterstage::constrainPlayer,
		updateWaterBoss, unlockWaterWeapon, updateWaterEnemies, false, damageFromWater, nullptr, waterstage::updateAmbient,
		nullptr, startWaterReward, nullptr, freezeWaterPlayer, updateWaterPostPlayer,
		water::boss::freezesWorld, &WATER_STAGE_WATER, water::boss::warningActive,
	},
	{ // STAGE_SPACE
		MENU_EVENT_LAUNCH_SPACE, SPACE_WARP_TARGETS, SPACE_WARP_COUNT,
		spaceKillRects, sizeof(spaceKillRects) / sizeof(*spaceKillRects), nullptr,
		startSpaceStage,
		[](Player& player, int checkpoint, int warp) {
			space::reset(player, checkpoint, warp);
			upgradePodReset();
			space::gimmicks::reset(player);
			space::enemies::reset(checkpoint);
			space::boss::reset();
		},
		space::afterReset, space::reachedCheckpoint,
		spaceOverrideInput, space::boss::locksControls, space::doorActive,
		[](Player& player, int, u32, const StageFrame& frame) {
			space::updateDoors(player, frame.worldFrozen);
			space::gimmicks::update(player, frame.worldFrozen, frame.controlsLocked);
		},
		space::constrainPlayer,
		updateSpaceBoss, unlockSpaceWeapon, space::enemies::update, false,
		[](Player* player) {
			if (space::enemies::rideBoarded())
			{
				space::enemies::damagePlayer(player);
				return;
			}
			space::gimmicks::damagePlayer(player);
			space::enemies::damagePlayer(player);
			space::boss::damagePlayer(*player);
		},
		nullptr, space::updateAmbient,
		nullptr, startSpaceReward, nullptr, freezeSpacePlayer, space::enemies::postPlayer,
		space::boss::freezesWorld, nullptr, space::boss::warningActive,
	},
	{ // STAGE_SIGMA1
		MENU_EVENT_LAUNCH_SIGMA1, SIGMA1_WARP_TARGETS, SIGMA1_WARP_COUNT,
		sigma1KillRects, sizeof(sigma1KillRects) / sizeof(*sigma1KillRects), nullptr,
		startSigma1Stage,
		[](Player& player, int checkpoint, int warp) {
			sigma1::reset(player, checkpoint, warp);
			upgradePodReset();
			sigma1::gimmicks::reset(player, checkpoint);
			sigma1::enemies::reset(checkpoint);
			sigma1::bosses::reset(checkpoint);
		},
		sigma1::afterReset, sigma1::reachedCheckpoint,
		sigma1OverrideInput, sigma1::bosses::locksControls, sigma1::doorActive,
		[](Player& player, int checkpoint, u32, const StageFrame& frame) {
			sigma1::updateDoors(player, frame.worldFrozen);
			sigma1::gimmicks::update(player, frame.worldFrozen, checkpoint);
		},
		sigma1::constrainPlayer,
		updateSigma1Bosses, nullptr, sigma1::enemies::update, false,
		[](Player* player) {
			if (sigma1::enemies::rideBoarded())
			{
				sigma1::enemies::damagePlayer(player);
				return;
			}
			sigma1::damagePlayer(player);
			sigma1::gimmicks::damagePlayer(player);
			sigma1::enemies::damagePlayer(player);
			sigma1::bosses::damagePlayer(*player);
		},
		nullptr, sigma1::updateAmbient,
		nullptr, nullptr, nullptr, freezeSigma1Player, sigma1::enemies::postPlayer,
		sigma1::bosses::freezesWorld, &SIGMA1_WATER, sigma1::bosses::warningActive,
	},
	{ // STAGE_SIGMA2
		MENU_EVENT_LAUNCH_SIGMA2, SIGMA2_WARP_TARGETS, SIGMA2_WARP_COUNT,
		sigma2KillRects, sizeof(sigma2KillRects) / sizeof(*sigma2KillRects), nullptr,
		startSigma2Stage,
		[](Player& player, int checkpoint, int warp) {
			sigma2::reset(player, checkpoint, warp);
			sigma2::gimmicks::reset(player);
			sigma2::enemies::reset(checkpoint);
			sigma2::bosses::reset(checkpoint);
		},
		sigma2::afterReset, sigma2::reachedCheckpoint,
		sigma2::bosses::overrideInput, sigma2::bosses::locksControls, sigma2::doorActive,
		[](Player& player, int checkpoint, u32, const StageFrame& frame) {
			sigma2::updateDoors(player, frame.worldFrozen, checkpoint);
			sigma2::gimmicks::update(player, frame.worldFrozen, frame.controlsLocked);
		},
		sigma2::constrainPlayer,
		updateSigma2Bosses, nullptr, sigma2::enemies::update, false,
		[](Player* player) {
			sigma2::damagePlayer(player);
			sigma2::gimmicks::damagePlayer(player);
			sigma2::enemies::damagePlayer(player);
			sigma2::bosses::damagePlayer(*player);
		},
		nullptr, sigma2::updateAmbient,
		nullptr, nullptr, nullptr, freezeSigma2Player, nullptr, sigma2::bosses::freezesWorld, &SIGMA2_WATER, sigma2::bosses::warningActive,
	},
	{ // STAGE_SIGMA3
		MENU_EVENT_LAUNCH_SIGMA3, SIGMA3_WARP_TARGETS, SIGMA3_WARP_COUNT,
		sigma3KillRects, sizeof(sigma3KillRects) / sizeof(*sigma3KillRects), sigma3::instantDeath,
		startSigma3Stage,
		[](Player& player, int checkpoint, int warp) {
			sigma3::reset(player, checkpoint, warp);
			sigma3::gimmicks::reset(player);
			sigma3::enemies::reset(checkpoint);
			sigma3::bosses::reset(checkpoint);
		},
		sigma3::afterReset, sigma3::reachedCheckpoint,
		sigma3OverrideInput, sigma3LocksControls, sigma3::doorActive,
		[](Player& player, int checkpoint, u32, const StageFrame& frame) {
			sigma3::updateDoors(player, frame.worldFrozen, checkpoint);
			sigma3::gimmicks::update(player, frame.worldFrozen);
		},
		sigma3::constrainPlayer,
		updateSigma3Bosses, nullptr, sigma3::enemies::update, false,
		[](Player* player) {
			sigma3::damagePlayer(player);
			sigma3::gimmicks::damagePlayer(player);
			sigma3::enemies::damagePlayer(player);
			sigma3::bosses::damagePlayer(*player);
		},
		nullptr, sigma3::updateAmbient,
		nullptr, nullptr, nullptr, freezeSigma3Player, updateSigma3PostPlayer, sigma3::bosses::freezesWorld, &SIGMA3_WATER, sigma3::bosses::warningActive,
	},
	{ // STAGE_SIGMA4
		MENU_EVENT_LAUNCH_SIGMA4, SIGMA4_WARP_TARGETS, SIGMA4_WARP_COUNT,
		sigma4KillRects, sizeof(sigma4KillRects) / sizeof(*sigma4KillRects), nullptr,
		startSigma4Stage, sigma4::reset,
		[](int checkpoint, int warp) {
			sigma4::afterReset(checkpoint, warp);
			sigma4::bosses::reset(checkpoint);
		},
		sigma4::reachedCheckpoint,
		sigma4::bosses::overrideInput, sigma4::bosses::locksControls, sigma4::doorActive,
		[](Player& player, int, u32, const StageFrame& frame) { sigma4::updateDoor(player, frame.worldFrozen); },
		sigma4::constrainPlayer,
		[](Player& player, int& checkpoint, const StageFrame& frame) {
			sigma4::bosses::update(player, checkpoint, STEP_TIME, frame.worldFrozen);
		},
		nullptr, nullptr, true, sigma4::bosses::damagePlayer, nullptr, updateAmbient<sigma4::updateAmbient>,
		nullptr, nullptr, nullptr, nullptr, nullptr, bossDeathHitstop, nullptr, nullptr,
	},
};
static_assert(sizeof(STAGES) / sizeof(STAGES[0]) == STAGE_COUNT, "register hooks for each stage");

const StageHooks& currentStage()
{
	return STAGES[stageManagerCurrent()];
}

void resetSharedSystems(const Player& player)
{
	characterSwap::reset(player.maxHp);
	bossDeathReset();
	weaponsReset();
	if (gameStateIsZeroActive())
		weaponsZero::reset();
	vfxReset();
	pickupsReset();
	cameraReset(player.x, player.y);
	dialogReset();
	wakeState = 0;
	wakeDark = 0.0f;
	s_door = {};
}

} // namespace

void initStageFlow()
{
	setIntroCamera();
}

StageId stageForMenuEvent(MenuEvent event)
{
	for (int i = 0; i < STAGE_COUNT; ++i)
		if (STAGES[i].launchEvent == event)
			return static_cast<StageId>(i);
	return STAGE_NONE;
}

int warpBase()
{
	int base = 0;
	for (int i = 0; i < stageManagerCurrent(); ++i)
		base += STAGES[i].warpCount;
	return base;
}

int warpCountNow()
{
	return currentStage().warpCount;
}

const WarpTarget& warpTarget(int i)
{
	return currentStage().warps[i];
}

const WarpTarget& warpTargetByGlobalIndex(int i)
{
	for (const StageHooks& stage : STAGES)
	{
		if (i < stage.warpCount)
			return stage.warps[i];
		i -= stage.warpCount;
	}
	return WARP_TARGETS[0];
}

static uint32_t s_savedUpgrades;

bool startStage(StageId id, int& animIndex)
{
	if (!stageManagerLoad(id))
		return false;
	gameStateBeginStage();
	s_savedUpgrades = gameState.upgradesUnlocked;
	animIndex = currentStage().start();
	return true;
}

void resetStage(Player& player, int activeCheckpoint, int warp)
{
	gameStateRestartStage();
	// TransitionScreen selects the Buster even on a checkpoint reload. LevelBase
	// refills ammunition at checkpoint zero, or at any checkpoint on Easy.
	gameStateResetStageWeapon();
	if (activeCheckpoint == 0 || gameStateDifficulty() == GameDifficulty::Easy)
		gameStateRefillWeaponAmmo();
	const StageHooks& stage = currentStage();
	stageResetTileAnimations();
	stage.reset(player, activeCheckpoint, warp);
	if (stage.water)
		water::reset(stage.water->zones, stage.water->count, player);
	resetSharedSystems(player);
	stage.afterReset(activeCheckpoint, warp);
}

bool stageEntryWaiting()
{
	const StageHooks& stage = currentStage();
	return wakeState == 1 || wakeState == 2 || dialogActive() ||
	       (stage.freezePlayer && stage.freezePlayer());
}

StageFrame prepareStagePlayer(PlayerInput& input, Player& player, int playerFrame, bool entering)
{
	const StageHooks& stage = currentStage();
	const bool shotHeld = input.shotHeld;
	if (stage.overrideInput)
		stage.overrideInput(input, player);

	s_door.direction = 0;
	s_door.walking = false;
	const bool active = player.hp > 0 && stage.doorActive(&s_door.direction, &s_door.walking);
	if (active && !s_door.wasActive)
		s_door.running = player.state == PLAYER_RUN;
	s_door.wasActive = active;
	// player.gd _on_door_opened: X freezes while the door opens, then walks through at 20 px/s.
	s_door.frozen = active;

	const bool freezePlayer = stage.freezePlayer && stage.freezePlayer();
	const bool controlsLocked = entering || (stage.locksControls && stage.locksControls()) ||
	                            s_door.frozen || wakeState != 0 || freezePlayer || dialogActive();
	if (wakeState)
		input = {};
	const bool worldFrozen = wakeState == 1 || wakeState == 2 || dialogActive() || freezePlayer ||
	                         (stage.freezeWorld && stage.freezeWorld());
	if (gameStateIsZeroActive() && (controlsLocked || worldFrozen))
	{
		if (entering || wakeState || bossDeathActive())
			weaponsZero::cancel();
		else
			weaponsZero::cancelSaber();
	}
	const bool podCanTrigger = !gameStateIsZeroActive() && !characterSwap::active() && !controlsLocked && !worldFrozen &&
	                           !active && player.hp > 0 && !player.hurtTimer;
	const bool podCutscene = upgradePodUpdate(player, podCanTrigger, playerFrame);
	if (!podCutscene && s_savedUpgrades != gameState.upgradesUnlocked)
	{
		s_savedUpgrades = gameState.upgradesUnlocked;
		gameStateSave();
	}
	bool liftLock = false;
	if (stageManagerCurrent() == STAGE_SPACE)
	{
		if (!controlsLocked && !worldFrozen && !podCutscene && !characterSwap::active())
			space::gimmicks::readElevatorInput(player, input);
		liftLock = space::gimmicks::locksControls();
	}
	if (podCutscene)
		cameraUpdate(player.x, player.y, STEP_TIME);
	if (stage.water)
		water::beginFrame(player, worldFrozen || podCutscene);
	return { controlsLocked || podCutscene || liftLock, worldFrozen || podCutscene, podCutscene, freezePlayer, shotHeld };
}

bool updateStageCharacterSwap(Player& player, int playerFrame, bool requested,
                              const StageFrame& frame, bool moving)
{
	if (!stageManagerZeroAssetsLoaded())
		return false;
	const auto stage = stageManagerCurrent();
	const bool boarded = stage == STAGE_SPACE ? space::enemies::rideBoarded()
	                   : (stage == STAGE_SNOW || stage == STAGE_TRAIN || stage == STAGE_SIGMA1) &&
	                     snow::enemies::rideBoarded();
	const bool locked = frame.controlsLocked || frame.worldFrozen || frame.freezePlayer ||
	                    bossDeathActive() || boarded || moving;
	return characterSwap::update(player, playerFrame, requested, locked);
}

void updateStagePrePlayer(Player& player, int activeCheckpoint, u32 down, const StageFrame& frame)
{
	if (wakeState == 0 || wakeState == 3)
		currentStage().updatePrePlayer(player, activeCheckpoint, down, frame);
}

void constrainStagePlayer(Player& player)
{
	if (s_door.frozen && s_door.walking)
	{
		if (stageManagerCurrent() == STAGE_DESERT)
			desert::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else if (stageManagerCurrent() == STAGE_TRAIN)
			train::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else if (stageManagerCurrent() == STAGE_AIR)
			air::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else if (stageManagerCurrent() == STAGE_WATER)
			waterstage::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else if (stageManagerCurrent() == STAGE_SPACE)
			space::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else if (stageManagerCurrent() == STAGE_SIGMA1)
			sigma1::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else if (stageManagerCurrent() == STAGE_SIGMA2)
			sigma2::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else if (stageManagerCurrent() == STAGE_SIGMA3)
			sigma3::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else if (stageManagerCurrent() == STAGE_SIGMA4)
			sigma4::walkThroughDoor(player, s_door.direction, STEP_TIME);
		else
			player.x += s_door.direction * 20.0f * STEP_TIME;
	}
	currentStage().constrainPlayer(player);
}

bool stageDoorFreezesAnimation()
{
	return s_door.frozen && !(s_door.walking && s_door.running);
}

float stageDoorAnimationScale()
{
	// player_sprite speed_scale 0.22 while X runs through the door.
	return s_door.frozen && s_door.walking && s_door.running ? 0.22f : 1.0f;
}

bool inInstantDeathArea(const Player& player)
{
	// Train checks the armor's capsule after moving it, before placing its pilot.
	if (stageManagerCurrent() == STAGE_TRAIN && train::enemies::rideHidesPlayer(player))
		return false;
	const StageHooks& stage = currentStage();
	const float left = player.x - PLAYER_HITBOX_WIDTH * 0.5f;
	const float right = player.x + PLAYER_HITBOX_WIDTH * 0.5f;
	const float top = player.y - playerBodyHeight(player);
	if (stage.instantDeath && stage.instantDeath(left, right, top, player.y))
		return true;
	for (int i = 0; i < stage.killRectCount; ++i)
	{
		const WorldRect& rect = stage.killRects[i];
		if (left < rect.right && right > rect.left && top < rect.bottom && player.y > rect.top)
			return true;
	}
	return false;
}

void updateStagePresentation(const Player& player, bool duringRespawn)
{
	if (duringRespawn)
		vfxUpdateExplosions();
	advanceStageVisuals();
	const StageHooks& stage = currentStage();
	if (stage.updateAmbient)
		stage.updateAmbient(player, STEP_TIME, duringRespawn);
}

void updateIntroWakeWorld(Player& player)
{
	// Godot starts the opening spawns after dialogue and runs the effects during READY.
	enemiesUpdate(&player, STEP_TIME);
	cameraUpdate(player.x, player.y, STEP_TIME);
	updateStagePresentation(player, true);
}

void updateStageAfterPlayerDeath(Player& player, int checkpoint)
{
	const StageHooks& stage = currentStage();
	// The scene resumes after the death pose. Tick the current encounter without
	// running the living player's controls, damage checks or checkpoint triggers.
	if (stage.updateBosses)
		stage.updateBosses(player, checkpoint, {});
	if (stage.updateEnemies)
		stage.updateEnemies(&player, STEP_TIME, checkpoint);
	else
		enemySystemUpdate(player, STEP_TIME); // Some encounters own the regular enemy pool.
	// Godot unpauses the scene after X's death pose. Existing shots resume
	// their movement, collisions and lifetime until the scene is reloaded.
	weaponsAdvanceShots(&player, STEP_TIME);
}

static void updateStageWater(const StageWater& state, Player& player)
{
	const water::Contact previous = water::contact();
	water::update(player);
	if (state.updateEffects)
		state.updateEffects(player, previous, water::contact());
}

void updateStageRespawn(Player& player)
{
	collectiblesUpdate(nullptr);
	const StageWater* waterState = currentStage().water;
	if (waterState)
		water::beginFrame(player, false);
	const PlayerInput input = {};
	playerUpdate(&player, &input, STEP_TIME, true);
	if (waterState)
		updateStageWater(*waterState, player);
	cameraUpdate(player.x, player.y, STEP_TIME);
}

void updateStagePostPlayer(Player& player, PlayerInput& input, int& activeCheckpoint, const StageFrame& frame)
{
	const StageHooks& stage = currentStage();
	const StageId stageId = stageManagerCurrent();
	const bool warningAtStart = stage.warningActive && stage.warningActive();
	if (player.hp > 0 && stage.reachedCheckpoint(player, activeCheckpoint))
		++activeCheckpoint;
	const int hpBefore = player.hp;
	if (stage.updateBosses)
		stage.updateBosses(player, activeCheckpoint, frame);
	bossDeathUpdate(STEP_TIME, player.x, player.y);
	if (stage.afterBossDeath)
		stage.afterBossDeath();
	cameraUpdate(player.x, player.y, STEP_TIME);
	const bool worldFrozen = frame.worldFrozen || dialogActive() || (stage.freezeWorld && stage.freezeWorld());
	const bool zero = gameStateIsZeroActive();
	if (!worldFrozen)
	{
		if (stage.updateEnemies && !stage.enemiesUpdatedByStageLogic)
			stage.updateEnemies(&player, STEP_TIME, activeCheckpoint);
		vfxUpdateExplosions();
		const bool sceneLocked = frame.controlsLocked || input.scripted ||
		                         (stage.locksControls && stage.locksControls());
		const bool attackLocked = !zero && (player.punchTicks || player.punchRecovery ||
		                          player.kickActive || player.kickRecovery || player.hadoukenTicks > 0);
		WeaponControls controls = WeaponControls::Active;
		if (attackLocked || (sceneLocked && (wakeState || bossDeathActive())))
			controls = WeaponControls::Disabled;
		else if (sceneLocked)
			controls = WeaponControls::SceneLocked;
		PlayerInput firingInput = input;
		if (controls == WeaponControls::SceneLocked)
			firingInput.shotHeld = frame.shotHeld;
		if (zero)
			weaponsZero::update(player, firingInput, STEP_TIME, controls);
		else
			weaponsUpdate(&player, &firingInput, STEP_TIME, controls);
		if (stage.damagePlayer && !frame.controlsLocked)
			stage.damagePlayer(&player);
		if (stage.damagePlayerRegardlessOfControlLock)
			stage.damagePlayerRegardlessOfControlLock(player);
		gameStateRecordDamage(hpBefore, player.hp);
		pickupsUpdate(&player, STEP_TIME);
		const int hpAfterPickups = player.hp;
		if (stage.water)
			updateStageWater(*stage.water, player);
		if (stage.updatePostPlayer)
			stage.updatePostPlayer(player);
		gameStateRecordDamage(hpAfterPickups, player.hp);
		collectiblesUpdate(&player);
		achievementsCheckExploration(stageId, player);
	}
	else if (!dialogActive() && stage.warningActive && (warningAtStart || stage.warningActive()))
	{
		// The warning locks X's input in Godot, but existing shots still run their physics.
		weaponsAdvanceShots(&player, STEP_TIME);
	}
	if (worldFrozen)
	{
		if (!wakeState && !bossDeathActive())
			weaponsAdvanceSceneCharge(player, frame.shotHeld);
		gameStateRecordDamage(hpBefore, player.hp);
	}
	if (wakeState == 0 || wakeState == 3)
	{
		if (worldFrozen && stageId == STAGE_SWAMP)
			vfxUpdateExplosions();
		updateStagePresentation(player);
	}
}

StageFinish finishStage()
{
	const StageId id = stageManagerCurrent();
	if (id == STAGE_SIGMA4)
		return sigma4::bosses::finalBossReady() ? StageFinish::Ending : StageFinish::None;
	const StageHooks& stage = currentStage();
	if (stage.outroFinished && stage.outroFinished())
		return StageFinish::Results;
	if (!bossDeathStageClear())
		return StageFinish::None;
	if (gameStateWasMaverickStageCleared(id))
		return StageFinish::StageSelect;
	if (stage.startReward)
	{
		const auto stats = gameStateStageStats();
		if (stats.damage == 0 && stats.retries == 0)
			achievementsUnlock(AchievementId::Untouchable);
	}
	if (!gameStateIsZeroActive() && stage.startReward)
	{
		C3D_FrameSync();
		stageManagerUnload();
		if (stage.startReward())
			return StageFinish::WeaponObtain;
	}
	return StageFinish::Results;
}

const char* stagePlayerAnim(const Player& player)
{
	if (player.state == PLAYER_DEAD)
		return playerAnimationName(&player);
	if (const char* podAnim = upgradePodPlayerAnim())
		return podAnim;
	if (wakeState)
		return wakeState == 3 ? "kneelUp" : "kneeling";
	if (s_door.frozen && s_door.running)
		return "run";
	if (const char* victory = bossDeathPlayerAnim())
		return victory;
	if (const char* swap = characterSwap::animation())
		return swap;
	if (auto outroAnim = currentStage().outroAnim)
		if (const char* outro = outroAnim())
			return outro;
	return playerAnimationName(&player);
}

} // namespace gameflow
