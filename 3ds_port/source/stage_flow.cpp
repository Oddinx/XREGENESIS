/* Stage flow: warps, checkpoints, the intro wake-up and the stage reset. */
#include <array>
#include <limits>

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
#include "sigma1_enemies.h"
#include "sigma1_gimmicks.h"
#include "sigma1_stage.h"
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
#include "collectibles.h"
#include "desert_progression.h"
#include "desert_stage.h"
#include "train_progression.h"
#include "train_enemies.h"
#include "train_gimmicks.h"
#include "train_stage.h"
#include "dialog.h"
#include "enemies.h"
#include "fire_entities.h"
#include "fire_progression.h"
#include "game_view.h"
#include "intro_progression.h"
#include "pickups.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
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

namespace gameflow {

int wakeState; // 0 none, 1 dark delay, 2 dialogue, 3 standing up.
float wakeDark;

namespace {

bool s_swampFirstEntry;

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
	{ DLG_ZERO, "X... wake up..." },
	{ DLG_X_CLOSED, "Where am I? What happened?" },
	{ DLG_ZERO, "There isn't time to explain. Maverick forces are closing in. You have to move." },
	{ DLG_X_CLOSED, "I don't understand. I remember fighting... and then everything went dark." },
	{ DLG_ZERO, "It's been a very long time. I'll guide you as best I can, but for now... they're coming. Go!" },
};
static constexpr int WAKE_DELAY_TICKS = 120;     /* startIntroDialogTimer, 2.0 s */
static constexpr int WAKE_STAND_TICKS = 36;
static constexpr float WAKE_DARK = 0.94f;
static constexpr float WAKE_FADE_PER_TICK = WAKE_DARK / (60.0f * 16.0f);
int s_wakeTicks;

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
	wakeDark = WAKE_DARK;
	audioSetBgm(3);
}

} // namespace

void wakeUpdate()
{
	if (!wakeState)
	{
		/* Finish any fade left over when the wake-up sequence ended early. */
		if (wakeDark > 0.0f)
		{
			wakeDark -= WAKE_FADE_PER_TICK * 4.0f;
			if (wakeDark < 0.0f)
				wakeDark = 0.0f;
		}
		return;
	}
	++s_wakeTicks;
	if (wakeState == 1 && s_wakeTicks >= WAKE_DELAY_TICKS)
	{
		wakeState = 2;
		dialogStart(WAKE_LINES, (int)(sizeof(WAKE_LINES) / sizeof(WAKE_LINES[0])));
	}
	else if (wakeState == 2)
	{
		wakeDark -= WAKE_FADE_PER_TICK * (dialogFinished() ? 4.0f : 1.0f);
		if (wakeDark < 0.0f)
			wakeDark = 0.0f;
		if (dialogFinished())
		{
			wakeState = 3;
			s_wakeTicks = 0;
			audioSetBgm(0);
		}
	}
	if (wakeState == 3)
	{
		wakeDark -= WAKE_FADE_PER_TICK * 4.0f;
		if (wakeDark < 0.0f)
			wakeDark = 0.0f;
		if (s_wakeTicks >= WAKE_STAND_TICKS)
			wakeState = 0;
	}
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
	gameview::setupFireBackground();
	/* Put every Intro-only system into an inert state. */
	propsReset(false, false);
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
	propsReset(startInIntroRoom, pastBeeBlader);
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
	feReset();
	fireBossReset();
	upgradePodReset();
}

void afterIntroReset(int activeCheckpoint, int warp)
{
	if (activeCheckpoint == 0 && warp <= 0)
		wakeStart();
}

void afterFireReset(int, int)
{
	gameview::fireBgTicks = 0;
	audioSetBgm(6);
}

int startSwampStage()
{
	// The shared weapon traces can still see boss state from the previous stage.
	beeBladerReset(true);
	vileReset();
	introBossReset(true);
	fireBossReset();
	swamp::start();
	s_swampFirstEntry = true;
	return gameview::idleAnimation;
}

void resetSwampStage(Player& player, int checkpoint, int warp)
{
	swamp::reset(player, checkpoint);
	upgradePodReset();
	if (warp >= 0)
		playerResetAt(&player, SWAMP_WARP_TARGETS[warp].x, SWAMP_WARP_TARGETS[warp].y);
}

void afterSwampReset(int checkpoint, int warp)
{
	swamp::boss::reset();
	swamp::afterReset(checkpoint);
	if (s_swampFirstEntry && checkpoint == 0 && warp < 0 && !gameStateBossDefeated(MAV_SWAMP))
		swamp::boss::startTitle();
	s_swampFirstEntry = false;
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

void updateSnowBoss(Player& player, int checkpoint, const StageFrame& frame)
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
	return swamp::boss::titleActive() || swamp::freezePlayer();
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

void updateDesertBoss(Player& player, int checkpoint, const StageFrame& frame)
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

void updateTrainBoss(Player& player, int checkpoint, const StageFrame& frame)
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
	return gameview::idleAnimation;
}

void spaceOverrideInput(PlayerInput& input, const Player& player)
{
	space::enemies::overrideInput(input, player);
	space::boss::overrideInput(input, player);
}

void updateSpaceBoss(Player& player, int checkpoint, const StageFrame& frame)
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

void updateWaterBoss(Player& player, int checkpoint, const StageFrame& frame)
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

void updateWaterPostPlayer(Player& player)
{
	water::boss::playRockImpact();
	collectiblesUpdate(&player);
}

void resetAirStage(Player& player, int checkpoint, int warp)
{
	air::reset(player, checkpoint, warp);
	upgradePodReset();
	air::gimmicks::reset(player);
	air::enemies::reset(checkpoint);
	air::boss::reset();
}

void updateAirBoss(Player& player, int checkpoint, const StageFrame& frame)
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

void updateSwampPrePlayer(Player& player, int, u32 down, const StageFrame& frame)
{
	if (swamp::boss::titleActive())
	{
		swamp::boss::updateTitle(down);
		return;
	}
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

void updateSwampBoss(Player& player, int checkpoint, const StageFrame& frame)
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
}

void updateFirePrePlayer(Player& player, int activeCheckpoint, u32, const StageFrame& frame)
{
	++gameview::fireBgTicks;
	feUpdate(&player, STEP_TIME, activeCheckpoint, frame.worldFrozen);
}

void constrainIntroPlayer(Player& player)
{
	propsConstrainDoors(player);
	propsCheckIntroGate(player);
}

void updateIntroBosses(Player& player, int activeCheckpoint, const StageFrame&)
{
	if (wakeState == 0)
	{
		beeBladerUpdate(player, STEP_TIME);
		introBossUpdate(player, STEP_TIME, activeCheckpoint);
	}
	vileUpdate(player, STEP_TIME);
	vileLimitPlayer(player);
}

void updateFireBoss(Player& player, int activeCheckpoint, const StageFrame&)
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

bool confirmIntroClear(u32 down)
{
	return vileStageClear() && (down & KEY_A);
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
	static const char* const animations[] = { nullptr, "kneelDown", "kneeling", "kneelUp",
	                                          "teleportOut", "teleportOut" };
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

	void (*updateBosses)(Player&, int checkpoint, const StageFrame&);
	void (*afterBossDeath)();
	void (*updateEnemies)(const Player*, float dt, int checkpoint);
	void (*damagePlayer)(Player*);
	void (*damagePlayerRegardlessOfControlLock)(Player&);
	void (*updateAmbient)(const Player&, float dt);

	bool (*confirmClear)(u32 down);
	bool (*startReward)();
	const char* (*outroAnim)();
	bool (*freezePlayer)();
	void (*updatePostPlayer)(Player&);
	bool (*freezeWorld)();
	const StageWater* water;
};

const StageHooks STAGES[] = {
	{ // STAGE_INTRO
		MENU_EVENT_LAUNCH_INTRO, WARP_TARGETS, INTRO_WARP_COUNT,
		introKillRects, (int)(sizeof(introKillRects) / sizeof(introKillRects[0])), nullptr,
		startIntroStage, resetIntroStage, afterIntroReset, reachedIntroCheckpoint,
		vileOverrideInput, introLocksControls, propsDoorActive, updateIntroPrePlayer, constrainIntroPlayer,
		updateIntroBosses, nullptr, [](const Player* p, float dt, int) { enemiesUpdate(p, dt); },
		enemiesDamagePlayer, damageFromIntroBosses, propsUpdateAmbient,
		confirmIntroClear, nullptr, introOutroAnim, nullptr, nullptr, nullptr, nullptr,
	},
	{ // STAGE_FIRE
		MENU_EVENT_LAUNCH_FIRE, FIRE_WARP_TARGETS, FIRE_WARP_COUNT,
		fireKillRects, (int)(sizeof(fireKillRects) / sizeof(fireKillRects[0])), feInstantDeath,
		startFireStage, resetFireStage, afterFireReset, reachedFireCheckpoint,
		fireBossOverrideInput, fireBossLocksControls, feDoorActive, updateFirePrePlayer, feConstrainDoors,
		updateFireBoss, unlockFireWeapon, nullptr, damageFromFireEntities, nullptr, nullptr,
		nullptr, startFireReward, nullptr, nullptr, nullptr, nullptr, nullptr,
	},
	{ // STAGE_SWAMP
		MENU_EVENT_LAUNCH_SWAMP, SWAMP_WARP_TARGETS, SWAMP_WARP_COUNT,
		swampKillRects, (int)(sizeof(swampKillRects) / sizeof(swampKillRects[0])), nullptr,
		startSwampStage, resetSwampStage, afterSwampReset, swamp::reachedCheckpoint,
		swamp::boss::overrideInput, swamp::boss::locksControls, swamp::doorActive, updateSwampPrePlayer,
		swamp::constrainPlayer, updateSwampBoss, nullptr, swamp::enemies::update, damageFromSwamp, nullptr, swamp::updateAmbient,
		nullptr, startSwampReward, nullptr, freezeSwampPlayer, updateSwampPostPlayer, swamp::boss::freezesWorld, nullptr,
	},
	{ // STAGE_SNOW
		MENU_EVENT_LAUNCH_SNOW, SNOW_WARP_TARGETS, SNOW_WARP_COUNT,
		snowKillRects, (int)(sizeof(snowKillRects) / sizeof(snowKillRects[0])), nullptr,
		startSnowStage, resetSnowStage, afterSnowReset, snow::reachedCheckpoint,
		snowOverrideInput, snow::boss::locksControls, snow::doorActive, updateSnowPrePlayer, constrainSnowPlayer,
		updateSnowBoss, nullptr, updateSnowEnemies, damageFromSnow, nullptr, snow::updateAmbient,
		nullptr, startSnowReward, nullptr, snow::freezePlayer, snow::updatePostPlayer, snow::boss::freezesWorld, nullptr,
	},
	{ // STAGE_DESERT
		MENU_EVENT_LAUNCH_DESERT, DESERT_WARP_TARGETS, DESERT_WARP_COUNT,
		desertKillRects, (int)(sizeof(desertKillRects) / sizeof(desertKillRects[0])), nullptr,
		startDesertStage, resetDesertStage, [](int checkpoint, int) { desert::afterReset(checkpoint); },
		desert::reachedCheckpoint, desert::boss::overrideInput, desert::boss::locksControls, desert::doorActive, updateDesertPrePlayer,
		desert::constrainPlayer, updateDesertBoss, nullptr, desert::enemies::update, damageFromDesert, nullptr, desert::updateAmbient,
		nullptr, startDesertReward, nullptr, desert::freezePlayer, desert::updatePostPlayer, desert::boss::freezesWorld, &DESERT_WATER,
	},
	{ // STAGE_TRAIN
		MENU_EVENT_LAUNCH_TRAIN, TRAIN_WARP_TARGETS, TRAIN_WARP_COUNT,
		trainKillRects, (int)(sizeof(trainKillRects) / sizeof(trainKillRects[0])), nullptr,
		startTrainStage, resetTrainStage, [](int checkpoint, int) { train::afterReset(checkpoint); },
		train::reachedCheckpoint, trainOverrideInput, train::boss::locksControls, train::doorActive, updateTrainPrePlayer,
		train::constrainPlayer, updateTrainBoss, unlockTrainWeapon, train::enemies::update, damageFromTrain, nullptr, train::updateAmbient,
		nullptr, startTrainReward, nullptr, train::freezePlayer, updateTrainPostPlayer, train::boss::freezesWorld, nullptr,
	},
	{ // STAGE_AIR
		MENU_EVENT_LAUNCH_AIR, AIR_WARP_TARGETS, AIR_WARP_COUNT,
		airKillRects, (int)(sizeof(airKillRects) / sizeof(*airKillRects)), nullptr,
		startAirStage, resetAirStage, [](int checkpoint, int) { air::afterReset(checkpoint); },
		air::reachedCheckpoint, air::boss::overrideInput, air::boss::locksControls, air::doorActive, updateAirPrePlayer,
		air::constrainPlayer, updateAirBoss, unlockAirWeapon, air::enemies::update, damageFromAir, nullptr, air::updateAmbient,
		nullptr, startAirReward, nullptr, air::freezePlayer, updateAirPostPlayer, air::boss::freezesWorld, nullptr,
	},
	{ // STAGE_WATER
		MENU_EVENT_LAUNCH_WATER, WATER_WARP_TARGETS, WATER_WARP_COUNT,
		waterKillRects, sizeof(waterKillRects) / sizeof(*waterKillRects), nullptr,
		startWaterStage, resetWaterStage, waterstage::afterReset, waterstage::reachedCheckpoint,
		water::boss::overrideInput, water::boss::locksControls, waterstage::doorActive, updateWaterPrePlayer,
		waterstage::constrainPlayer,
		updateWaterBoss, unlockWaterWeapon, updateWaterEnemies, damageFromWater, nullptr, waterstage::updateAmbient,
		nullptr, startWaterReward, nullptr, freezeWaterPlayer, updateWaterPostPlayer,
		water::boss::freezesWorld, &WATER_STAGE_WATER,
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
		updateSpaceBoss, unlockSpaceWeapon, space::enemies::update,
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
		nullptr, startSpaceReward, nullptr, freezeSpacePlayer,
		[](Player& player) {
			space::enemies::postPlayer(player);
			collectiblesUpdate(&player);
		},
		space::boss::freezesWorld, nullptr,
	},
	{ // STAGE_SIGMA1
		MENU_EVENT_LAUNCH_SIGMA1, SIGMA1_WARP_TARGETS, SIGMA1_WARP_COUNT,
		sigma1KillRects, sizeof(sigma1KillRects) / sizeof(*sigma1KillRects), nullptr,
		startSigma1Stage,
		[](Player& player, int checkpoint, int warp) {
			sigma1::reset(player, checkpoint, warp);
			sigma1::gimmicks::reset(player, checkpoint);
			sigma1::enemies::reset(checkpoint);
		},
		sigma1::afterReset, sigma1::reachedCheckpoint,
		sigma1::enemies::overrideInput, nullptr, sigma1::doorActive,
		[](Player& player, int checkpoint, u32, const StageFrame& frame) {
			sigma1::updateDoors(player, frame.worldFrozen);
			sigma1::gimmicks::update(player, frame.worldFrozen, checkpoint);
		},
		sigma1::constrainPlayer,
		nullptr, nullptr, sigma1::enemies::update,
		[](Player* player) {
			if (sigma1::enemies::rideBoarded())
			{
				sigma1::enemies::damagePlayer(player);
				return;
			}
			sigma1::damagePlayer(player);
			sigma1::gimmicks::damagePlayer(player);
			sigma1::enemies::damagePlayer(player);
		},
		nullptr, sigma1::updateAmbient,
		nullptr, nullptr, nullptr, sigma1::freezePlayer, sigma1::enemies::postPlayer, nullptr, &SIGMA1_WATER,
	},
};
static_assert(sizeof(STAGES) / sizeof(STAGES[0]) == STAGE_COUNT, "register hooks for each stage");

const StageHooks& currentStage()
{
	return STAGES[stageManagerCurrent()];
}

void resetSharedSystems(const Player& player)
{
	bossDeathReset();
	weaponsReset();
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

bool startStage(StageId id, int& animIndex)
{
	if (!stageManagerLoad(id))
		return false;
	animIndex = currentStage().start();
	return true;
}

void resetStage(Player& player, int activeCheckpoint, int warp)
{
	const StageHooks& stage = currentStage();
	stageResetTileAnimations();
	stage.reset(player, activeCheckpoint, warp);
	if (stage.water)
		water::reset(stage.water->zones, stage.water->count, player);
	resetSharedSystems(player);
	stage.afterReset(activeCheckpoint, warp);
}

StageFrame prepareStagePlayer(PlayerInput& input, Player& player, int playerFrame)
{
	const StageHooks& stage = currentStage();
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
	const bool controlsLocked = (stage.locksControls && stage.locksControls()) ||
	                            s_door.frozen || wakeState != 0 || freezePlayer;
	if (wakeState)
		input = {};
	const bool worldFrozen = wakeState != 0 || dialogActive() || freezePlayer ||
	                         (stage.freezeWorld && stage.freezeWorld());
	const bool podCanTrigger = !controlsLocked && !worldFrozen && !active && player.hp > 0 && !player.hurtTimer;
	const bool podCutscene = upgradePodUpdate(player, podCanTrigger, playerFrame);
	bool liftLock = false;
	if (stageManagerCurrent() == STAGE_SPACE)
	{
		if (!controlsLocked && !worldFrozen && !podCutscene)
			space::gimmicks::readElevatorInput(player, input);
		liftLock = space::gimmicks::locksControls();
	}
	if (podCutscene)
		cameraUpdate(player.x, player.y, STEP_TIME);
	if (stage.water)
		water::beginFrame(player, worldFrozen || podCutscene);
	return { controlsLocked || podCutscene || liftLock, worldFrozen || podCutscene, podCutscene, freezePlayer };
}

void updateStagePrePlayer(Player& player, int activeCheckpoint, u32 down, const StageFrame& frame)
{
	if (wakeState == 0)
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
	const StageHooks& stage = currentStage();
	const float left = player.x - PLAYER_HITBOX_WIDTH * 0.5f;
	const float right = player.x + PLAYER_HITBOX_WIDTH * 0.5f;
	const float top = player.y - PLAYER_HITBOX_HEIGHT;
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

void updateStagePostPlayer(Player& player, PlayerInput& input, int& activeCheckpoint, const StageFrame& frame)
{
	const StageHooks& stage = currentStage();
	const StageId stageId = stageManagerCurrent();
	const bool trainWarningAtStart = stageId == STAGE_TRAIN && train::boss::warningActive();
	const bool airWarningAtStart = stageId == STAGE_AIR && air::boss::warningActive();
	const bool spaceWarningAtStart = stageId == STAGE_SPACE && space::boss::warningActive();
	if (player.hp > 0 && stage.reachedCheckpoint(player, activeCheckpoint))
		++activeCheckpoint;
	if (stage.updateBosses)
		stage.updateBosses(player, activeCheckpoint, frame);
	bossDeathUpdate(STEP_TIME, player.x, player.y);
	if (stage.afterBossDeath)
		stage.afterBossDeath();
	cameraUpdate(player.x, player.y, STEP_TIME);
	const bool worldFrozen = frame.worldFrozen || (stage.freezeWorld && stage.freezeWorld());
	if (!worldFrozen)
	{
		if (stage.updateEnemies)
			stage.updateEnemies(&player, STEP_TIME, activeCheckpoint);
		vfxUpdateExplosions();
		weaponsUpdate(&player, &input, STEP_TIME,
		              frame.controlsLocked || player.punchTicks || player.punchRecovery ||
		              player.kickActive || player.kickRecovery);
		if (stage.damagePlayer && !frame.controlsLocked)
			stage.damagePlayer(&player);
		if (stage.damagePlayerRegardlessOfControlLock)
			stage.damagePlayerRegardlessOfControlLock(player);
		pickupsUpdate(&player, STEP_TIME);
		if (stage.water)
		{
			const water::Contact previous = water::contact();
			water::update(player);
			if (stage.water->updateEffects)
				stage.water->updateEffects(player, previous, water::contact());
		}
		if (stage.updatePostPlayer)
			stage.updatePostPlayer(player);
	}
	else if (!dialogActive() &&
	         ((stageId == STAGE_TRAIN && (trainWarningAtStart || train::boss::warningActive())) ||
	          (stageId == STAGE_AIR && (airWarningAtStart || air::boss::warningActive())) ||
	          (stageId == STAGE_SPACE && (spaceWarningAtStart || space::boss::warningActive()))))
	{
		// The warning locks X's input in Godot, but existing shots still run their physics.
		weaponsAdvanceShots(&player, STEP_TIME);
	}
	if (wakeState == 0)
	{
		if (worldFrozen && stageId == STAGE_SWAMP)
			vfxUpdateExplosions();
		advanceStageVisuals();
		if (stage.updateAmbient)
			stage.updateAmbient(player, STEP_TIME);
	}
}

StageFinish finishStage(u32 down)
{
	const StageHooks& stage = currentStage();
	if (bossDeathStageClear())
	{
		const bool rewardAllowed = (stageManagerCurrent() != STAGE_SNOW || snow::boss::newWeaponObtain()) &&
		                           (stageManagerCurrent() != STAGE_DESERT || desert::boss::newWeaponObtain()) &&
		                           (stageManagerCurrent() != STAGE_TRAIN || train::boss::newWeaponObtain()) &&
		                           (stageManagerCurrent() != STAGE_AIR || air::boss::newWeaponObtain()) &&
		                           (stageManagerCurrent() != STAGE_WATER || water::boss::newWeaponObtain()) &&
		                           (stageManagerCurrent() != STAGE_SPACE || space::boss::newWeaponObtain());
		// A completed run from the previous port phase may have the clear flag alone.
		if (stageManagerCurrent() == STAGE_TRAIN && gameStateBossDefeated(MAV_TRAIN))
			gameStateDefeatBoss(MAV_TRAIN);
		if (stageManagerCurrent() == STAGE_AIR && gameStateBossDefeated(MAV_AIR))
			gameStateDefeatBoss(MAV_AIR);
		if (stageManagerCurrent() == STAGE_WATER && gameStateBossDefeated(MAV_WATER))
			gameStateDefeatBoss(MAV_WATER);
		if (stageManagerCurrent() == STAGE_SPACE && gameStateBossDefeated(MAV_SPACE))
			gameStateDefeatBoss(MAV_SPACE);
		stageManagerUnload();
		return rewardAllowed && stage.startReward && stage.startReward()
		           ? StageFinish::WeaponObtain : StageFinish::StageSelect;
	}
	if (stage.confirmClear && stage.confirmClear(down))
		return StageFinish::StageSelect;
	return StageFinish::None;
}

const char* stagePlayerAnim(const Player& player)
{
	if (const char* podAnim = upgradePodPlayerAnim())
		return podAnim;
	if (wakeState)
		return wakeState == 3 ? "kneelUp" : "kneeling";
	if (s_door.frozen && s_door.running)
		return "run";
	if (const char* victory = bossDeathPlayerAnim())
		return victory;
	if (auto outroAnim = currentStage().outroAnim)
		if (const char* outro = outroAnim())
			return outro;
	return playerAnimationName(&player);
}

} // namespace gameflow
