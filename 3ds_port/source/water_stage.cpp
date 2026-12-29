#include "water_stage.h"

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
#include "player_zero_sprites.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_intro_dialog.h"
#include "water_dialog.h"
#include "water_gimmicks.h"
#include "water_internal.h"
#include "water_lights.h"
#include "water_lit_sprite.h"
#include "water_progression.h"
#include "weapons.h"
#include "weapons_zero.h"

namespace waterstage {
namespace {

constexpr int INTRO_DELAY_TICKS = 120;
constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr int FINAL_CHECKPOINT = sizeof(waterCheckpoints) / sizeof(*waterCheckpoints);
constexpr int DOOR_COUNT = sizeof(waterDoors) / sizeof(*waterDoors);
constexpr int LIGHT_COLUMNS = (VIEW_WIDTH + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int LIGHT_ROWS = (VIEW_HEIGHT + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr float FULL_TURN = 6.283185307f;
// Display compensation for the dark cave on Old 3DS. Keep the warm rock
// highlights while reducing the cyan cast visible on the metal and water.
constexpr float DARK_TERRAIN_RGB[] = { 0.68f, 0.55f, 0.44f };
constexpr float DARK_CAVE_GAIN = 0.60f * 0.85f;
constexpr float DARK_PLAYER_GAIN = 0.85f;

struct Door
{
	bool open, passed;
	SpriteAnim anim;

	bool solid() const { return bossDoorSolid(open, anim.frame); }
};

Door s_doors[DOOR_COUNT];
BossDoorCrossing s_crossing;
StageIntroDialog s_introDialog(waterIntroLines);
bool s_finalCheckpoint;
float s_chargePhase;
bool s_chargeLightActive;
float s_chargeChannels[3];
float s_chargeLightX, s_chargeLightY;
float s_headLightEnergy;
int s_headLightTicks;
bool s_headLightRising;
struct TerrainTint { u32 frame; u32 rgb; };
TerrainTint s_terrainTints[WATER_TERRAIN_RECEIVERS][LIGHT_ROWS][LIGHT_COLUMNS];
int s_lightTileX, s_lightTileY;
u32 s_lightFrame;

void syncDoorSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const collision::Rect& box = waterDoors[i].solid;
		propsSetExtraSolid(i, s_doors[i].solid(), box.left, box.top, box.right, box.bottom);
	}
}

bool insideDarkLight(float x, float y)
{
	const WorldRect& bounds = WATER_DARK_LIGHT_BOUNDS;
	return x >= bounds.left && x < bounds.right && y >= bounds.top && y < bounds.bottom;
}

// Fade the display correction across the entrance to Godot's DarkLight gradient.
constexpr float DARK_ENTRY_START_Y = WATER_DARK_LIGHT_BOUNDS.top - 144.0f;
constexpr float DARK_ENTRY_END_Y = WATER_DARK_LIGHT_BOUNDS.top + 112.0f;

float darkDisplayEntry(float y)
{
	const float amount = (y - DARK_ENTRY_START_Y) / (DARK_ENTRY_END_Y - DARK_ENTRY_START_Y);
	return std::max(0.0f, std::min(1.0f, amount));
}

float darkDisplayAmount(float x, float y)
{
	const WorldRect& bounds = WATER_DARK_LIGHT_BOUNDS;
	return x >= bounds.left && x < bounds.right && y < bounds.bottom ? darkDisplayEntry(y) : 0.0f;
}

float darkenBaseLight(float base, float amount, float gain)
{
	return base - std::max(0.0f, base) * amount * (1.0f - gain);
}

float darknessAt(float x, float y)
{
	if (!insideDarkLight(x, y))
		return 0.0f;
	const WorldRect& bounds = WATER_DARK_LIGHT_BOUNDS;
	const int last = sizeof(waterDarkLightProfile) - 1;
	const float sample = (y - bounds.top) * last / (bounds.bottom - bounds.top);
	const int index = std::min(static_cast<int>(sample), last - 1);
	return (waterDarkLightProfile[index] + (sample - index) *
	        (waterDarkLightProfile[index + 1] - waterDarkLightProfile[index])) / 255.0f;
}

u8 colorByte(float value)
{
	return static_cast<u8>(std::max(0.0f, std::min(value, 1.0f)) * 255.0f + 0.5f);
}

float roundLightSample(float dx, float dy, float radius = WATER_CHARGE_LIGHT_RADIUS)
{
	if (dx < -radius || dx >= radius || dy < -radius || dy >= radius)
		return 0.0f;
	const int size = WATER_CHARGE_LIGHT_TEXTURE_SIZE;
	const float scale = size / (2.0f * radius);
	const int x = std::min(static_cast<int>((dx + radius) * scale), size - 1);
	const int y = std::min(static_cast<int>((dy + radius) * scale), size - 1);
	return waterChargeLightGradient[y * size + x] / 255.0f;
}

int terrainLightIndex(int tileX, int tileY)
{
	const int x = tileX - WATER_LIGHT_TILE_X, y = tileY - WATER_LIGHT_TILE_Y;
	if (x < 0 || x > WATER_LIGHT_TILE_WIDTH || y < 0 || y > WATER_LIGHT_TILE_HEIGHT)
		return -1;
	return y * (WATER_LIGHT_TILE_WIDTH + 1) + x;
}

u32 litTerrainVertex(int layer, int tileX, int tileY)
{
	const int index = terrainLightIndex(tileX, tileY);
	const u32 baked = index < 0 ? WATER_AMBIENT_TERRAIN : waterTerrainLight[index];
	const float charge = s_chargeLightActive && waterChargeLightLayers[layer] ?
		roundLightSample(tileX * STAGE_TILE_SIZE - s_chargeLightX, tileY * STAGE_TILE_SIZE - s_chargeLightY) : 0.0f;
	const auto* shot = busterTerrainVertex(layer, tileX, tileY);
	const auto beam = lighting::waterBeamVertex(tileX, tileY, waterTerrainMasks[layer]);
	const float dark = darkDisplayAmount(tileX * STAGE_TILE_SIZE, tileY * STAGE_TILE_SIZE);
	u32 color = 0;
	for (int channel = 0; channel < 3; ++channel)
	{
		const int fixed = (baked >> (20 - 10 * channel)) & 1023;
		const float base = darkenBaseLight(float(fixed - WATER_LIGHT_FIXED_SCALE) / WATER_LIGHT_FIXED_SCALE,
		                                   dark, DARK_TERRAIN_RGB[channel]);
		const float added = charge * s_chargeChannels[channel] + (shot ? shot->rgb[channel] : 0.0f) + beam.rgb[channel];
		const float modulation = waterTerrainModulation[layer][channel];
		color = (color << 8) | colorByte((base + added) * modulation / lighting::WATER_TERRAIN_TINT_SCALE);
	}
	return color;
}

u32 terrainVertex(int layer, int tileX, int tileY)
{
	const int x = tileX - s_lightTileX, y = tileY - s_lightTileY;
	if (x < 0 || x >= LIGHT_COLUMNS || y < 0 || y >= LIGHT_ROWS)
		return litTerrainVertex(layer, tileX, tileY);
	auto& entry = s_terrainTints[waterTerrainReceivers[layer]][y][x];
	if (entry.frame != s_lightFrame)
	{
		entry.frame = s_lightFrame;
		entry.rgb = litTerrainVertex(layer, tileX, tileY);
	}
	return entry.rgb;
}

u32 chipLightColor(float x, float y, float centerX, float centerY)
{
	const float shadow = darknessAt(x, y);
	const float selfLight = WATER_CHIP_LIGHT_ENERGY * roundLightSample(x - centerX, y - centerY, WATER_CHIP_LIGHT_RADIUS);
	const float base = ambientLight() - shadow + selfLight;
	const float charge = s_chargeLightActive ? roundLightSample(x - s_chargeLightX, y - s_chargeLightY) : 0.0f;
	const auto shot = busterSpriteLight(x, y);
	const auto beam = lighting::waterBeamColor(x, y, WATER_CHIP_LIGHT_MASK);
	return C2D_Color32(colorByte(base + charge * s_chargeChannels[0] + shot.rgb[0] + beam.rgb[0]),
	                   colorByte(base + charge * s_chargeChannels[1] + shot.rgb[1] + beam.rgb[1]),
	                   colorByte(base + charge * s_chargeChannels[2] + shot.rgb[2] + beam.rgb[2]), 255);
}

void drawLitChip(C2D_Image image, float x, float y, float offsetX, float offsetY)
{
	const Tex3DS_SubTexture& tex = *image.subtex;
	const int halfWidth = tex.width / 2, halfHeight = tex.height / 2;
	const float left = std::round(x + offsetX - halfWidth), top = std::round(y + offsetY - halfHeight);
	const float du = (tex.right - tex.left) * 0.5f, dv = (tex.top - tex.bottom) * 0.5f;
	u32 lights[3][3];
	for (int row = 0; row < 3; ++row)
		for (int column = 0; column < 3; ++column)
			lights[row][column] = chipLightColor(left - offsetX + column * halfWidth,
			                                  top - offsetY + row * halfHeight, x, y);
	for (int row = 0; row < 2; ++row)
	{
		for (int column = 0; column < 2; ++column)
		{
			const Tex3DS_SubTexture quadrant = { static_cast<u16>(halfWidth), static_cast<u16>(halfHeight),
				tex.left + column * du, tex.top - row * dv, tex.left + (column + 1) * du, tex.top - (row + 1) * dv };
			C2D_ImageTint tint;
			C2D_SetImageTint(&tint, C2D_TopLeft, lights[row][column], 1.0f);
			C2D_SetImageTint(&tint, C2D_TopRight, lights[row][column + 1], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotLeft, lights[row + 1][column], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotRight, lights[row + 1][column + 1], 1.0f);
			C2D_DrawImageAt({ image.tex, &quadrant }, left + column * halfWidth, top + row * halfHeight, 0.0f, &tint);
		}
	}
}

int chargeLevel(const Player& player)
{
	return player.hp > 0 && gameState.currentWeapon == WEAPON_BUSTER ? weaponsChargeLevel() : 0;
}

}

void start()
{
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(waterCameraZones, sizeof(waterCameraZones) / sizeof(*waterCameraZones));
	s_introDialog.reset();
}

void reset(Player& player, int checkpoint, int warp)
{
	s_crossing = {};
	s_chargePhase = 0.0f;
	s_chargeLightActive = false;
	s_headLightEnergy = WATER_HEAD_LIGHT_START;
	s_headLightTicks = 0;
	s_headLightRising = true;
	s_finalCheckpoint = checkpoint == FINAL_CHECKPOINT;
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		// checkpoint_door() in Godot restores the closed collider and prevents reopening.
		const bool passed = (i == WATER_MID_DOOR && (checkpoint == 2 || checkpoint == 3)) ||
		                    (i == WATER_APPROACH_DOOR && s_finalCheckpoint);
		s_doors[i] = { false, passed, { waterDoors[i].idle, 0, 0 } };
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
	s_introDialog.schedule(checkpoint == 0 && !gameStateBossDefeated(MAV_WATER), INTRO_DELAY_TICKS);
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
			if (s_finalCheckpoint)
				water::gimmicks::freeShip();
			return true;
	}
	return false;
}

bool freezePlayer()
{
	return s_introDialog.waiting() || dialogActive();
}

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void updateDoors(Player& player, bool worldFrozen)
{
	s_introDialog.update();
	if (worldFrozen)
		return;
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		Door& door = s_doors[i];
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

void updateAmbient(const Player& player, float dt, bool duringRespawn)
{
	if (duringRespawn || !freezePlayer())
	{
		advanceBackground(player, dt, s_finalCheckpoint);
		if (chargeLevel(player) > 0)
			s_chargePhase = std::fmod(s_chargePhase + dt * WATER_CHARGE_LIGHT_SPEED, FULL_TURN);
		if (++s_headLightTicks == WATER_HEAD_LIGHT_TICKS)
		{
			s_headLightTicks = 0;
			if (s_headLightEnergy < WATER_HEAD_LIGHT_MIN)
				s_headLightRising = true;
			else if (s_headLightEnergy > WATER_HEAD_LIGHT_MAX)
				s_headLightRising = false;
			s_headLightEnergy += s_headLightRising ? WATER_HEAD_LIGHT_STEP : -WATER_HEAD_LIGHT_STEP;
		}
	}
}

void prepareMovingLights(const Player& player)
{
	lighting::beginWaterLights();
	s_lightTileX = static_cast<int>(std::floor(float(gameview::camPixelX) / STAGE_TILE_SIZE));
	s_lightTileY = static_cast<int>(std::floor(float(gameview::camPixelY) / STAGE_TILE_SIZE));
	if (++s_lightFrame == 0)
	{
		for (auto& receiver : s_terrainTints)
			for (auto& row : receiver)
				for (auto& entry : row)
					entry.frame = 0;
		++s_lightFrame;
	}
	if (lighting::waterLightsActive())
	{
		for (const auto& light : waterWorldLights)
			lighting::addWaterLight(light.x, light.y, light.rx, light.ry, light.angle, light.rgb,
			                        light.mask, waterWorldGradient, WATER_WORLD_LIGHT_SIZE, WATER_WORLD_LIGHT_SIZE);
		for (const auto& light : waterSunLights)
			lighting::addWaterLight(light.x, light.y, light.rx, light.ry, light.angle, light.rgb,
			                        light.mask, waterSunGradient, 1, sizeof(waterSunGradient));
	}
	prepareBusterLights();
	s_chargeLightActive = false;
	const int level = chargeLevel(player);
	if (!gameState.lightsEnabled || level <= 0 || (player.invulnTimer / 4) % 2 != 0)
		return;

	const bool zero = gameStateIsZeroActive();
	const float pulse = zero ? weaponsZero::chargePulse() : (std::sin(s_chargePhase) + 1.0f) * 0.5f;
	const float energy = WATER_CHARGE_LIGHT_MIN + pulse * (WATER_CHARGE_LIGHT_MAX - WATER_CHARGE_LIGHT_MIN);
	const u32 rgb = waterChargeLightColors[level - 1];
	s_chargeChannels[0] = (rgb >> 16) * energy / 255.0f;
	s_chargeChannels[1] = ((rgb >> 8) & 255) * energy / 255.0f;
	s_chargeChannels[2] = (rgb & 255) * energy / 255.0f;

	s_chargeLightX = std::round(player.x + (zero ? 0.0f : WATER_CHARGE_LIGHT_X));
	s_chargeLightY = std::round(player.y + (zero ? zeroSprites::spriteY() + 13.0f : WATER_CHARGE_LIGHT_Y));
	s_chargeLightActive = true;
}

bool terrainLightsVisible()
{
	return gameState.lightsEnabled;
}

float ambientLight()
{
	return gameState.lightsEnabled ? 1.0f - WATER_AMBIENT_ENERGY : 1.0f;
}

void drawCollectibles(const C2D_Image* images, float offsetX, float offsetY)
{
	if (!terrainLightsVisible())
	{
		collectiblesDraw(images, offsetX, offsetY);
		return;
	}
	C2D_Flush();
	C2D_SetTintMode(C2D_TintMult);
	collectiblesDraw(images, offsetX, offsetY, drawLitChip);
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

bool terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4])
{
	if (!terrainLightsVisible())
		return false;
	for (int corner = 0; corner < 4; ++corner)
		corners[corner] = terrainVertex(layer, tileX + corner % 2, tileY + corner / 2);
	return true;
}

u8 playerShade(const Player& player)
{
	const float y = player.y + WATER_PLAYER_LIGHT_Y;
	if (!gameState.lightsEnabled)
		return 0;
	// SelfLight only reaches sprites on X's light mask in Godot.
	const float base = ambientLight() - darknessAt(player.x, y) + WATER_PLAYER_LIGHT_ENERGY;
	return colorByte(1.0f - darkenBaseLight(base, darkDisplayAmount(player.x, y), DARK_PLAYER_GAIN));
}

u32 playerLightTint(const Player& player)
{
	const float y = player.y + WATER_PLAYER_LIGHT_Y;
	const auto beam = lighting::waterBeamColor(player.x, y, WATER_PLAYER_LIGHT_MASK);
	const bool buster = gameState.currentWeapon == WEAPON_BUSTER;
	if (!buster && !beam.visible())
		return 0;
	const auto shot = buster ? busterSpriteLight(player.x, y) : BusterLightColor{};
	if (!s_chargeLightActive && !shot.visible() && !beam.visible())
		return 0;
	const float base = darkenBaseLight(ambientLight() - darknessAt(player.x, y) + WATER_PLAYER_LIGHT_ENERGY,
	                                  darkDisplayAmount(player.x, y), DARK_PLAYER_GAIN);
	const bool zero = gameStateIsZeroActive();
	const float dx = zero ? player.x - s_chargeLightX : -WATER_CHARGE_LIGHT_X;
	const float dy = zero ? y - s_chargeLightY : WATER_PLAYER_LIGHT_Y - WATER_CHARGE_LIGHT_Y;
	const float charge = s_chargeLightActive ? roundLightSample(dx, dy) : 0.0f;
	return C2D_Color32(colorByte(base + charge * s_chargeChannels[0] + shot.rgb[0] + beam.rgb[0]),
	                   colorByte(base + charge * s_chargeChannels[1] + shot.rgb[1] + beam.rgb[1]),
	                   colorByte(base + charge * s_chargeChannels[2] + shot.rgb[2] + beam.rgb[2]), 255);
}

static u32 playerLightVertex(const Player& player, float x, float y, bool idle)
{
	const float dx = x - player.x, dy = y - player.y;
	const float self = WATER_PLAYER_LIGHT_ENERGY *
	                   roundLightSample(dx, dy - WATER_PLAYER_LIGHT_Y, WATER_PLAYER_LIGHT_RADIUS);
	const float head = idle ? s_headLightEnergy *
	                   roundLightSample(dx - WATER_HEAD_LIGHT_X * player.facing,
	                                    dy - WATER_HEAD_LIGHT_Y, WATER_HEAD_LIGHT_RADIUS) : 0.0f;
	const float base = ambientLight() - darknessAt(x, y) + self;
	const float charge = s_chargeLightActive ? roundLightSample(x - s_chargeLightX, y - s_chargeLightY) : 0.0f;
	const auto shot = busterSpriteLight(x, y);
	const auto beam = lighting::waterBeamColor(x, y, WATER_PLAYER_LIGHT_MASK);
	const float dark = darkDisplayAmount(x, y);
	u8 rgb[3];
	for (int c = 0; c < 3; ++c)
	{
		const float staticLight = darkenBaseLight(base + head * WATER_HEAD_LIGHT_RGB[c], dark, DARK_PLAYER_GAIN);
		const float value = staticLight + charge * s_chargeChannels[c] + shot.rgb[c] + beam.rgb[c];
		rgb[c] = colorByte(value / lighting::WATER_TERRAIN_TINT_SCALE);
	}
	return C2D_Color32(rgb[0], rgb[1], rgb[2], 255);
}

void drawLitPlayerPart(C2D_Image image, const C2D_DrawParams& params, const Player& player, bool idle)
{
	drawLitSprite<3>(image, params, [&](float x, float y) {
		return playerLightVertex(player, x - VIEW_X + gameview::camPixelX, y - VIEW_Y + gameview::camPixelY, idle);
	});
}

float enemyAmbientLight(float x, float y)
{
	return darkenBaseLight(ambientLight() - darknessAt(x, y), darkDisplayAmount(x, y), DARK_PLAYER_GAIN);
}

u8 caveBackgroundShade(float x, float y)
{
	if (!gameState.lightsEnabled)
		return colorByte(1.0f / WATER_CAVE_TEXTURE_GAIN);
	const float base = ambientLight() + WATER_CAVE_LIGHT_ENERGY - darknessAt(x, y);
	const float beam = lighting::waterBeamColor(x, y, WATER_CAVE_LIGHT_MASK).rgb[0];
	return colorByte((darkenBaseLight(base, darkDisplayAmount(x, y), DARK_CAVE_GAIN) + beam) / WATER_CAVE_TEXTURE_GAIN);
}

const WorldRect& darknessBounds()
{
	return WATER_DARK_LIGHT_BOUNDS;
}

static u32 waterTintColor(float blend, float alpha, float dark)
{
	u8 rgb[3];
	for (int c = 0; c < 3; ++c)
		rgb[c] = colorByte(blend * (waterScreenTint[c] + (waterDarkScreenTint[c] - waterScreenTint[c]) * dark));
	return C2D_Color32(rgb[0], rgb[1], rgb[2], colorByte(alpha));
}

static void drawWaterTintBand(float left, float top, float right, float bottom, u32 upper, u32 lower)
{
	if (left < right && top < bottom)
		C2D_DrawRectangle(VIEW_X + left - gameview::camPixelX, VIEW_Y + top - gameview::camPixelY, 0.0f,
		                  right - left, bottom - top, upper, upper, lower, lower);
}

void drawWaterTint()
{
	using namespace gameview;
	const auto& water = WATER_SCREEN_TINT_BOUNDS;
	const float left = std::max(water.left, float(camPixelX));
	const float right = std::min(water.right, float(camPixelX + VIEW_WIDTH));
	const float top = std::max(water.top, float(camPixelY));
	const float bottom = std::min(water.bottom, float(camPixelY + VIEW_HEIGHT));
	if (left >= right || top >= bottom)
		return;

	// The directional light acts on the output of the screen-reading shader.
	// Premultiply the contribution to implement ambient * mix(backdrop, tint, amount).
	const float ambient = ambientLight();
	const float blend = ambient * WATER_SCREEN_TINT_AMOUNT;
	const float alpha = 1.0f - ambient * (1.0f - WATER_SCREEN_TINT_AMOUNT);
	const u32 clear = waterTintColor(blend, alpha, 0.0f);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
	const auto& bounds = darknessBounds();
	const float darkLeft = std::max(left, bounds.left), darkRight = std::min(right, bounds.right);
	const float darkTop = std::max(top, DARK_ENTRY_START_Y);
	const float darkBottom = std::min(bottom, bounds.bottom);
	if (gameState.lightsEnabled && darkLeft < darkRight && darkTop < darkBottom)
	{
		const float entryEnd = std::max(darkTop, std::min(darkBottom, DARK_ENTRY_END_Y));
		const u32 dark = waterTintColor(blend, alpha, 1.0f);
		drawWaterTintBand(left, top, darkLeft, bottom, clear, clear);
		drawWaterTintBand(darkRight, top, right, bottom, clear, clear);
		drawWaterTintBand(darkLeft, top, darkRight, darkTop, clear, clear);
		drawWaterTintBand(darkLeft, darkTop, darkRight, entryEnd,
		                  waterTintColor(blend, alpha, darkDisplayEntry(darkTop)),
		                  waterTintColor(blend, alpha, darkDisplayEntry(entryEnd)));
		drawWaterTintBand(darkLeft, entryEnd, darkRight, darkBottom, dark, dark);
		drawWaterTintBand(darkLeft, darkBottom, darkRight, bottom, clear, clear);
	}
	else
		drawWaterTintBand(left, top, right, bottom, clear, clear);
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

}
