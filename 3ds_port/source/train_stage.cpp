#include "train_stage.h"

#include <math.h>

#include "audio.h"
#include "audio_manifest.h"
#include "camera.h"
#include "collision_rect.h"
#include "collectibles.h"
#include "dialog.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "player_internal.h"
#include "props.h"
#include "stage.h"
#include "train_art.h"
#include "train_dialog.h"
#include "train_progression.h"

namespace train {
namespace {

constexpr int INTRO_DELAY_TICKS = 120;
constexpr int DOOR_COUNT = sizeof(trainDoors) / sizeof(trainDoors[0]);
constexpr int CHECKPOINT_COUNT = sizeof(trainCheckpoints) / sizeof(trainCheckpoints[0]);
constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr int ELECTRIC_DAMAGE = 3;

struct Door
{
	bool open, passed;
	SpriteAnim anim;
};

Door s_doors[DOOR_COUNT];
BossDoorCrossing s_crossing;
bool s_introSeen;
int s_introDelay;
int s_shakeTimer;

void syncDoorSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const collision::Rect& box = trainDoors[i].solid;
		const Door& door = s_doors[i];
		propsSetExtraSolid(i, bossDoorSolid(door.open, door.anim.frame), box.left, box.top, box.right, box.bottom);
	}
}

int doorAnim(bool open)
{
	return open ? TRAIN_DOOR_OPEN : TRAIN_DOOR_CLOSED;
}

} // namespace

void start()
{
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(trainCameraZones, 3);
	s_introSeen = false;
}

void reset(Player& player, int checkpoint)
{
	cameraSetEncounterZone(nullptr, 2);
	const TrainCheckpoint* point = checkpoint > 0 ? &trainCheckpoints[checkpoint - 1] : nullptr;
	s_crossing = {};
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const bool alreadyPassed = point && i <= point->checkpointDoor;
		s_doors[i] = { false, alreadyPassed, { TRAIN_DOOR_DEFAULT, 0, 0 } };
	}
	syncDoorSolids();
	propsSetExtraSolid(DOOR_COUNT, false, 0.0f, 0.0f, 0.0f, 0.0f);
	playerResetAt(&player, point ? point->x : TRAIN_SPAWN_X, point ? point->y : TRAIN_SPAWN_Y);
}

void afterReset(int checkpoint)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const TrainChip& chip : trainChips)
		collectiblesSpawn(COLLECTIBLE_CHIP, chip.id, chip.x, chip.y);
	s_introDelay = checkpoint == 0 && !s_introSeen && !gameStateBossDefeated(MAV_TRAIN) ? INTRO_DELAY_TICKS : 0;
	s_shakeTimer = TRAIN_SHAKE_TICKS;
	audioSetBgm(TRAIN_BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	return checkpoint < CHECKPOINT_COUNT && player.x - TRAIN_PLAYER_ORIGIN_X >= trainCheckpoints[checkpoint].triggerX;
}

bool freezePlayer()
{
	return s_introDelay > 0 || dialogActive();
}

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void enterArena()
{
	// ZoneNode4 replaces ZoneNode3 at the start of the run-in.
	cameraSetEncounterZone(&trainCameraZones[3], 2);
}

void closeArena()
{
	const WorldRect& box = TRAIN_ARENA_WALL;
	propsSetExtraSolid(DOOR_COUNT, true, box.left, box.top, box.right, box.bottom, false);
}

void updatePrePlayer(Player& player, bool worldFrozen)
{
	if (s_introDelay > 0 && --s_introDelay == 0)
		dialogStart(trainIntroLines, sizeof(trainIntroLines) / sizeof(trainIntroLines[0]));
	if (worldFrozen)
		return;
	if (dialogFinished())
		s_introSeen = true;

	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		Door& door = s_doors[i];
		const TrainDoorPlacement& placement = trainDoors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&door](bool open) { animPlay(door.anim, doorAnim(open)); },
		                  [&door] { animAdvance(door.anim, trainAnims, trainAnimSteps); });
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
	{
		const Door& door = s_doors[i];
		if (bossDoorSolid(door.open, door.anim.frame))
			bossDoorConstrain(player, trainDoors[i].door.x, trainDoors[i].solid);
	}
}

void damagePlayer(Player* player)
{
	if (!player || player->hp <= 0 || player->state == PLAYER_DEAD)
		return;
	for (const WorldRect& r : trainDamageRects)
	{
		if (collision::playerBodyOverlaps(*player, { r.left, r.top, r.right, r.bottom }))
		{
			playerDamage(player, ELECTRIC_DAMAGE, (r.left + r.right) * 0.5f);
			return;
		}
	}
}

void updatePostPlayer(Player& player)
{
	collectiblesUpdate(&player);
	if (--s_shakeTimer <= 0)
	{
		s_shakeTimer = TRAIN_SHAKE_TICKS;
		cameraShake(1.0f);
	}
}

void drawDoors(float offsetX, float offsetY)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const TrainDoorPlacement& door = trainDoors[i];
		if (!enemyNearView(door.door.x, door.y, 24.0f))
			continue;
		const C2D_Image image = animImage(s_doors[i].anim);
		if (image.subtex)
			C2D_DrawImageAt(image, roundf(door.door.x + offsetX - image.subtex->width * 0.5f),
			                roundf(door.y + offsetY - image.subtex->height * 0.5f), 0.0f);
	}
}

} // namespace train
