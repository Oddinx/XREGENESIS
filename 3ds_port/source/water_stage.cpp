#include "water_stage.h"

#include <cmath>

#include "audio.h"
#include "audio_manifest.h"
#include "collectibles.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "player_internal.h"
#include "props.h"
#include "stage_flow.h"
#include "water_dialog.h"
#include "water_internal.h"
#include "water_lights.h"
#include "water_progression.h"
#include "weapons.h"

namespace waterstage {
namespace {

constexpr int INTRO_DELAY_TICKS = 120;
constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr float CHARGE_RADIANS_PER_SECOND = 60.0f; // player_sprite.gd
constexpr float FULL_TURN = 6.2831853f;
// The 3DS multiplies the whole scene, including layers the Godot light mask
// can shade independently. Use a softer neutral ambient for that composite.
constexpr u8 AMBIENT = static_cast<u8>(255.0f * (1.0f - WATER_AMBIENT_ENERGY * 0.75f) + 0.5f);
constexpr float SELF_LIGHT_RADIUS = WATER_X_LIGHT_RADIUS * 2.0f;
constexpr u8 SELF_LIGHT_INTENSITY = (255 - AMBIENT) * 2;
constexpr int FINAL_CHECKPOINT = sizeof(waterCheckpoints) / sizeof(*waterCheckpoints);
constexpr int DOOR_COUNT = sizeof(waterDoors) / sizeof(*waterDoors);

struct Door
{
	bool open, passed, heldOpen;
	SpriteAnim anim;

	bool solid() const { return !heldOpen && bossDoorSolid(open, anim.frame); }
};

Door s_doors[DOOR_COUNT];
BossDoorCrossing s_crossing;
int s_introDelay;
bool s_introSeen;
bool s_finalCheckpoint;
float s_chargePhase;

void syncDoorSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const collision::Rect& box = waterDoors[i].solid;
		propsSetExtraSolid(i, s_doors[i].solid(), box.left, box.top, box.right, box.bottom);
	}
}

}

void start()
{
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(waterCameraZones, sizeof(waterCameraZones) / sizeof(*waterCameraZones));
	s_introSeen = false;
}

void reset(Player& player, int checkpoint, int warp)
{
	s_crossing = {};
	s_chargePhase = 0.0f;
	s_finalCheckpoint = checkpoint == FINAL_CHECKPOINT;
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const bool heldOpen = (i == WATER_MID_DOOR && checkpoint >= 2) ||
		                      (i == WATER_APPROACH_DOOR && s_finalCheckpoint);
		const auto& door = waterDoors[i];
		const int frame = heldOpen ? waterAnims[door.open].count - 1 : 0;
		s_doors[i] = { heldOpen, heldOpen, heldOpen, { heldOpen ? door.open : door.idle, frame, 0 } };
	}
	syncDoorSolids();
	int slot = DOOR_COUNT;
	for (const WorldRect& wall : waterNonJumpableWalls)
		propsSetExtraSolid(slot++, true, wall.left, wall.top, wall.right, wall.bottom, false);
	// START and the four checkpoint warps are also the validated respawn positions.
	const auto& target = gameflow::WATER_WARP_TARGETS[warp >= 0 ? warp : checkpoint];
	playerResetAt(&player, target.x, target.y);
	resetBackground(player, s_finalCheckpoint);
	resetWaterEffects(player);
}

void afterReset(int checkpoint, int)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const WaterChip& chip : waterChips)
		collectiblesSpawn(COLLECTIBLE_CHIP, chip.id, chip.x, chip.y);
	s_introDelay = checkpoint == 0 && !s_introSeen && !gameStateBossDefeated(MAV_WATER) ? INTRO_DELAY_TICKS : 0;
	audioSetBgm(WATER_BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	if (checkpoint < 0 || checkpoint >= FINAL_CHECKPOINT)
		return false;
	const WaterCheckpoint& point = waterCheckpoints[checkpoint];
	switch (point.test)
	{
		case WaterCheckpointTest::YAtLeast: return player.y >= point.limit;
		case WaterCheckpointTest::YAtMost: return player.y <= point.limit;
		case WaterCheckpointTest::XAtLeast:
			if (player.x - WATER_PLAYER_ORIGIN_X < point.limit)
				return false;
			s_finalCheckpoint = checkpoint + 1 == FINAL_CHECKPOINT;
			return true;
	}
	return false;
}

bool freezePlayer()
{
	return s_introDelay > 0 || dialogActive();
}

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void updateDoors(Player& player, bool worldFrozen)
{
	if (s_introDelay > 0 && --s_introDelay == 0)
		dialogStart(waterIntroLines, sizeof(waterIntroLines) / sizeof(*waterIntroLines));
	if (worldFrozen)
		return;
	if (dialogFinished())
		s_introSeen = true;
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		Door& door = s_doors[i];
		if (door.heldOpen)
			continue;
		const auto& placement = waterDoors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&](bool open) { animPlay(door.anim, open ? placement.open : placement.close); },
		                  [&] { animAdvance(door.anim, waterAnims, waterAnimSteps); });
	}
	syncDoorSolids();
}

void walkThroughDoor(Player& player, int direction, float dt)
{
	const float fallSpeed = player.vy;
	const bool vertical = s_crossing.isVertical();
	player.vx = vertical ? 0.0f : direction * DOOR_WALK_SPEED;
	player.vy = vertical ? direction * DOOR_WALK_SPEED : 0.0f;
	moveAndCollide(&player, dt, player.onGround, player.y);
	player.vx = 0.0f;
	player.vy = vertical || player.onGround ? 0.0f : fallSpeed;
}

void constrainPlayer(Player& player)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		if (!s_doors[i].solid())
			continue;
		const auto& placement = waterDoors[i];
		if (!placement.door.vertical)
			bossDoorConstrain(player, placement.door.x, placement.solid);
		else if (collision::overlap(collision::playerRect(player), placement.solid))
		{
			player.y = player.y - PLAYER_HITBOX_HEIGHT * 0.5f < placement.door.y
			           ? placement.solid.top : placement.solid.bottom + PLAYER_HITBOX_HEIGHT;
			player.vy = 0.0f;
		}
	}
}

void drawDoors(float offsetX, float offsetY)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& door = waterDoors[i];
		if (!enemyNearView(door.x, door.y, 32.0f))
			continue;
		const C2D_Image image = animImage(s_doors[i].anim);
		if (image.subtex)
			C2D_DrawImageAtRotated(image, std::round(door.x + offsetX), std::round(door.y + offsetY), 0, door.angle);
	}
}

void updateAmbient(const Player& player, float dt)
{
	if (!freezePlayer())
	{
		advanceBackground(player, dt, s_finalCheckpoint);
		if (weaponsChargeLevel() > 0)
		{
			s_chargePhase += CHARGE_RADIANS_PER_SECOND * dt;
			if (s_chargePhase >= FULL_TURN)
				s_chargePhase -= FULL_TURN;
		}
	}
}

void submitLights(const Player& player, float ox, float oy)
{
	lighting::beginFrame(AMBIENT, AMBIENT, AMBIENT);
	if (player.hp > 0)
	{
		const float x = player.x + ox + WATER_X_LIGHT_OFFSET_X;
		const float y = player.y + oy + WATER_X_LIGHT_OFFSET_Y;
		const int charge = weaponsChargeLevel();
		lighting::addLight(x, y, SELF_LIGHT_RADIUS, 255, 255, 255, SELF_LIGHT_INTENSITY);
		if (charge > 0)
		{
			// Level-one and level-two colors come from player_sprite.gd.
			constexpr u8 blue[] = { 0, 170, 255 };
			constexpr u8 gold[] = { 227, 209, 0 };
			const u8* rgb = charge == 1 ? blue : charge == 2 ? gold : WATER_X_CHARGE_RGB;
			const u8 intensity = static_cast<u8>((255 - AMBIENT) * (0.5f + 0.5f * std::sin(s_chargePhase)));
			lighting::addLight(x, y, WATER_X_LIGHT_RADIUS, rgb[0], rgb[1], rgb[2], intensity);
		}
	}
	for (const WaterLight& light : waterLights)
		lighting::addLight(light.x + ox, light.y + oy, light.radius, light.r, light.g, light.b, light.intensity);
}

}
