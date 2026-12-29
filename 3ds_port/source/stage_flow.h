/* Stage flow shared by the loop and the menus: warp targets, checkpoints, the intro wake-up
 * and the stage reset.
 */
#pragma once

#include "fire_progression.h"
#include "menu.h"
#include "player.h"
#include "stage_manager.h"

namespace gameflow {

struct WarpTarget
{
	const char* name;
	int checkpoint;
	float x, y;
};

static constexpr WarpTarget WARP_TARGETS[] = {
	{ "0 - START", 0, 0.0f, 0.0f },
	{ "1 - HIGHWAY", 1, 1125.0f, -682.0f },
	{ "2 - CHECKPOINT 2", 2, 4700.0f, -790.0f },
	{ "3 - BEE BLADER", 3, 6420.0f, -765.0f },
	{ "3B - INTRO BOSS", 3, 6550.0f, -716.0f },
	{ "4 - ELEVATOR", 3, 8030.0f, 32.0f },
	{ "5 - VILE HALL", 4, 8325.0f, 32.0f },
};

static constexpr int INTRO_WARP_COUNT = sizeof(WARP_TARGETS) / sizeof(WARP_TARGETS[0]);

/* The Fire Stage warps sit after the Intro ones in the pause texts. */
static constexpr WarpTarget FIRE_WARP_TARGETS[] = {
	{ "0 - START", 0, FIRE_SPAWN_X, FIRE_SPAWN_Y },
	{ "1 - CHECKPOINT 1", 1, -544.0f, -30.0f },
	{ "2 - CHECKPOINT 2", 2, -970.0f, 2120.0f },
	{ "3 - CHECKPOINT 3", 3, -2065.0f, 1025.0f },
	{ "4 - DOOR", 4, -915.0f, 2452.0f },
	/* SpawnPoint42 of fire_level.tscn, where the Heart Tank appears (it falls to the floor). */
	{ "H - HEART TANK", 1, -1191.0f, 1613.0f },
	/* At the floor on the approach side, just outside the pod's trigger. */
	{ "U - UPGRADE POD", 3, -3080.0f, 1424.0f },
};
static constexpr int FIRE_WARP_COUNT = sizeof(FIRE_WARP_TARGETS) / sizeof(FIRE_WARP_TARGETS[0]);

#include "swamp_warps.h"

static constexpr int SWAMP_WARP_COUNT = sizeof(SWAMP_WARP_TARGETS) / sizeof(SWAMP_WARP_TARGETS[0]);
#include "snow_warps.h"

static constexpr int SNOW_WARP_COUNT = sizeof(SNOW_WARP_TARGETS) / sizeof(SNOW_WARP_TARGETS[0]);
#include "desert_warps.h"

static constexpr int DESERT_WARP_COUNT = sizeof(DESERT_WARP_TARGETS) / sizeof(DESERT_WARP_TARGETS[0]);
#include "train_warps.h"

static constexpr int TRAIN_WARP_COUNT = sizeof(TRAIN_WARP_TARGETS) / sizeof(TRAIN_WARP_TARGETS[0]);
#include "air_warps.h"

static constexpr int AIR_WARP_COUNT = sizeof(AIR_WARP_TARGETS) / sizeof(AIR_WARP_TARGETS[0]);
#include "water_warps.h"

static constexpr int WATER_WARP_COUNT = sizeof(WATER_WARP_TARGETS) / sizeof(WATER_WARP_TARGETS[0]);
#include "space_warps.h"

static constexpr int SPACE_WARP_COUNT = sizeof(SPACE_WARP_TARGETS) / sizeof(SPACE_WARP_TARGETS[0]);
#include "sigma1_warps.h"

static constexpr int SIGMA1_WARP_COUNT = sizeof(SIGMA1_WARP_TARGETS) / sizeof(SIGMA1_WARP_TARGETS[0]);
#include "sigma2_warps.h"

static constexpr int SIGMA2_WARP_COUNT = sizeof(SIGMA2_WARP_TARGETS) / sizeof(SIGMA2_WARP_TARGETS[0]);
#include "sigma3_warps.h"

static constexpr int SIGMA3_WARP_COUNT = sizeof(SIGMA3_WARP_TARGETS) / sizeof(SIGMA3_WARP_TARGETS[0]);
#include "sigma4_warps.h"

static constexpr int SIGMA4_WARP_COUNT = sizeof(SIGMA4_WARP_TARGETS) / sizeof(SIGMA4_WARP_TARGETS[0]);
static constexpr int WARP_COUNT = INTRO_WARP_COUNT + FIRE_WARP_COUNT + SWAMP_WARP_COUNT +
                                  SNOW_WARP_COUNT + DESERT_WARP_COUNT + TRAIN_WARP_COUNT + AIR_WARP_COUNT +
                                  WATER_WARP_COUNT + SPACE_WARP_COUNT + SIGMA1_WARP_COUNT + SIGMA2_WARP_COUNT +
                                  SIGMA3_WARP_COUNT + SIGMA4_WARP_COUNT;

inline bool isFire() { return stageManagerCurrent() == STAGE_FIRE; }
int warpBase();
int warpCountNow();
const WarpTarget& warpTarget(int i);
const WarpTarget& warpTargetByGlobalIndex(int i);

// 0 none, 1 dark delay, 2 dialogue, 3 standing up.
extern int wakeState;
extern float wakeDark;
int wakeReadyAge();
int wakeLightAge();
int wakeFlashAlpha();
void wakeUpdate(int& checkpoint);
void updateIntroWakeWorld(Player& player);

struct StageFrame
{
	bool controlsLocked;
	bool worldFrozen;
	bool podCutscene;
	bool freezePlayer;
	bool shotHeld;
};

enum class StageFinish { None, StageSelect, WeaponObtain, Results, Ending };

void initStageFlow();
StageId stageForMenuEvent(MenuEvent event);
bool startStage(StageId id, int& animIndex);
void resetStage(Player& player, int activeCheckpoint, int warp = -1);

bool stageEntryWaiting();
StageFrame prepareStagePlayer(PlayerInput& input, Player& player, int playerFrame, bool entering = false);
bool updateStageCharacterSwap(Player& player, int playerFrame, bool requested,
                              const StageFrame& frame, bool moving);
void updateStagePrePlayer(Player& player, int activeCheckpoint, u32 down, const StageFrame& frame);
void constrainStagePlayer(Player& player);
bool stageDoorFreezesAnimation();
float stageDoorAnimationScale();
bool inInstantDeathArea(const Player& player);
void updateStagePresentation(const Player& player, bool duringRespawn = false);
void updateStageAfterPlayerDeath(Player& player, int checkpoint);
void updateStageRespawn(Player& player);
void updateStagePostPlayer(Player& player, PlayerInput& input, int& activeCheckpoint, const StageFrame& frame);

StageFinish finishStage();
const char* stagePlayerAnim(const Player& player);

} // namespace gameflow
