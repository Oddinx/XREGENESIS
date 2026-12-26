#include "space_stage.h"

#include <algorithm>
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
#include "space_dialog.h"
#include "space_internal.h"
#include "space_lights.h"
#include "space_progression.h"
#include "space_sprite_lighting.h"
#include "stage.h"
#include "stage_flow.h"
#include "water_lit_sprite.h"

namespace space {
namespace {

constexpr int FINAL_CHECKPOINT = sizeof(spaceCheckpointLimits) / sizeof(*spaceCheckpointLimits);
constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr float DIM_ENERGY = 1.1f;
constexpr float DIM_LERP = 0.05f;
constexpr float DIM_LEFT = 1000.0f, DIM_RIGHT = 2650.0f, DIM_BOTTOM = -2050.0f;
// Space's dark walls and lit metal wash out on the Old 3DS LCD. Apply
// display compensation after evaluating the authored ambient and point lights.
constexpr float TERRAIN_AMBIENT_DISPLAY_GAIN = 0.62f;
constexpr float TERRAIN_POINT_DISPLAY_GAIN = 0.70f;
constexpr int LIGHT_COLUMNS = (VIEW_WIDTH + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int LIGHT_ROWS = (VIEW_HEIGHT + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int DOOR_COUNT = sizeof(spaceDoors) / sizeof(*spaceDoors);
constexpr int TERRAIN_LAYERS = sizeof(spaceTerrainMasks) / sizeof(*spaceTerrainMasks);
constexpr unsigned TERRAIN_MASK = spaceTerrainMasks[0] | spaceTerrainMasks[1] | spaceTerrainMasks[2];

struct Door
{
	bool open, passed;
	SpriteAnim anim;

	bool solid() const { return bossDoorSolid(open, anim.frame); }
};

Door s_doors[DOOR_COUNT];
BossDoorCrossing s_crossing;
SpriteAnim s_life;
int s_introDelay;
bool s_introSeen;
bool s_introPlaying;
bool s_finalCheckpoint;
float s_dimTime, s_restTime, s_ambientEnergy;
int s_lightTileX, s_lightTileY;
u32 s_terrainTints[TERRAIN_LAYERS][LIGHT_ROWS][LIGHT_COLUMNS];

void syncDoorSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& rect = spaceDoors[i].solid;
		propsSetExtraSolid(i, s_doors[i].solid(), rect.left, rect.top, rect.right, rect.bottom);
	}
}

u8 shadeByte(float value)
{
	return static_cast<u8>(std::min(1.0f, std::max(0.0f, value)) * 255.0f + 0.5f);
}

void playerLight(const Player& player, float (&rgb)[3])
{
	const auto& self = SPACE_PLAYER_SELF_LIGHT;
	const float base = ambientGain() + self.energy;
	const auto beam = lighting::waterBeamColor(player.x, player.y + self.y, self.mask);
	for (int i = 0; i < 3; ++i)
		rgb[i] = base + beam.rgb[i];
}

u32 terrainVertex(int layer, int tileX, int tileY, float ambient, const StageLayer& map)
{
	const auto beam = lighting::waterBeamVertex(tileX, tileY, spaceTerrainMasks[layer]);
	constexpr float divisor = 255.0f * lighting::WATER_TERRAIN_TINT_SCALE;
	const u32 r = shadeByte((ambient + beam.rgb[0] * TERRAIN_POINT_DISPLAY_GAIN) * map.red / divisor);
	const u32 g = shadeByte((ambient + beam.rgb[1] * TERRAIN_POINT_DISPLAY_GAIN) * map.green / divisor);
	const u32 b = shadeByte((ambient + beam.rgb[2] * TERRAIN_POINT_DISPLAY_GAIN) * map.blue / divisor);
	return (r << 16) | (g << 8) | b;
}

void updateDimming(float originX, float y, float dt)
{
	if (s_dimTime > 0.0f)
	{
		s_dimTime -= dt;
		if (s_dimTime <= 0.0f)
			s_restTime = SPACE_NORMAL_SECONDS;
	}
	else if (s_restTime > 0.0f)
		s_restTime -= dt;
	else if (originX > DIM_LEFT && originX < DIM_RIGHT && y < DIM_BOTTOM)
		s_dimTime = SPACE_DIM_SECONDS;

	const float target = s_dimTime > 0.0f ? DIM_ENERGY : SPACE_NORMAL_ENERGY;
	s_ambientEnergy += (target - s_ambientEnergy) * DIM_LERP;
}

}

float ambientGain()
{
	// Subtractive light can reduce the additive contribution even above energy 1.
	return gameState.lightsEnabled ? 1.0f - s_ambientEnergy : 1.0f;
}

float terrainAmbientGain()
{
	const float ambient = ambientGain();
	return ambient > 0.0f ? ambient * TERRAIN_AMBIENT_DISPLAY_GAIN : ambient;
}

u32 scaledLightTint(float red, float green, float blue)
{
	constexpr float scale = lighting::WATER_TERRAIN_TINT_SCALE;
	return C2D_Color32(shadeByte(red / scale), shadeByte(green / scale), shadeByte(blue / scale), 255);
}

void start()
{
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(spaceCameraZones, sizeof(spaceCameraZones) / sizeof(*spaceCameraZones));
	s_introSeen = false;
}

void reset(Player& player, int checkpoint, int warp)
{
	s_crossing = {};
	s_life = { SPACE_EXTRA_LIFE, 0, 0 };
	s_dimTime = s_restTime = 0.0f;
	s_ambientEnergy = SPACE_NORMAL_ENERGY;
	s_finalCheckpoint = checkpoint == FINAL_CHECKPOINT;
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& placement = spaceDoors[i];
		// Godot's checkpoint_door() starts the matching door closed and locked.
		const bool checkpointDoor = checkpoint > 0 && placement.checkpoint == checkpoint;
		const bool bossWarp = placement.checkpoint == 0 && warp == FINAL_CHECKPOINT + 1;
		s_doors[i] = { false, checkpointDoor || bossWarp, { placement.idle, 0, 0 } };
	}
	syncDoorSolids();
	const auto& wall = SPACE_NO_CLIMB_WALL;
	propsSetExtraSolid(DOOR_COUNT, true, wall.left, wall.top, wall.right, wall.bottom, false);
	ladderBind(spaceLadders, sizeof(spaceLadders) / sizeof(*spaceLadders), true);
	const auto& target = gameflow::SPACE_WARP_TARGETS[warp >= 0 ? warp : checkpoint];
	playerResetAt(&player, target.x, target.y);
	resetBackground();
}

void afterReset(int checkpoint, int)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const auto& chip : spaceChips)
		collectiblesSpawn(COLLECTIBLE_CHIP, chip.id, chip.x, chip.y);
	for (const auto& pickup : spacePickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	s_introPlaying = false;
	// space_level.gd starts the dialogue after 2 s. introReadyTimer is the separate READY path.
	constexpr int INTRO_DIALOG_DELAY_TICKS = 120;
	s_introDelay = checkpoint == 0 && !s_introSeen && !gameStateBossDefeated(MAV_SPACE) ? INTRO_DIALOG_DELAY_TICKS : 0;
	audioSetBgm(SPACE_BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	if (checkpoint < 0 || checkpoint >= FINAL_CHECKPOINT ||
	    player.x - SPACE_PLAYER_ORIGIN_X < spaceCheckpointLimits[checkpoint])
		return false;
	s_finalCheckpoint = checkpoint + 1 == FINAL_CHECKPOINT;
	if (s_finalCheckpoint)
		s_ambientEnergy = SPACE_NORMAL_ENERGY;
	return true;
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
	{
		dialogStart(spaceIntroLines, sizeof(spaceIntroLines) / sizeof(*spaceIntroLines));
		s_introPlaying = true;
	}
	if (worldFrozen)
		return;
	if (s_introPlaying && dialogFinished())
	{
		s_introPlaying = false;
		s_introSeen = true;
	}
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		auto& door = s_doors[i];
		const auto& placement = spaceDoors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&](bool open) { animPlay(door.anim, open ? placement.open : placement.close); },
		                  [&] { animAdvance(door.anim, spaceAnims, spaceAnimSteps); });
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
		if (s_doors[i].solid())
			bossDoorConstrain(player, spaceDoors[i].door.x, spaceDoors[i].solid);
}

void updateAmbient(const Player& player, float dt, bool duringRespawn)
{
	if (!duringRespawn && freezePlayer())
		return;
	if (!s_finalCheckpoint)
		updateDimming(player.x - SPACE_PLAYER_ORIGIN_X, player.y, dt);
	advanceBackground(dt);
	animAdvance(s_life, spaceAnims, spaceAnimSteps);
}

void drawDoors(float offsetX, float offsetY)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& door = spaceDoors[i];
		if (!enemyNearView(door.x, door.y, 32.0f))
			continue;
		const C2D_Image image = animImage(s_doors[i].anim);
		if (image.subtex)
			C2D_DrawImageAtRotated(image, std::round(door.x + offsetX), std::round(door.y + offsetY), 0.0f, 0.0f);
	}
}

void drawPickups(const C2D_Image* images, float offsetX, float offsetY)
{
	pickupsDrawPlaced(images, animImage(s_life), offsetX, offsetY);
}

void drawPodShell(C2D_Image image, const C2D_DrawParams& params, int glowFrame)
{
	const float left = params.pos.x - params.center.x, top = params.pos.y - params.center.y;
	if (left >= VIEW_RIGHT || left + params.pos.w <= VIEW_X ||
	    top >= VIEW_BOTTOM || top + params.pos.h <= VIEW_Y)
		return;
	if (!lighting::waterLightsActive())
	{
		C2D_DrawImage(image, &params, nullptr);
		return;
	}
	const float podX = SPACE_POD_X + VIEW_X - gameview::camPixelX;
	const float podY = SPACE_POD_Y + VIEW_Y - gameview::camPixelY;
	const float ambient = ambientGain();
	const auto& glow = spacePodGlowLights[glowFrame];
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	waterstage::drawLitSprite<5>(image, params, [&](float x, float y) {
		lighting::BeamColor light = {};
		addSpriteLight(light, spacePodSelfLight, x - podX, y - podY, SPACE_POD_LIGHT_MASK);
		addSpriteLight(light, glow, x - podX, y - podY, SPACE_POD_LIGHT_MASK);
		return spriteLightTint(light, ambient);
	});
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

void submitLights()
{
	if (!lighting::waterLightsActive())
		return;
	using namespace gameview;
	for (const auto& light : spaceLights)
	{
		const float radius = light.cullRadius;
		const unsigned mask = light.mask & (TERRAIN_MASK | SPACE_PLAYER_SELF_LIGHT.mask);
		if (!mask ||
		    light.x + radius < camPixelX || light.x - radius > camPixelX + VIEW_WIDTH ||
		    light.y + radius < camPixelY || light.y - radius > camPixelY + VIEW_HEIGHT)
			continue;
		lighting::addWaterLight(light.x, light.y, light.rx, light.ry, light.angle, light.rgb,
		                        mask, spaceLightSamples[light.gradient],
		                        SPACE_LIGHT_GRADIENT_SIZE, SPACE_LIGHT_GRADIENT_SIZE);
	}
	s_lightTileX = static_cast<int>(std::floor(float(camPixelX) / STAGE_TILE_SIZE));
	s_lightTileY = static_cast<int>(std::floor(float(camPixelY) / STAGE_TILE_SIZE));
	const Stage& map = *stageGet();
	const float ambient = terrainAmbientGain();
	for (int layer = 0; layer < TERRAIN_LAYERS; ++layer)
		for (int y = 0; y < LIGHT_ROWS; ++y)
			for (int x = 0; x < LIGHT_COLUMNS; ++x)
				s_terrainTints[layer][y][x] = terrainVertex(layer, s_lightTileX + x, s_lightTileY + y,
				                                          ambient, map.layers[layer]);
}

void terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4])
{
	const int x = tileX - s_lightTileX, y = tileY - s_lightTileY;
	const auto& cache = s_terrainTints[layer];
	corners[0] = cache[y][x];
	corners[1] = cache[y][x + 1];
	corners[2] = cache[y + 1][x];
	corners[3] = cache[y + 1][x + 1];
}

u32 playerLightTint(const Player& player)
{
	float rgb[3];
	playerLight(player, rgb);
	return scaledLightTint(rgb[0], rgb[1], rgb[2]);
}

u8 playerShade(const Player& player)
{
	if (!gameState.lightsEnabled)
		return 0;
	float rgb[3];
	playerLight(player, rgb);
	return shadeByte(1.0f - (rgb[0] + rgb[1] + rgb[2]) / 3.0f);
}

}
