#include "desert_stage.h"

#include <algorithm>
#include <iterator>
#include <math.h>

#include "audio.h"
#include "audio_manifest.h"
#include "collectibles.h"
#include "desert_art.h"
#include "desert_dialog.h"
#include "desert_enemy_spawns.h"
#include "desert_lights.h"
#include "desert_progression.h"
#include "enemy_system.h"
#include "game_state.h"
#include "game_view.h"
#include "player_internal.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"
#include "stage_intro_dialog.h"

namespace desert {
namespace {

constexpr int INTRO_DELAY_TICKS = 120;
constexpr int DOOR_COUNT = sizeof(desertDoors) / sizeof(desertDoors[0]);
constexpr int ENTRANCE_WALL_SLOT = DOOR_COUNT + 1;
constexpr int CHECKPOINT_COUNT = sizeof(desertCheckpoints) / sizeof(desertCheckpoints[0]);
constexpr float DUST_LOW_DENSITY = 0.45f;
constexpr float DUST_HIGH_DENSITY = 0.70f;
constexpr float DUST_BUILD_TARGET = 0.80f;
constexpr float DUST_REST_TARGET = 0.15f;
constexpr float DUST_BUILD_SECONDS = 2.0f;
constexpr float DUST_REST_SECONDS = 3.0f;
constexpr float DUST_CLEAR_RATE = 0.10f; // desert_level.gd, opacity per second
constexpr float DUST_PARTICLE_CLEAR_RATE = 0.20f;
// The sky in the Godot clip approaches 70% of the source RGB as the veil clears.
constexpr float DUST_FADE_DEPTH = 96.0f;
constexpr float SECOND_DUST_END_X = 7240.0f;
constexpr float SECOND_DUST_MAX_Y = 350.0f;
constexpr float DUST_AMOUNT_RATE = 0.1f;
constexpr float DUST_AMOUNT_REST = 0.3f;
constexpr int DUST_LAYER_COUNT = sizeof(desertDustMaterials) / sizeof(desertDustMaterials[0]);
constexpr float DUST_CLOUD_DENSITY_GAIN = 1.5f;
constexpr float DUST_PARTICLE_LIMITS[] = { 8, 5, 8 };
static_assert(DUST_LAYER_COUNT == sizeof(DUST_PARTICLE_LIMITS) / sizeof(DUST_PARTICLE_LIMITS[0]),
              "each layer needs an Old 3DS particle budget");
constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr float FULL_TURN = 6.2831853f;
constexpr float HALF_DIAGONAL = 0.70710678f;
static_assert(DESERT_PLAYER_ORIGIN_X == PLAYER_GODOT_X_OFFSET, "Desert export uses the player node offset");

const EnemyDef* const NO_ENEMY_DEFS[ENEMY_TYPE_COUNT] = {};
const StageEnemySet NO_ENEMIES = { nullptr, 0, NO_ENEMY_DEFS, nullptr, nullptr, nullptr, nullptr,
                                 false, false, false, false, false, false, nullptr, 0.0f };

enum class DustZone { Off, First, Second };

struct Door
{
	bool open, passed;
	SpriteAnim anim;
};

Door s_doors[DOOR_COUNT];
BossDoorCrossing s_crossing;
SpriteAnim s_lifeAnim;
SpriteAnim s_monitorAnim;
float s_lampAngle;
StageIntroDialog s_introDialog(desertIntroLines);
DustZone s_suppressedDust;
bool s_firstDustEnabled, s_secondDustEnabled;
bool s_dustIncreasing;
float s_dustDensity, s_dustStrength, s_dustAmount;
float s_dustCredit[DUST_LAYER_COUNT];
unsigned s_grainRandom;

void syncDoorSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const collision::Rect& box = desertDoors[i].solid;
		const Door& door = s_doors[i];
		propsSetExtraSolid(i, bossDoorSolid(door.open, door.anim.frame), box.left, box.top, box.right, box.bottom);
	}
}

int doorAnim(const DesertDoorPlacement& door, bool open)
{
	if (door.mid)
		return open ? DESERT_MID_DOOR_OPEN : DESERT_MID_DOOR_CLOSED;
	return open ? DESERT_DOOR_OPEN : DESERT_DOOR_CLOSED;
}

DustZone dustZone(float bodyX, float feetY)
{
	constexpr float DUST_BOUNDARY_X = 2816.0f;
	const float x = bodyX - DESERT_PLAYER_ORIGIN_X;
	if (x < DUST_BOUNDARY_X)
		return DustZone::First;
	if (x > DUST_BOUNDARY_X && feetY < SECOND_DUST_MAX_Y)
		return DustZone::Second;
	return DustZone::Off;
}

float shadeFade(float start, float end, float position)
{
	const float t = fminf(1.0f, fmaxf(0.0f, (position - start) / (end - start)));
	return t * t * (3.0f - 2.0f * t);
}

float grainRandom()
{
	s_grainRandom = s_grainRandom * 1664525u + 1013904223u;
	return (float)(s_grainRandom >> 16) * (1.0f / 65536.0f);
}

void spawnDust(const DesertDustMaterial& layer, float left, float top, float visibleHeight)
{
	const float speed = lerpf(layer.speedMin, layer.speedMax, grainRandom());
	const float vy = speed * layer.spreadSin * (2.0f * grainRandom() - 1.0f);
	const float vx = -sqrtf(speed * speed - vy * vy);
	const float emissionHeight = fminf(visibleHeight * 2.0f, fmaxf(visibleHeight, layer.emissionHeight));
	// Work back from a random point and age in the view to seed each grain upwind.
	const float visibleX = left * layer.scrollX + VIEW_WIDTH * grainRandom();
	const float visibleY = top * layer.scrollY + visibleHeight * 0.5f + emissionHeight * (grainRandom() - 0.5f);
	const float age = layer.lifetime * lerpf(0.20f, 0.75f, grainRandom());
	const float x = visibleX - vx * age;
	const float y = visibleY - vy * age - 0.5f * layer.gravityY * age * age;
	vfxSpawnParticle(x, y, vx, vy, layer.gravityY, layer.lifetime, 0, 0, layer.style);
}

void updateSandGrains(float dt)
{
	const float left = cameraLeft();
	const float top = cameraTop();
	const float height = fminf(cameraBottom(), DESERT_DUST_BOUNDS.bottom) - top;
	if (height <= 0.0f)
		return;
	for (int i = 0; i < DUST_LAYER_COUNT; ++i)
	{
		const DesertDustMaterial& layer = desertDustMaterials[i];
		const float density = layer.particlesPerPixel * (layer.style == VfxParticleStyle::DustCloud
		                    ? DUST_CLOUD_DENSITY_GAIN : 1.0f);
		const float population = fminf(DUST_PARTICLE_LIMITS[i], density * VIEW_WIDTH * s_dustAmount);
		float& credit = s_dustCredit[i];
		credit += population * dt / layer.lifetime;
		if (credit >= 1.0f)
		{
			credit -= 1.0f;
			spawnDust(layer, left, top, height);
		}
	}
}

void updateDustDensity(bool stormActive, float dt)
{
	if (!stormActive)
	{
		s_dustIncreasing = false;
		s_dustDensity = fmaxf(0.0f, s_dustDensity - DUST_CLEAR_RATE * dt);
		s_dustAmount = fmaxf(0.0f, s_dustAmount - DUST_PARTICLE_CLEAR_RATE * dt);
		return;
	}

	if (s_dustDensity > DUST_HIGH_DENSITY)
		s_dustIncreasing = false;
	else if (s_dustDensity <= DUST_LOW_DENSITY)
		s_dustIncreasing = true;
	const float target = s_dustIncreasing ? DUST_BUILD_TARGET : DUST_REST_TARGET;
	const float seconds = s_dustIncreasing ? DUST_BUILD_SECONDS : DUST_REST_SECONDS;
	s_dustDensity += (target - s_dustDensity) * (dt / seconds);
	if (s_dustIncreasing)
		s_dustAmount = fminf(1.0f, s_dustAmount + DUST_AMOUNT_RATE * dt);
	else if (s_dustAmount > DUST_AMOUNT_REST)
		s_dustAmount = fmaxf(DUST_AMOUNT_REST, s_dustAmount - DUST_AMOUNT_RATE * dt);
}

void beginLightPass(GPU_BLENDFACTOR sourceFactor = GPU_SRC_ALPHA)
{
	C2D_Flush();
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, sourceFactor, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintMult);
}

void endLightPass()
{
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

bool visibleLightRegion(float x, float y, float extent)
{
	return x + extent > VIEW_X && x - extent < VIEW_RIGHT &&
	       y + extent > VIEW_Y && y - extent < VIEW_BOTTOM;
}

void beginBackWallLightPass()
{
	beginLightPass(GPU_DST_COLOR);
	C3D_DepthMap(true, 0.0f, BACK_WALL_LIGHT_DEPTH);
	C3D_DepthTest(true, GPU_EQUAL, GPU_WRITE_COLOR);
}

void endBackWallLightPass()
{
	endLightPass();
	C3D_DepthMap(true, -1.0f, 0.0f);
}

void drawMonitorLight(C2D_Image image, const DesertMonitor& monitor, float x, float y)
{
	const Tex3DS_SubTexture& source = *image.subtex;
	const float du = (source.right - source.left) / source.width;
	const float dv = (source.bottom - source.top) / source.height;
	for (int row = 0; row < DESERT_MONITOR_LIGHT_ROWS; ++row)
	{
		const int top = desertMonitorLightY[row], bottom = desertMonitorLightY[row + 1];
		for (int col = 0; col < DESERT_MONITOR_LIGHT_COLUMNS; ++col)
		{
			const int left = desertMonitorLightX[col], right = desertMonitorLightX[col + 1];
			const Tex3DS_SubTexture patch = {
				(u16)(right - left), (u16)(bottom - top),
				source.left + left * du, source.top + top * dv,
				source.left + right * du, source.top + bottom * dv,
			};
			C2D_ImageTint tint;
			C2D_SetImageTint(&tint, C2D_TopLeft, monitor.light[row][col], 1.0f);
			C2D_SetImageTint(&tint, C2D_TopRight, monitor.light[row][col + 1], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotLeft, monitor.light[row + 1][col], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotRight, monitor.light[row + 1][col + 1], 1.0f);
			C2D_DrawImageAt({ image.tex, &patch }, x + left, y + top, 0.0f, &tint);
		}
	}
}

} // namespace

void start()
{
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(desertCameraZones, sizeof(desertCameraZones) / sizeof(desertCameraZones[0]));
	enemySystemBind(NO_ENEMIES, false);
	s_introDialog.reset();
}

void reset(Player& player, int checkpoint)
{
	const DesertCheckpoint* point = checkpoint > 0 ? &desertCheckpoints[checkpoint - 1] : nullptr;
	s_crossing = {};
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const DesertDoorPlacement& placement = desertDoors[i];
		const int clip = placement.mid ? DESERT_MID_DOOR_DEFAULT : DESERT_DOOR_DEFAULT;
		// The checkpoint starts on the far side of a closed, already crossed shutter.
		s_doors[i] = { false, point && i <= point->checkpointDoor, { clip, 0, 0 } };
	}
	syncDoorSolids();
	const WorldRect& wall = DESERT_GALLERY_WALL;
	propsSetExtraSolid(DOOR_COUNT, true, wall.left, wall.top, wall.right, wall.bottom);
	const WorldRect& entrance = DESERT_ENTRANCE_WALL;
	propsSetExtraSolid(ENTRANCE_WALL_SLOT, true, entrance.left, entrance.top, entrance.right, entrance.bottom, false);
	ladderBind(desertLadders, sizeof(desertLadders) / sizeof(desertLadders[0]), true);
	playerResetAt(&player, point ? point->x : DESERT_SPAWN_X, point ? point->y : DESERT_SPAWN_Y);
}

void afterReset(int checkpoint)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const DesertChip& chip : desertChips)
		collectiblesSpawn(COLLECTIBLE_CHIP, chip.id, chip.x, chip.y);
	collectiblesSpawn(COLLECTIBLE_HEART, MAV_DESERT, DESERT_HEART_X, DESERT_HEART_Y);
	for (const DesertPickup& pickup : desertPickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	s_lifeAnim = { DESERT_LIFE_FLASHING, 0, 0 };
	s_monitorAnim = { DESERT_MONITOR, 0, 0 };
	s_lampAngle = 0.0f;
	// desert_level.gd clears DustStorm on checkpoint entry.
	s_dustDensity = checkpoint == 0 ? DESERT_DUST_INITIAL_DENSITY : 0.0f;
	s_dustAmount = checkpoint == 0 ? DESERT_DUST_INITIAL_AMOUNT : 0.0f;
	s_dustStrength = 0.0f;
	s_dustIncreasing = true;
	s_firstDustEnabled = checkpoint == 0;
	s_secondDustEnabled = checkpoint < CHECKPOINT_COUNT;
	for (float& credit : s_dustCredit)
		credit = 1.0f;
	s_grainRandom = 1;
	s_suppressedDust = DustZone::Off;
	if (checkpoint > 0)
	{
		const DesertCheckpoint& point = desertCheckpoints[checkpoint - 1];
		s_suppressedDust = dustZone(point.x, point.y);
	}
	s_introDialog.schedule(checkpoint == 0 && !gameStateBossDefeated(MAV_DESERT), INTRO_DELAY_TICKS);
	audioSetBgm(DESERT_BGM_TRACK);
}

void onSandStormerDied()
{
	if (s_firstDustEnabled)
		s_firstDustEnabled = false;
	else
		s_secondDustEnabled = false;
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	return checkpoint < CHECKPOINT_COUNT && player.x - DESERT_PLAYER_ORIGIN_X >= desertCheckpoints[checkpoint].triggerX;
}

bool freezePlayer()
{
	return s_introDialog.waiting() || dialogActive();
}

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void updatePrePlayer(Player& player, bool worldFrozen)
{
	s_introDialog.update();
	if (worldFrozen)
		return;
	animAdvance(s_monitorAnim, desertAnims, desertAnimSteps, DESERT_MONITOR_TICKS_PER_STEP);
	s_lampAngle += DESERT_SPINNING_LAMP_SPEED * STEP_TIME;
	if (s_lampAngle >= FULL_TURN)
		s_lampAngle -= FULL_TURN;

	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		Door& door = s_doors[i];
		const DesertDoorPlacement& placement = desertDoors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&door, &placement](bool open) { animPlay(door.anim, doorAnim(placement, open)); },
		                  [&door] { animAdvance(door.anim, desertAnims, desertAnimSteps); });
	}
	syncDoorSolids();
}

void constrainPlayer(Player& player)
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const Door& door = s_doors[i];
		if (bossDoorSolid(door.open, door.anim.frame))
			bossDoorConstrain(player, desertDoors[i].door.x, desertDoors[i].solid);
	}
}

void walkThroughDoor(Player& player, int direction, float dt)
{
	// playerUpdate already advanced gravity for the locked frame. Sweep just
	// the horizontal door movement so X can step up without entering a tile.
	const float fallSpeed = player.vy;
	player.vx = direction * DOOR_WALK_SPEED;
	player.vy = 0.0f;
	moveAndCollide(&player, dt, player.onGround, player.y);
	player.vx = 0.0f;
	player.vy = player.onGround ? 0.0f : fallSpeed;
}

void updateAmbient(const Player& player, float dt)
{
	animAdvance(s_lifeAnim, desertAnims, desertAnimSteps);
	const DustZone zone = dustZone(player.x, player.y);
	if (player.x - DESERT_PLAYER_ORIGIN_X > SECOND_DUST_END_X)
		s_secondDustEnabled = false;
	if (zone != s_suppressedDust)
		s_suppressedDust = DustZone::Off;
	if (zone == DustZone::Off || zone == s_suppressedDust)
	{
		s_dustStrength = 0.0f;
		return;
	}
	const bool stormActive = zone == DustZone::First ? s_firstDustEnabled : s_secondDustEnabled;
	updateDustDensity(stormActive, dt);
	if (s_dustDensity <= 0.0f && s_dustAmount <= 0.0f)
	{
		s_dustStrength = 0.0f;
		return;
	}

	// Fade the entire view on the way down so the bottom edge of the scene's
	// ColorRect can never bisect the shaft or the player.
	const float base = zone == DustZone::First ? DESERT_DUST_BOUNDS.bottom : SECOND_DUST_MAX_Y;
	s_dustStrength = 1.0f - shadeFade(base - DUST_FADE_DEPTH, base, player.y);
	if (s_dustStrength > 0.0f && s_dustAmount > 0.0f)
		updateSandGrains(dt);
}

void drawMonitors(float offsetX, float offsetY, u8 brightness)
{
	const C2D_Image image = animImage(s_monitorAnim);
	if (!image.subtex)
		return;
	const float width = image.subtex->width, height = image.subtex->height;
	C2D_ImageTint shade;
	C2D_PlainImageTint(&shade, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
	for (const DesertMonitor& monitor : desertMonitors)
	{
		const float x = roundf(monitor.x + offsetX - width * 0.5f);
		const float y = roundf(monitor.y + offsetY - height * 0.5f);
		if (x >= VIEW_RIGHT || x + width <= VIEW_X || y >= VIEW_BOTTOM || y + height <= VIEW_Y)
			continue;
		if (brightness != 255)
			C2D_SetTintMode(C2D_TintMult);
		C2D_DrawImageAt(image, x, y, 0.0f, brightness == 255 ? nullptr : &shade);
		if (gameState.lightsEnabled)
		{
			beginLightPass();
			drawMonitorLight(image, monitor, x, y);
			endLightPass();
		}
		else if (brightness != 255)
			C2D_SetTintMode(C2D_TintSolid);
	}
}

void drawSpinningLampBeams(float offsetX, float offsetY)
{
	const C2D_Image mask = gameview::spotlight;
	if (!gameState.lightsEnabled || !mask.subtex)
		return;
	const float c = cosf(s_lampAngle), s = sinf(s_lampAngle);
	bool lightPass = false;
	for (const DesertLampCone& cone : desertLampCones)
	{
		const float dx = cone.x * c - cone.y * s + offsetX;
		const float dy = cone.x * s + cone.y * c + offsetY;
		const float extent = cone.size * HALF_DIAGONAL;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(cone.strength, cone.strength, cone.strength, 255), 1.0f);
		for (const DesertSpinningLamp& lamp : desertSpinningLamps)
		{
			const float x = lamp.x + dx, y = lamp.y + dy;
			if (!visibleLightRegion(x, y, extent))
				continue;
			if (!lightPass)
			{
				beginBackWallLightPass();
				lightPass = true;
			}
			C2D_DrawImageAtRotated(mask, x, y, 0.0f, s_lampAngle + cone.angle, &tint,
			                       cone.size / mask.subtex->width, cone.size / mask.subtex->height);
		}
	}
	if (lightPass)
		endBackWallLightPass();
}

void drawBackWallGlow(float x, float y, float radiusX, float radiusY, u32 color)
{
	const C2D_Image mask = gameview::radialLight;
	if (!gameState.lightsEnabled || !mask.subtex || x + radiusX <= VIEW_X || x - radiusX >= VIEW_RIGHT ||
	    y + radiusY <= VIEW_Y || y - radiusY >= VIEW_BOTTOM)
		return;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	beginBackWallLightPass();
	C2D_DrawImageAt(mask, x - radiusX, y - radiusY, 0.0f, &tint,
	                2.0f * radiusX / mask.subtex->width, 2.0f * radiusY / mask.subtex->height);
	endBackWallLightPass();
}

void drawSpinningLamps(float offsetX, float offsetY, u8 brightness, bool overMid)
{
	const C2D_Image fixture = artImage(DESERT_SPINNING_LAMP_RECT);
	if (!fixture.subtex)
		return;
	const float extent = fixture.subtex->width * HALF_DIAGONAL;
	C2D_ImageTint shade;
	C2D_PlainImageTint(&shade, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
	if (brightness != 255)
		C2D_SetTintMode(C2D_TintMult);
	for (const DesertSpinningLamp& lamp : desertSpinningLamps)
	{
		const float x = lamp.x + offsetX, y = lamp.y + offsetY;
		if (lamp.overMid == overMid && visibleLightRegion(x, y, extent))
			C2D_DrawImageAtRotated(fixture, x, y, 0.0f, s_lampAngle, brightness == 255 ? nullptr : &shade);
	}
	if (brightness != 255)
		C2D_SetTintMode(C2D_TintSolid);
}

void drawTileLights(int layer)
{
	const Stage* stage = stageGet();
	if (!stage || !gameState.lightsEnabled)
		return;
	// The three Godot layers affected by the two light masks.
	static const DesertTileLight* const begin[] = { desertBack2Lights, desertBackLights, desertMidLights };
	static const DesertTileLight* const end[] = { std::end(desertBack2Lights), std::end(desertBackLights),
	                                             std::end(desertMidLights) };
	const int group = layer == DESERT_MID_LAYER ? 2 : layer;
	const StageLayer& map = stage->layers[layer];
	const int viewLeft = gameview::camPixelX, viewTop = gameview::camPixelY;
	const DesertTileLight* light = std::lower_bound(begin[group], end[group], viewTop,
		[](const DesertTileLight& tile, int top) { return (tile.y + 1) * STAGE_TILE_SIZE <= top; });
	bool lightPass = false;
	for (; light != end[group] && light->y * STAGE_TILE_SIZE < viewTop + VIEW_HEIGHT; ++light)
	{
		const int x = light->x * STAGE_TILE_SIZE - viewLeft;
		if (x >= VIEW_WIDTH || x + STAGE_TILE_SIZE <= 0)
			continue;
		const int i = (light->y - stage->originY) * stage->width + light->x - stage->originX;
		const int number = map.grid[i];
		if (number == 0xFFFF)
			continue;
		if (!lightPass)
		{
			beginLightPass();
			lightPass = true;
		}
		C2D_ImageTint tint;
		C2D_SetImageTint(&tint, C2D_TopLeft, light->color[0], 1.0f);
		C2D_SetImageTint(&tint, C2D_TopRight, light->color[1], 1.0f);
		C2D_SetImageTint(&tint, C2D_BotLeft, light->color[2], 1.0f);
		C2D_SetImageTint(&tint, C2D_BotRight, light->color[3], 1.0f);
		C2D_DrawImageAt(stageTileImage(number), VIEW_X + x, VIEW_Y + light->y * STAGE_TILE_SIZE - viewTop,
		                0.0f, &tint);
	}
	if (lightPass)
		endLightPass();
}

void drawDoors(float offsetX, float offsetY, u8 brightness)
{
	C2D_ImageTint shade;
	C2D_PlainImageTint(&shade, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
	if (brightness != 255)
		C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const DesertDoorPlacement& door = desertDoors[i];
		if (!enemyNearView(door.door.x, door.y, 24.0f))
			continue;
		const C2D_Image image = animImage(s_doors[i].anim);
		if (image.subtex)
			C2D_DrawImageAt(image, roundf(door.door.x + offsetX - image.subtex->width * 0.5f),
			                roundf(door.y + offsetY - image.subtex->height * 0.5f), 0.0f,
			                brightness == 255 ? nullptr : &shade);
	}
	if (brightness != 255)
		C2D_SetTintMode(C2D_TintSolid);
}

void drawPlacedPickups(float offsetX, float offsetY)
{
	pickupsDrawPlaced(gameview::gameplayImages, animImage(s_lifeAnim), offsetX, offsetY);
}

float dustStrength()
{
	return s_dustStrength;
}

void drawDustStorm()
{
	if (s_dustStrength <= 0.0f)
		return;
	const u8 opacity = (u8)(255.0f * s_dustDensity + 0.5f);
	const float left = fmaxf(DESERT_DUST_BOUNDS.left, cameraLeft());
	const float top = fmaxf(DESERT_DUST_BOUNDS.top, cameraTop());
	const float right = fminf(DESERT_DUST_BOUNDS.right, cameraLeft() + VIEW_WIDTH);
	const float bottom = fminf(DESERT_DUST_BOUNDS.bottom, cameraTop() + VIEW_HEIGHT);
	if (opacity && right > left && bottom > top)
	{
		// Godot's AmbientLight also darkens the DustStorm ColorRect.
		const int brightness = 255 - ambientShade();
		const u32 color = C2D_Color32(DESERT_DUST_RGB[0] * brightness / 255,
		                              DESERT_DUST_RGB[1] * brightness / 255,
		                              DESERT_DUST_RGB[2] * brightness / 255, opacity);
		// DustStorm is a world-space ColorRect above all world sprites.
		C2D_Flush();
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
		               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
		gameview::drawRect(VIEW_X + left - cameraLeft(), VIEW_Y + top - cameraTop(),
		                   right - left, bottom - top, color);
		C2D_Flush();
		C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
	}
	// Keep the textured gusts legible through the storm.
	drawDustParticles(DustLayer::Middle);
	drawDustParticles(DustLayer::Near);
}

u8 ambientShade()
{
	return gameState.lightsEnabled ? (u8)(255.0f * DESERT_AMBIENT_SHADE + 0.5f) : 0;
}

u8 caveShade(const Player& player)
{
	const u8 ambient = ambientShade();
	if (!ambient)
		return 0;
	const float depth = player.x >= DESERT_CAVE_LEFT && player.x < DESERT_CAVE_RIGHT
	                  ? shadeFade(DESERT_CAVE_FADE_TOP, DESERT_CAVE_FADE_BOTTOM, player.y) : 0.0f;
	// The shaft keeps the stage's ambient darkening through its surface opening.
	const float exit = shadeFade(DESERT_SHAFT_EXIT_LEFT, DESERT_SHAFT_LEFT, player.x) *
	                   (1.0f - shadeFade(DESERT_CAVE_RIGHT, DESERT_SHAFT_EXIT_RIGHT, player.x));
	return (u8)(ambient * fmaxf(depth, exit) + 0.5f);
}

u8 sunlightBrightness(float x, float y, unsigned mask)
{
	if (!gameState.lightsEnabled)
		return 255;
	float gain = 1.0f - DESERT_AMBIENT_SHADE;
	for (const auto& sun : desertSuns)
	{
		if (!(sun.mask & mask) || fabsf(x - sun.x) >= sun.rx || fabsf(y - sun.y) >= sun.ry)
			continue;
		constexpr int samples = sizeof(desertSunGradient) / sizeof(desertSunGradient[0]);
		constexpr int last = samples - 1;
		const float sample = ((y - sun.y) / sun.ry + 1.0f) * 0.5f * samples - 0.5f;
		const float v = fminf(float(last), fmaxf(0.0f, sample));
		const int row = int(v);
		const float a = desertSunGradient[row];
		const float b = desertSunGradient[std::min(row + 1, last)];
		gain += sun.energy * (a + (b - a) * (v - row)) / 255.0f;
	}
	return u8(fminf(1.0f, gain) * 255.0f + 0.5f);
}

u8 terrainBrightnessAt(int layer, float x, float y)
{
	return sunlightBrightness(x, y, desertTerrainLightMasks[layer]);
}

void drawBackgroundLight()
{
	if (!gameState.lightsEnabled)
		return;
	const float left = cameraLeft();
	const float right = left + VIEW_WIDTH;
	constexpr int sunCount = sizeof(desertSuns) / sizeof(desertSuns[0]);
	float edges[2 + 2 * sunCount] = { left };
	int edgeCount = 1;
	for (const auto& sun : desertSuns)
	{
		for (const float edge : { sun.x - sun.rx, sun.x + sun.rx })
		{
			if (edge <= left || edge >= right)
				continue;
			// Insert each of the few edges in order and keep the view edges as bounds.
			const auto slot = std::upper_bound(edges, edges + edgeCount, edge);
			std::move_backward(slot, edges + edgeCount, edges + edgeCount + 1);
			*slot = edge;
			++edgeCount;
		}
	}
	edges[edgeCount++] = right;
	constexpr int stripHeight = STAGE_TILE_SIZE;
	const float top = cameraTop();
	for (int col = 0; col + 1 < edgeCount; ++col)
	{
		const float x = edges[col];
		const float width = edges[col + 1] - x;
		const float sampleX = x + width * 0.5f;
		u32 upper = C2D_Color32(0, 0, 0, 255 - sunlightBrightness(sampleX, top, 2048));
		for (int row = 0; row < VIEW_HEIGHT; row += stripHeight)
		{
			const int next = std::min(row + stripHeight, int(VIEW_HEIGHT));
			const u32 lower = C2D_Color32(0, 0, 0, 255 - sunlightBrightness(sampleX, top + next, 2048));
			C2D_DrawRectangle(VIEW_X + x - left, VIEW_Y + row, 0.0f, width, next - row,
			                  upper, upper, lower, lower);
			upper = lower;
		}
	}
}

} // namespace desert
