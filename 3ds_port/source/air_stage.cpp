#include "air_stage.h"

#include <math.h>

#include "air_dialog.h"
#include "air_internal.h"
#include "air_progression.h"
#include "audio.h"
#include "audio_manifest.h"
#include "collectibles.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "player_internal.h"
#include "props.h"
#include "stage_flow.h"

namespace air {
namespace {

constexpr int INTRO_DELAY_TICKS = 120;
constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr int DOOR_COUNT = sizeof(airDoors) / sizeof(*airDoors);
constexpr int ARENA_WALL_SLOT = DOOR_COUNT;
constexpr int FIXED_WALL_FIRST_SLOT = ARENA_WALL_SLOT + 1;
constexpr int CHECKPOINT_COUNT = sizeof(airCheckpoints) / sizeof(*airCheckpoints);

struct Door
{
	bool open, passed;
	SpriteAnim anim;
};

Door s_doors[DOOR_COUNT];
BossDoorCrossing s_crossing;
SpriteAnim s_lifeAnim;
bool s_introSeen;
int s_introDelay;

bool doorSolid(const Door& door)
{
	return bossDoorSolid(door.open, door.anim.frame);
}

void syncDoorSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const collision::Rect& box = airDoors[i].solid;
		propsSetExtraSolid(i, doorSolid(s_doors[i]), box.left, box.top, box.right, box.bottom);
	}
}

void bindFixedWalls()
{
	int slot = FIXED_WALL_FIRST_SLOT;
	for (const WorldRect& wall : airNonJumpableWalls)
		propsSetExtraSolid(slot++, true, wall.left, wall.top, wall.right, wall.bottom, false);
}

} // namespace

void start()
{
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(airCameraZones, AIR_ARENA_ZONE);
	s_introSeen = false;
}

void reset(Player& player, int checkpoint, int warp)
{
	cameraSetEncounterZone(nullptr, AIR_APPROACH_ZONE);
	resetBackground();
	s_crossing = {};
	s_lifeAnim = { AIR_LIFE_FLASHING, 0, 0 };
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		// checkpoint_door() keeps the shutter solid and marks its crossing as complete.
		const bool passed = (checkpoint > 0 && i == AIR_MID_DOOR_INDEX) ||
		                    (checkpoint == CHECKPOINT_COUNT && i == AIR_CP4_DOOR_INDEX);
		s_doors[i] = { false, passed, { airDoors[i].idle, 0, 0 } };
	}
	syncDoorSolids();
	propsSetExtraSolid(ARENA_WALL_SLOT, false, 0, 0, 0, 0);
	bindFixedWalls();
	const AirCheckpoint* spawn = checkpoint > 0 && checkpoint <= CHECKPOINT_COUNT
	                          ? &airCheckpoints[checkpoint - 1] : nullptr;
	if (warp >= 0)
		playerResetAt(&player, gameflow::AIR_WARP_TARGETS[warp].x, gameflow::AIR_WARP_TARGETS[warp].y);
	else
		playerResetAt(&player, spawn ? spawn->x : AIR_SPAWN_X, spawn ? spawn->y : AIR_SPAWN_Y);
	if (checkpoint == CHECKPOINT_COUNT && player.x - AIR_PLAYER_ORIGIN_X > AIR_ARENA_ENTRY_X)
		enterArena();
}

void afterReset(int checkpoint)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const AirChip& chip : airChips)
		collectiblesSpawn(COLLECTIBLE_CHIP, chip.id, chip.x, chip.y);
	for (const AirPickup& pickup : airPickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	s_introDelay = checkpoint == 0 && !s_introSeen && !gameStateBossDefeated(MAV_AIR) ? INTRO_DELAY_TICKS : 0;
	audioSetBgm(AIR_BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	if (checkpoint < 0 || checkpoint >= CHECKPOINT_COUNT)
		return false;
	const AirCheckpoint& point = airCheckpoints[checkpoint];
	return player.x - AIR_PLAYER_ORIGIN_X >= point.triggerX && player.y <= point.maxY;
}

bool freezePlayer()
{
	return s_introDelay > 0 || dialogActive();
}

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void updatePrePlayer(Player& player, bool worldFrozen)
{
	if (s_introDelay > 0 && --s_introDelay == 0)
		dialogStart(airIntroLines, sizeof(airIntroLines) / sizeof(*airIntroLines));
	if (worldFrozen)
		return;
	if (dialogFinished())
		s_introSeen = true;

	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		Door& door = s_doors[i];
		const AirDoorPlacement& placement = airDoors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&](bool open) { animPlay(door.anim, open ? placement.open : placement.close); },
		                  [&] { animAdvance(door.anim, airAnims, airAnimSteps); });
	}
	syncDoorSolids();
}

void walkThroughDoor(Player& player, int direction, float dt)
{
	const float fallSpeed = player.vy;
	player.vx = direction * DOOR_WALK_SPEED;
	player.vy = 0.0f;
	moveAndCollide(&player, dt, player.onGround, player.y);
	player.vx = 0.0f;
	player.vy = player.onGround ? 0.0f : fallSpeed;
}

void constrainPlayer(Player& player)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
		if (doorSolid(s_doors[i]))
			bossDoorConstrain(player, airDoors[i].door.x, airDoors[i].solid);
}

void enterArena()
{
	cameraSetEncounterZone(&airCameraZones[AIR_ARENA_ZONE], AIR_APPROACH_ZONE);
}

void closeArena()
{
	const WorldRect& wall = AIR_ARENA_WALL;
	propsSetExtraSolid(ARENA_WALL_SLOT, true, wall.left, wall.top, wall.right, wall.bottom, false);
}

void updatePostPlayer(Player& player)
{
	collectiblesUpdate(&player);
	animAdvance(s_lifeAnim, airAnims, airAnimSteps);
}

void drawDoors(float offsetX, float offsetY)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const AirDoorPlacement& door = airDoors[i];
		if (!enemyNearView(door.spriteX, door.spriteY, 32.0f))
			continue;
		const C2D_Image image = animImage(s_doors[i].anim);
		if (image.subtex)
			C2D_DrawImageAt(image, roundf(door.spriteX + offsetX - image.subtex->width * 0.5f),
			                roundf(door.spriteY + offsetY - image.subtex->height * 0.5f), 0.0f);
	}
}

void drawPlacedPickups(float offsetX, float offsetY)
{
	pickupsDrawPlaced(gameview::gameplayImages, animImage(s_lifeAnim), offsetX, offsetY);
}

} // namespace air
