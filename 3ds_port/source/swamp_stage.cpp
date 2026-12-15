#include "swamp_stage.h"

#include <math.h>

#include "audio.h"
#include "collectibles.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "props.h"
#include "swamp_art.h"
#include "swamp_dialog.h"
#include "swamp_enemies.h"
#include "swamp_gimmicks.h"
#include "swamp_progression.h"

namespace swamp {
namespace {

constexpr int INTRO_DELAY_TICKS = 120; // level_intro.tres starts after 2 s in swamp_level.gd.
constexpr int BGM_TRACK = 11;
constexpr int CORRIDOR_WALL = 2;
constexpr int DOOR_COUNT = sizeof(swampDoors) / sizeof(swampDoors[0]);
constexpr int CHECKPOINT_COUNT = sizeof(swampCheckpoints) / sizeof(swampCheckpoints[0]);
static_assert(SWAMP_PLAYER_ORIGIN_X == PLAYER_GODOT_X_OFFSET, "player origin used by the exporter");

struct Door
{
	bool open, passed;
	SpriteAnim anim;
};

Door s_doors[DOOR_COUNT];
BossDoorCrossing s_crossing;
SpriteAnim s_lifeAnim;
int s_introDelay;
bool s_introSeen;
bool s_corridorWallActive;
unsigned s_rainTicks;

void setWall(int index, bool active)
{
	const WorldRect& wall = swampNonJumpableWalls[index];
	propsSetExtraSolid(index, active, wall.left, wall.top, wall.right, wall.bottom);
}

void preventWallGrab(Player& player)
{
	const float reach = PLAYER_HITBOX_WIDTH * 0.5f + 2.0f;
	const collision::Rect probe = { player.x - reach, player.y - PLAYER_HITBOX_HEIGHT,
	                                player.x + reach, player.y };
	for (int i = 0; i < (int)(sizeof(swampNonJumpableWalls) / sizeof(swampNonJumpableWalls[0])); ++i)
	{
		const WorldRect& wall = swampNonJumpableWalls[i];
		if ((i == CORRIDOR_WALL && !s_corridorWallActive) ||
		    !collision::overlap(probe, { wall.left, wall.top, wall.right, wall.bottom }))
			continue;
		if (player.x < wall.left)
			player.onRightWall = 0;
		else
			player.onLeftWall = 0;
		player.wallSliding = player.wallCoyote = player.wallDir = 0;
		if (player.state == PLAYER_WALL_SLIDE)
			player.state = PLAYER_FALL;
	}
}

} // namespace

void start()
{
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(swampCameraZones, sizeof(swampCameraZones) / sizeof(swampCameraZones[0]));
	s_introSeen = false;
	setupDraw();
}

void reset(Player& player, int checkpoint)
{
	enemies::reset(checkpoint);
	s_crossing = {};
	for (Door& door : s_doors)
		door = { false, false, { SWAMP_DOOR_DEFAULT, 0, 0 } };
	s_doors[0].passed = checkpoint == CHECKPOINT_COUNT; // door.checkpoint_door()
	s_corridorWallActive = false;
	setWall(0, true);
	setWall(1, true);
	setWall(CORRIDOR_WALL, false);
	gimmicks::reset();
	if (checkpoint == 0)
		playerReset(&player);
	else
	{
		const SwampCheckpoint& point = swampCheckpoints[checkpoint - 1];
		playerResetAt(&player, point.x + SWAMP_PLAYER_ORIGIN_X, point.y);
	}
}

void afterReset(int checkpoint)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const SwampChip& chip : swampChips)
		collectiblesSpawn(COLLECTIBLE_CHIP, chip.id, chip.x, chip.y);
	collectiblesSpawn(COLLECTIBLE_HEART, MAV_SWAMP, SWAMP_HEART_X, SWAMP_HEART_Y);
	for (const SwampPickup& pickup : swampPickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	s_lifeAnim = { SWAMP_LIFE_FLASHING, 0, 0 };
	s_rainTicks = 0;
	s_introDelay = checkpoint == 0 && !s_introSeen && !gameStateBossDefeated(MAV_SWAMP) ? INTRO_DELAY_TICKS : 0;
	audioSetBgm(BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	return checkpoint < CHECKPOINT_COUNT && player.x - SWAMP_PLAYER_ORIGIN_X >= swampCheckpoints[checkpoint].trigger;
}

bool freezePlayer()
{
	return s_introDelay > 0 || dialogActive();
}

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void updatePrePlayer(Player& player, float dt, bool worldFrozen)
{
	if (s_introDelay > 0 && --s_introDelay == 0)
		dialogStart(swampIntroLines, sizeof(swampIntroLines) / sizeof(swampIntroLines[0]));
	if (worldFrozen)
		return;
	if (dialogFinished())
		s_introSeen = true;

	gimmicks::stepBodies(player, dt);
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		Door& door = s_doors[i];
		s_crossing.update(swampDoors[i].door, player, door.open, door.passed, door.anim.frame,
		                  [&door](bool open) { animPlay(door.anim, open ? SWAMP_DOOR_OPEN : SWAMP_DOOR_CLOSED); },
		                  [&door] { animAdvance(door.anim, swampAnims, swampAnimSteps); });
	}
}

void constrainPlayer(Player& player)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const Door& door = s_doors[i];
		if (bossDoorSolid(door.open, door.anim.frame))
			bossDoorConstrain(player, swampDoors[i].door.x, swampDoors[i].solid);
	}
	preventWallGrab(player);
}

void closeArena()
{
	s_corridorWallActive = true;
	setWall(CORRIDOR_WALL, true);
}

void updatePostPlayer(Player& player, float dt)
{
	collectiblesUpdate(&player);
	gimmicks::stepEffects(player, dt);
}

void updateAmbient(const Player&, float)
{
	// Godot advances rainfall and sprite playback while X is scene-locked.
	animAdvance(s_lifeAnim, swampAnims, swampAnimSteps);
	++s_rainTicks;
}

void drawDoors(float offsetX, float offsetY)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const SwampDoorPlacement& door = swampDoors[i];
		if (!enemyNearView(door.door.x, door.y, 24.0f))
			continue;
		const C2D_Image image = animImage(s_doors[i].anim);
		if (image.subtex)
			C2D_DrawImageAt(image, roundf(door.door.x + offsetX - image.subtex->width * 0.5f),
			                roundf(door.y + offsetY - image.subtex->height * 0.5f), 0.0f);
	}
}

void drawPlacedPickups(float offsetX, float offsetY)
{
	pickupsDrawPlaced(gameview::gameplayImages, animImage(s_lifeAnim), offsetX, offsetY);
}

void drawRain(const Player& player)
{
	const float x = player.x - SWAMP_PLAYER_ORIGIN_X;
	for (const auto& interval : swampDryRanges)
		if (x > interval[0] && x < interval[1])
			return;

	constexpr int STREAKS = 28;
	constexpr int WRAP_WIDTH = VIEW_WIDTH + 12;
	constexpr int WRAP_HEIGHT = VIEW_HEIGHT + 24;
	const u32 head = C2D_Color32(207, 197, 190, 77);
	const u32 tail = C2D_Color32(207, 197, 190, 14);
	const unsigned tick = s_rainTicks % (WRAP_HEIGHT * WRAP_WIDTH);
	for (unsigned i = 0; i < STREAKS; ++i)
	{
		// The source particles drift toward the left and the sprite slopes the same way.
		const float sx = (float)(VIEW_X - 6) + (float)(WRAP_WIDTH - 1 - (i * 167u + tick * 3u) % WRAP_WIDTH);
		const float sy = (float)(VIEW_Y - 12) + (float)((i * 97u + tick * (5u + i % 3u)) % WRAP_HEIGHT);
		C2D_DrawLine(sx, sy, head, sx + 6.0f, sy - 12.0f, tail, 1.0f, 0.0f);
	}
}

} // namespace swamp
