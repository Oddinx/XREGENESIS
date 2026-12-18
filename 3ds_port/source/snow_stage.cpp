#include "snow_stage.h"

#include <math.h>
#include <string.h>

#include "audio.h"
#include "collectibles.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "ladder.h"
#include "props.h"
#include "snow_art.h"
#include "snow_gimmicks.h"
#include "snow_dialog.h"
#include "snow_progression.h"

namespace snow {
namespace {

constexpr int INTRO_DELAY_TICKS = 120; // level_intro.tres starts after 2 s in snow_level.gd.
constexpr int BGM_TRACK = 12;
constexpr int DOOR_COUNT = sizeof(snowDoors) / sizeof(snowDoors[0]);
constexpr int ARENA_SLOT = 0;
constexpr int FIRST_DOOR_SLOT = 1; // propsSetExtraSolid has 4 slots: the arena and the 3 doors
static_assert(FIRST_DOOR_SLOT + DOOR_COUNT <= 4, "extra solid slots");
constexpr int CHECKPOINT_COUNT = sizeof(snowCheckpoints) / sizeof(snowCheckpoints[0]);
constexpr int FIRST_FULL_DOOR = 1; // door 0 is the mid door
static_assert(SNOW_PLAYER_ORIGIN_X == PLAYER_GODOT_X_OFFSET, "player origin used by the exporter");

struct Door
{
	bool open, passed;
	SpriteAnim anim;
};

Door s_doors[DOOR_COUNT];
BossDoorCrossing s_crossing;
SpriteAnim s_lifeAnim, s_breathAnim;
int s_introDelay;
bool s_introSeen;
unsigned s_snowTicks;

void syncDoorSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const collision::Rect& box = snowDoors[i].solid;
		propsSetExtraSolid(FIRST_DOOR_SLOT + i, bossDoorSolid(s_doors[i].open, s_doors[i].anim.frame),
		                   box.left, box.top, box.right, box.bottom);
	}
}

int doorAnim(const SnowDoorPlacement& door, bool open)
{
	if (door.mid)
		return open ? SNOW_MID_DOOR_OPEN : SNOW_MID_DOOR_CLOSED;
	return open ? SNOW_DOOR_OPEN : SNOW_DOOR_CLOSED;
}

} // namespace

void start()
{
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(snowCameraZones, sizeof(snowCameraZones) / sizeof(snowCameraZones[0]));
	s_introSeen = false;
	setupDraw();
}

void reset(Player& player, int checkpoint)
{
	s_crossing = {};
	for (int i = 0; i < DOOR_COUNT; ++i)
		s_doors[i] = { false, false, { snowDoors[i].mid ? SNOW_MID_DOOR_DEFAULT : SNOW_DOOR_DEFAULT, 0, 0 } };
	s_doors[0].passed = checkpoint >= 1;                 // mid_door.checkpoint_door()
	s_doors[FIRST_FULL_DOOR].passed = checkpoint == 2;   // door.checkpoint_door()
	// InvisibleWall: the boss arena, solid from the start. InvisibleWall2..5 lie above the playable area.
	propsSetExtraSolid(ARENA_SLOT, true, snowArenaWall.left, snowArenaWall.top, snowArenaWall.right,
	                   snowArenaWall.bottom);
	syncDoorSolids();
	snow::gimmicks::reset(checkpoint);
	ladderBind(snowLadders, sizeof(snowLadders) / sizeof(snowLadders[0]));
	if (checkpoint == 0)
		playerReset(&player);
	else
	{
		const SnowCheckpoint& point = snowCheckpoints[checkpoint - 1];
		playerResetAt(&player, point.x + SNOW_PLAYER_ORIGIN_X, point.y);
	}
}

void afterReset(int checkpoint)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const SnowChip& chip : snowChips)
		collectiblesSpawn(COLLECTIBLE_CHIP, chip.id, chip.x, chip.y);
	collectiblesSpawn(COLLECTIBLE_HEART, MAV_SNOW, SNOW_HEART_X, SNOW_HEART_Y);
	collectiblesSpawn(COLLECTIBLE_ETANK, MAV_SNOW, SNOW_ETANK_X, SNOW_ETANK_Y);
	for (const SnowPickup& pickup : snowPickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	s_lifeAnim = { SNOW_LIFE_FLASHING, 0, 0 };
	s_breathAnim = { SNOW_BREATH, 0, 0 };
	s_snowTicks = 0;
	s_introDelay = checkpoint == 0 && !s_introSeen && !gameStateBossDefeated(MAV_SNOW) ? INTRO_DELAY_TICKS : 0;
	audioSetBgm(BGM_TRACK);
}

void closeArena()
{
	propsSetExtraSolid(ARENA_SLOT, true, snowArenaWall.left, snowArenaWall.top, snowArenaWall.right,
	                   snowArenaWall.bottom);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	if (checkpoint >= CHECKPOINT_COUNT)
		return false;
	const SnowCheckpoint& point = snowCheckpoints[checkpoint];
	return player.x - SNOW_PLAYER_ORIGIN_X >= point.triggerX && player.y <= point.triggerMaxY;
}

bool freezePlayer()
{
	return s_introDelay > 0 || dialogActive();
}

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void updatePrePlayer(Player& player, float, bool worldFrozen)
{
	if (s_introDelay > 0 && --s_introDelay == 0)
		dialogStart(snowIntroLines, sizeof(snowIntroLines) / sizeof(snowIntroLines[0]));
	if (worldFrozen)
		return;
	if (dialogFinished())
		s_introSeen = true;

	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		Door& door = s_doors[i];
		const SnowDoorPlacement& placement = snowDoors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&door, &placement](bool open) { animPlay(door.anim, doorAnim(placement, open)); },
		                  [&door] { animAdvance(door.anim, snowAnims, snowAnimSteps); });
	}
	syncDoorSolids();
}

void constrainPlayer(Player& player)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const Door& door = s_doors[i];
		if (bossDoorSolid(door.open, door.anim.frame))
			bossDoorConstrain(player, snowDoors[i].door.x, snowDoors[i].solid);
	}
}

void updatePostPlayer(Player& player)
{
	collectiblesUpdate(&player);
}

void updateAmbient(const Player&, float)
{
	animAdvance(s_lifeAnim, snowAnims, snowAnimSteps);
	animAdvance(s_breathAnim, snowAnims, snowAnimSteps);
	++s_snowTicks;
}

void drawDoors(float offsetX, float offsetY)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const SnowDoorPlacement& door = snowDoors[i];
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

void drawBreath(const Player& player, const char* animName, float offsetX, float offsetY)
{
	// cold_breath.gd: only while "idle" or "run"; the child of PlayerSprite sits 15 px in front, 13 px down.
	if (!animName || (strcmp(animName, "idle") != 0 && strcmp(animName, "run") != 0))
		return;
	const C2D_Image image = animImage(s_breathAnim);
	if (!image.subtex)
		return;
	const float flip = player.facing < 0 ? -1.0f : 1.0f;
	const float cx = player.x + flip * 15.0f, cy = player.y - 26.0f + 13.0f;
	const float w = (float)image.subtex->width;
	C2D_DrawImageAt(image, roundf(cx + offsetX - w * 0.5f), roundf(cy + offsetY - image.subtex->height * 0.5f),
	                0.0f, nullptr, flip, 1.0f);
}

void drawSnow(const Player& player)
{
	const float x = player.x - SNOW_PLAYER_ORIGIN_X;
	if ((x > SNOW_OFF_LOW && x < SNOW_OFF_HIGH) || x > SNOW_OFF_END)
		return;

	// snow_level.tscn DustParticles1..3: 6 s particles inside a 650x128 repeating cell.
	struct Layer
	{
		int count;
		float scroll, gravityX, gravityY, speedMin, speedMax;
		int shape; // 0 dot, 1 small flake, 2 large flake
		int alpha;
	};
	static constexpr Layer LAYERS[] = {
		{ 64, 0.2f, -10.0f, 20.0f, 2.0f, 8.0f, 0, 143 },    // DustParticles3 (300 in Godot, modulate 0.56)
		{ 20, 1.0f, -20.0f, 50.0f, 7.0f, 20.0f, 1, 255 },   // DustParticles2
		{ 5, 2.0f, -10.0f, 15.0f, 7.0f, 20.0f, 2, 255 },    // DustParticles1, in front of everything
	};
	constexpr float LIFETIME = 6.0f, CELL_W = 650.0f, CELL_H = 128.0f;
	constexpr float TWO_PI = 6.2831853f;
	const float time = (float)s_snowTicks * (1.0f / 60.0f);

	unsigned layerSeed = 1;
	for (const Layer& layer : LAYERS)
	{
		const float camX = layer.scroll * (float)gameview::camPixelX;
		const float camY = layer.scroll * (float)gameview::camPixelY;
		for (int i = 0; i < layer.count; ++i)
		{
			unsigned h = (unsigned)(i + 1) * 2654435761u ^ layerSeed * 40503u;
			const auto next = [&h]() { h ^= h << 13; h ^= h >> 17; h ^= h << 5; return (float)(h & 1023u) * (1.0f / 1024.0f); };
			const float startX = next() * CELL_W, startY = next() * CELL_H;
			const float angle = next() * TWO_PI;
			const float speed = layer.speedMin + next() * (layer.speedMax - layer.speedMin);
			const float age = fmodf(time + next() * LIFETIME, LIFETIME);

			const float life = age * (1.0f / LIFETIME); // color_ramp of the three layers
			float alpha = life < 0.377f ? life / 0.377f : life < 0.686f ? 1.0f : 1.0f - (life - 0.686f) / 0.314f;
			alpha *= (float)layer.alpha;
			if (alpha < 8.0f)
				continue;
			const u32 color = C2D_Color32(235, 244, 255, (u8)alpha);

			const float worldX = startX + cosf(angle) * speed * age + 0.5f * layer.gravityX * age * age;
			const float worldY = startY + sinf(angle) * speed * age + 0.5f * layer.gravityY * age * age;
			float px = fmodf(worldX - camX, CELL_W), py = fmodf(worldY - camY, CELL_H);
			if (px < 0.0f)
				px += CELL_W;
			if (py < 0.0f)
				py += CELL_H;
			px = floorf(px);
			py = floorf(py);
			for (float dy = 0.0f; dy < (float)VIEW_HEIGHT; dy += CELL_H)
			{
				const float sy = (float)VIEW_Y + py + dy;
				for (float sx = (float)VIEW_X + px; sx > (float)VIEW_X - 8.0f; sx -= CELL_W)
				{
					if (sx >= (float)VIEW_RIGHT || sy >= (float)VIEW_BOTTOM)
						continue;
					if (layer.shape == 0)
						C2D_DrawRectSolid(sx, sy, 0.0f, 1.0f, 1.0f, color);
					else if (layer.shape == 1)
					{
						C2D_DrawRectSolid(sx + 1.0f, sy, 0.0f, 1.0f, 3.0f, color);
						C2D_DrawRectSolid(sx, sy + 1.0f, 0.0f, 3.0f, 1.0f, color);
					}
					else
					{
						C2D_DrawRectSolid(sx + 2.0f, sy, 0.0f, 3.0f, 7.0f, color);
						C2D_DrawRectSolid(sx, sy + 2.0f, 0.0f, 7.0f, 3.0f, color);
						C2D_DrawRectSolid(sx + 1.0f, sy + 1.0f, 0.0f, 5.0f, 5.0f, color);
					}
				}
			}
		}
		++layerSeed;
	}
}

} // namespace snow
