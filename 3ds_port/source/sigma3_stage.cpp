#include "sigma3_stage.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "audio_manifest.h"
#include "camera.h"
#include "collectibles.h"
#include "dialog.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "ladder.h"
#include "lighting.h"
#include "player_internal.h"
#include "props.h"
#include "sigma3_contacts.h"
#include "sigma3_internal.h"
#include "sigma3_lights.h"
#include "sigma3_progression.h"
#include "stage.h"
#include "stage_flow.h"
#include "vfx.h"
#include "water_buster_lights.h"
#include "weapons.h"
#include "weapons_internal.h"

namespace sigma3 {
namespace {

constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr int SPIKE_DAMAGE_HP = 99;
constexpr int TALL_DOOR_OPEN_CLEAR_FRAME = 21;
constexpr int TALL_DOOR_CLOSE_SOLID_FRAME = 4;
constexpr int LIGHT_COLUMNS = (VIEW_WIDTH + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int LIGHT_ROWS = (VIEW_HEIGHT + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int DOOR_COUNT = sizeof(sigma3Doors) / sizeof(*sigma3Doors);
constexpr int TALL_DOOR_COUNT = sizeof(sigma3TallDoors) / sizeof(*sigma3TallDoors);
constexpr int STATIC_WALL_COUNT = sizeof(sigma3NoClimbWalls) / sizeof(*sigma3NoClimbWalls);
constexpr int AIR_BOSS_WALL_COUNT = sizeof(sigma3AirBossWalls) / sizeof(*sigma3AirBossWalls);
constexpr int STATIC_WALL_SLOT = DOOR_COUNT + TALL_DOOR_COUNT;
constexpr int AIR_BOSS_WALL_SLOT = STATIC_WALL_SLOT + STATIC_WALL_COUNT;
constexpr int EXTRA_SOLID_SLOTS = AIR_BOSS_WALL_SLOT + AIR_BOSS_WALL_COUNT;
static_assert(EXTRA_SOLID_SLOTS <= 16, "Sigma 3 extra solids must fit in propsSetExtraSolid");

constexpr int TERRAIN_RECEIVERS = sizeof(sigma3TerrainReceiverLayers) / sizeof(*sigma3TerrainReceiverLayers);
// The Old 3DS display correction used in Water Stage's dark cave.
constexpr float DARK_TERRAIN_RGB[] = { 0.68f, 0.55f, 0.44f };
constexpr float DARK_PLAYER_GAIN = 0.85f;
constexpr unsigned TERRAIN_MASK =
	sigma3TerrainMasks[0] | sigma3TerrainMasks[1] | sigma3TerrainMasks[2] |
	sigma3TerrainMasks[3] | sigma3TerrainMasks[4] | sigma3TerrainMasks[5];
constexpr float SURFACE_X_OFFSET = 20.0f - PLAYER_GODOT_X_OFFSET;

struct Door
{
	bool open, passed;
	SpriteAnim anim;

	bool solid() const { return bossDoorSolid(open, anim.frame); }
};

struct TallDoor
{
	bool open, solid;
	SpriteAnim anim;
};

struct BubbleSpawn { float x, y, speed; };
constexpr BubbleSpawn ENTRY_BUBBLES[] = {
	{ 11, -4, 110 }, { 15, 11, 100 }, { 20, 8, 120 }, { 18, 1, 95 },
};
constexpr BubbleSpawn FOLLOWUP_BUBBLES[] = {
	{ 9, -4, 110 }, { 15, 11, 100 }, { 24, 8, 120 }, { 20, 1, 95 }, { 19, -8, 125 }, { 23, 5, 132 },
};

struct WaterEffects
{
	SpriteAnim splash, wading;
	float splashX, splashY, wadingX, wadingY, sampledX;
	int wadingDelay, wadingBubbleDelay, sampleDelay, entryTicks, breathDelay;
	bool splashing;
};

CameraZone s_cameraZones[SIGMA3_CAMERA_ZONE_COUNT];
Door s_doors[DOOR_COUNT];
TallDoor s_tallDoors[TALL_DOOR_COUNT];
BossDoorCrossing s_crossing;
WaterEffects s_water;
unsigned s_ambientTicks;
float s_chargePhase;
bool s_canStrike;
bool s_closedTallDoorAtCp5;
bool s_vileFallEnabled;
bool s_elevatorCutscene;
bool s_vileFightTriggered;
bool s_darkLightActive;
int s_lightTileX, s_lightTileY;
u32 s_lightFrame;
struct TerrainTint { u32 frame, rgb; };
TerrainTint s_terrainTints[TERRAIN_RECEIVERS][LIGHT_ROWS][LIGHT_COLUMNS];

void syncSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& rect = sigma3Doors[i].solid;
		propsSetExtraSolid(i, s_doors[i].solid(), rect.left, rect.top, rect.right, rect.bottom);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& rect = sigma3TallDoors[i].solid;
		propsSetExtraSolid(DOOR_COUNT + i, s_tallDoors[i].solid, rect.left, rect.top, rect.right, rect.bottom);
	}
}

void resetCameraZones()
{
	for (int i = 0; i < SIGMA3_CAMERA_ZONE_COUNT; ++i)
	{
		s_cameraZones[i] = sigma3CameraZones[i];
		if (!sigma3CameraZoneInitiallyEnabled[i])
			s_cameraZones[i].activation = { 0.0f, 0.0f, 0.0f, 0.0f };
	}
}

u8 shadeByte(float value)
{
	return static_cast<u8>(std::min(1.0f, std::max(0.0f, value)) * 255.0f + 0.5f);
}

float darkWaterAmount(float x, float y, float shadow)
{
	if (shadow <= 0.0f)
		return 0.0f;
	const auto& water = SIGMA3_WATER_TINT_BOUNDS;
	const float edge = std::min(std::min(x - water.left, water.right - x),
	                            std::min(y - water.top, water.bottom - y));
	return std::max(0.0f, std::min(1.0f, edge / STAGE_TILE_SIZE)) * (shadow / SIGMA3_DARK_LIGHT.energy);
}

void submitStaticLights()
{
	constexpr unsigned receiverMask = TERRAIN_MASK | SIGMA3_PLAYER_SELF_LIGHT.mask;
	for (const auto& light : sigma3Lights)
	{
		const unsigned mask = light.mask & receiverMask;
		if (!light.activeByDefault || !mask)
			continue;
		// addWaterLight culls to the tile grid, so the result can be reused while it stays put.
		lighting::addWaterLight(light.x, light.y, light.rx, light.ry, light.angle, light.rgb,
		                        mask, sigma3LightSamples[light.gradient],
		                        SIGMA3_LIGHT_GRADIENT_SIZE, SIGMA3_LIGHT_GRADIENT_SIZE);
	}
}

void playerLight(const Player& player, float (&rgb)[3])
{
	const auto& self = gameStateIsZeroActive() ? SIGMA3_ZERO_SELF_LIGHT : SIGMA3_PLAYER_SELF_LIGHT;
	const float py = player.y + self.y;
	const float shadow = darknessAt(player.x, py, self.mask);
	const float base = ambientGain() - shadow + self.energy;
	const float adjusted = base - std::max(0.0f, base) *
	                       darkWaterAmount(player.x, py, shadow) * (1.0f - DARK_PLAYER_GAIN);
	const auto beam = lighting::waterBeamColor(player.x, py, self.mask);
	for (int i = 0; i < 3; ++i)
		rgb[i] = adjusted + beam.rgb[i];
}

u32 litTerrainVertex(int receiver, int tileX, int tileY)
{
	const int layer = sigma3TerrainReceiverLayers[receiver];
	const StageLayer& map = stageGet()->layers[layer];
	const unsigned mask = sigma3TerrainMasks[layer];
	const float x = tileX * STAGE_TILE_SIZE, y = tileY * STAGE_TILE_SIZE;
	const float shadow = darknessAt(x, y, mask);
	const float base = 1.0f - SIGMA3_AMBIENT_ENERGY - shadow;
	const float dark = darkWaterAmount(x, y, shadow) * std::max(0.0f, base);
	const auto beam = lighting::waterBeamVertex(tileX, tileY, mask);
	constexpr float gain = sigmaLighting::DISPLAY_GAIN / (255.0f * lighting::WATER_TERRAIN_TINT_SCALE);
	constexpr float point = sigmaLighting::TERRAIN_POINT_GAIN;
	const u32 r = shadeByte((base - dark * (1.0f - DARK_TERRAIN_RGB[0]) + beam.rgb[0] * point) * map.red * gain);
	const u32 g = shadeByte((base - dark * (1.0f - DARK_TERRAIN_RGB[1]) + beam.rgb[1] * point) * map.green * gain);
	const u32 b = shadeByte((base - dark * (1.0f - DARK_TERRAIN_RGB[2]) + beam.rgb[2] * point) * map.blue * gain);
	return (r << 16) | (g << 8) | b;
}

u32 terrainVertex(int receiver, int tileX, int tileY)
{
	const int x = tileX - s_lightTileX, y = tileY - s_lightTileY;
	if (x < 0 || x >= LIGHT_COLUMNS || y < 0 || y >= LIGHT_ROWS)
		return litTerrainVertex(receiver, tileX, tileY);
	auto& entry = s_terrainTints[receiver][y][x];
	if (entry.frame != s_lightFrame)
	{
		entry.frame = s_lightFrame;
		entry.rgb = litTerrainVertex(receiver, tileX, tileY);
	}
	return entry.rgb;
}

float waterSurfaceY(const water::Zone* zone)
{
	if (!zone)
		return 0.0f;
	const ptrdiff_t index = zone - sigma3WaterZones;
	if (index >= 0 && index < SIGMA3_WATER_ZONE_COUNT)
		return sigma3WaterSurfaceY[index];
	return (zone->surface.top + zone->surface.bottom) * 0.5f;
}

void spawnBubble(float x, float y, float speed, const water::Zone* zone)
{
	const float popY = zone ? zone->surface.bottom + 3.0f : y - 64.0f;
	const float life = std::min((y - popY) / speed, SIGMA3_WATER_BUBBLE_LIFE);
	if (life > 0.0f)
		vfxSpawnParticle(x, y, 0.0f, -speed, 0.0f, life, 0, 0, VfxParticleStyle::WaterBubble);
}

void spawnBubbleBurst(const Player& player, const BubbleSpawn* begin, const BubbleSpawn* end,
                      const water::Zone* zone)
{
	for (const BubbleSpawn* b = begin; b != end; ++b)
		spawnBubble(player.x - PLAYER_GODOT_X_OFFSET + b->x, player.y + b->y, b->speed, zone);
}

void updateBubbles(const Player& player, const water::Zone* zone, bool entered)
{
	if (entered)
	{
		s_water.entryTicks = 0;
		s_water.breathDelay = SIGMA3_WATER_BREATH_TICKS;
		spawnBubbleBurst(player, ENTRY_BUBBLES,
		                 ENTRY_BUBBLES + sizeof(ENTRY_BUBBLES) / sizeof(*ENTRY_BUBBLES), zone);
		return;
	}
	if (s_water.entryTicks < SIGMA3_WATER_ENTRY_SECOND_TICKS)
	{
		++s_water.entryTicks;
		if (s_water.entryTicks == SIGMA3_WATER_ENTRY_FIRST_TICKS ||
		    s_water.entryTicks == SIGMA3_WATER_ENTRY_SECOND_TICKS)
			spawnBubbleBurst(player, FOLLOWUP_BUBBLES,
			                 FOLLOWUP_BUBBLES + sizeof(FOLLOWUP_BUBBLES) / sizeof(*FOLLOWUP_BUBBLES), zone);
	}
	if (--s_water.breathDelay == 0)
	{
		const bool toRight = (player.facing > 0) != (player.wallSliding != 0);
		spawnBubble(player.x - PLAYER_GODOT_X_OFFSET + (toRight ? 30.0f : 10.0f),
		            player.y - 27.0f, 75.0f, zone);
		s_water.breathDelay = SIGMA3_WATER_BREATH_TICKS;
	}
}

void triggerSplash(float x, float y)
{
	if (s_water.splashing && s_water.splash.frame <= 1)
		return;
	s_water.splash = { SIGMA3_WATER_SPLASH, 0, 0 };
	s_water.splashX = x + SURFACE_X_OFFSET;
	s_water.splashY = y;
	s_water.splashing = true;
	audioPlaySfx(SFX_SPLASH);
}

void resetWading(float x, float y)
{
	s_water.wadingX = x + SURFACE_X_OFFSET;
	s_water.wadingY = y;
	s_water.sampledX = x;
	s_water.sampleDelay = SIGMA3_WATER_WADING_SAMPLE_TICKS;
	s_water.wadingDelay = SIGMA3_WATER_WADING_DELAY_TICKS;
	s_water.wadingBubbleDelay = 0;
}

void updateWading(const Player& player, const water::Zone* zone)
{
	if (s_water.wadingDelay > 0 && --s_water.wadingDelay > 0)
		return;
	const bool moving = player.x != s_water.sampledX;
	s_water.wadingX = player.x + SURFACE_X_OFFSET;
	s_water.wadingY = waterSurfaceY(zone);
	animPlay(s_water.wading, moving ? SIGMA3_WATER_MOVING : SIGMA3_WATER_STILL);
	animAdvance(s_water.wading, sigma3Anims, sigma3AnimSteps);
	if (moving && s_water.wadingBubbleDelay == 0)
		s_water.wadingBubbleDelay = SIGMA3_WATER_WADING_BUBBLES_TICKS;
	else if (s_water.wadingBubbleDelay > 0 && --s_water.wadingBubbleDelay == 0 && moving)
	{
		spawnBubble(player.x + (player.facing < 0 ? 6.0f : -10.0f), player.y - 4.0f, 32.0f, zone);
		spawnBubble(player.x, player.y - 4.0f, 19.0f, zone);
	}
	if (--s_water.sampleDelay == 0)
	{
		s_water.sampledX = player.x;
		s_water.sampleDelay = SIGMA3_WATER_WADING_SAMPLE_TICKS;
	}
}

void drawWaterFrame(const SpriteAnim& anim, float x, float y, float ox, float oy, float opacity = 1.0f)
{
	const C2D_Image image = animImage(anim);
	if (!image.subtex)
		return;
	const float w = image.subtex->width, h = image.subtex->height;
	const float left = std::round(x + ox - w * 0.5f), top = std::round(y + oy - h * 0.5f);
	if (left >= VIEW_RIGHT || left + w <= VIEW_X || top >= VIEW_BOTTOM || top + h <= VIEW_Y)
		return;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, opacity);
	C2D_DrawImageAt(image, left, top, 0.0f, &tint);
}

void constrainVerticalBox(Player& player, float doorY, const collision::Rect& bounds)
{
	if (!collision::overlap(collision::playerRect(player), bounds))
		return;
	player.y = player.y - PLAYER_HITBOX_HEIGHT * 0.5f < doorY
	           ? bounds.top : bounds.bottom + PLAYER_HITBOX_HEIGHT;
	player.vy = 0.0f;
}

void drawWaterParticles()
{
	// Lightweight underwater floating motes approximating WaterParticles1..3 (zero alloc).
	constexpr int COUNT = 24;
	constexpr float CELL_W = 260.0f;
	constexpr float CELL_H = 140.0f;
	const float camL = static_cast<float>(gameview::camPixelX);
	const float camT = static_cast<float>(gameview::camPixelY);
	const float time = static_cast<float>(s_ambientTicks) * (0.5f / 60.0f);

	for (int i = 0; i < COUNT; ++i)
	{
		unsigned h = static_cast<unsigned>(i + 1) * 2654435761u ^ 0x517CC1B7u;
		const auto next = [&h]() {
			h ^= h << 13;
			h ^= h >> 17;
			h ^= h << 5;
			return static_cast<float>(h & 1023u) * (1.0f / 1024.0f);
		};
		const float baseX = next() * CELL_W;
		const float baseY = next() * CELL_H;
		const float vx = (next() - 0.5f) * 24.0f;
		const float vy = (next() - 0.5f) * 20.0f;
		const float phase = next() * 6.2831853f;
		const float parallax = (i & 1) ? 1.1f : 1.5f;
		const float life = std::fmod(time * 0.35f + next(), 1.0f);
		const float alpha = (life < 0.2f ? life / 0.2f : life > 0.8f ? (1.0f - life) / 0.2f : 1.0f) * 140.0f;
		if (alpha < 10.0f)
			continue;

		float px = std::fmod(baseX + vx * time + std::sin(time + phase) * 8.0f - camL * parallax, CELL_W);
		float py = std::fmod(baseY + vy * time + std::cos(time + phase) * 6.0f - camT * parallax, CELL_H);
		if (px < 0.0f) px += CELL_W;
		if (py < 0.0f) py += CELL_H;

		const u32 color = (i % 3 == 0)
			? C2D_Color32(220, 245, 255, static_cast<u8>(alpha))
			: C2D_Color32(96, 168, 196, static_cast<u8>(alpha));
		const float sz = (i & 3) == 0 ? 2.0f : 1.0f;
		for (float dy = 0.0f; dy < static_cast<float>(VIEW_HEIGHT); dy += CELL_H)
		{
			const float sy = static_cast<float>(VIEW_Y) + std::floor(py + dy);
			if (sy >= static_cast<float>(VIEW_BOTTOM))
				continue;
			for (float dx = 0.0f; dx < static_cast<float>(VIEW_WIDTH); dx += CELL_W)
			{
				const float sx = static_cast<float>(VIEW_X) + std::floor(px + dx);
				if (sx < static_cast<float>(VIEW_RIGHT))
					C2D_DrawRectSolid(sx, sy, 0.0f, sz, sz, color);
			}
		}
	}
}

void drawRainfall()
{
	// Lightweight diagonal rainfall matching RainParticles1..3 (zero alloc, mirrors swamp::drawRain).
	constexpr int STREAKS = 28;
	constexpr int WRAP_WIDTH = VIEW_WIDTH + 12;
	constexpr int WRAP_HEIGHT = VIEW_HEIGHT + 24;
	const u32 head = C2D_Color32(230, 195, 205, 88);
	const u32 tail = C2D_Color32(220, 150, 175, 18);
	const unsigned tick = s_ambientTicks % (WRAP_HEIGHT * WRAP_WIDTH);
	for (unsigned i = 0; i < STREAKS; ++i)
	{
		const float sx = static_cast<float>(VIEW_X - 6) +
		                 static_cast<float>(WRAP_WIDTH - 1 - (i * 167u + tick * 3u) % WRAP_WIDTH);
		const float sy = static_cast<float>(VIEW_Y - 12) +
		                 static_cast<float>((i * 97u + tick * (5u + i % 3u)) % WRAP_HEIGHT);
		C2D_DrawLine(sx, sy, head, sx + 6.0f, sy - 12.0f, tail, 1.0f, 0.0f);
	}
}

} // namespace

float ambientGain()
{
	return gameState.lightsEnabled ? 1.0f - SIGMA3_AMBIENT_ENERGY : 1.0f;
}

float darknessAt(float x, float y, unsigned mask)
{
	if (!s_darkLightActive || !(mask & SIGMA3_DARK_LIGHT.mask))
		return 0.0f;
	const auto& dl = SIGMA3_DARK_LIGHT;
	const float u = (0.5f + (x - dl.x) / (2.0f * dl.rx)) * SIGMA3_LIGHT_GRADIENT_SIZE - 0.5f;
	const float v = (0.5f + (y - dl.y) / (2.0f * dl.ry)) * SIGMA3_LIGHT_GRADIENT_SIZE - 0.5f;
	if (u < -0.5f || v < -0.5f || u > SIGMA3_LIGHT_GRADIENT_SIZE - 0.5f || v > SIGMA3_LIGHT_GRADIENT_SIZE - 0.5f)
		return 0.0f;
	constexpr int maxIdx = SIGMA3_LIGHT_GRADIENT_SIZE - 1;
	const int x0 = std::max(0, std::min(maxIdx, static_cast<int>(std::floor(u))));
	const int y0 = std::max(0, std::min(maxIdx, static_cast<int>(std::floor(v))));
	const int x1 = std::min(maxIdx, x0 + 1);
	const int y1 = std::min(maxIdx, y0 + 1);
	const float fx = std::max(0.0f, std::min(1.0f, u - x0));
	const float fy = std::max(0.0f, std::min(1.0f, v - y0));
	const unsigned char* samples = sigma3LightSamples[dl.gradient];
	const float top = samples[y0 * SIGMA3_LIGHT_GRADIENT_SIZE + x0] * (1.0f - fx) +
	                  samples[y0 * SIGMA3_LIGHT_GRADIENT_SIZE + x1] * fx;
	const float bot = samples[y1 * SIGMA3_LIGHT_GRADIENT_SIZE + x0] * (1.0f - fx) +
	                  samples[y1 * SIGMA3_LIGHT_GRADIENT_SIZE + x1] * fx;
	return ((top * (1.0f - fy) + bot * fy) / 255.0f) * dl.energy;
}

u32 scaledLightTint(float red, float green, float blue)
{
	constexpr float gain = sigmaLighting::DISPLAY_GAIN / lighting::WATER_TERRAIN_TINT_SCALE;
	return C2D_Color32(shadeByte(red * gain), shadeByte(green * gain), shadeByte(blue * gain), 255);
}

void setCameraZoneEnabled(int zoneId, bool enabled)
{
	if (zoneId < 0 || zoneId >= SIGMA3_CAMERA_ZONE_COUNT)
		return;
	s_cameraZones[zoneId].activation = enabled ? sigma3CameraZones[zoneId].activation
	                                           : WorldRect{ 0.0f, 0.0f, 0.0f, 0.0f };
}

void setAirBossWalls(bool enabled)
{
	for (int i = 0; i < AIR_BOSS_WALL_COUNT; ++i)
	{
		const auto& wall = sigma3AirBossWalls[i];
		propsSetExtraSolid(AIR_BOSS_WALL_SLOT + i, enabled,
		                   wall.left, wall.top, wall.right, wall.bottom, false);
	}
}

void setVileFallEnabled(bool enabled)
{
	s_vileFallEnabled = enabled;
}

void onStartLargeElevator(Player& player)
{
	// sigma3_level.gd _start_elevator(): fade out music, lock input facing right, switch to CameraZoneNode11.
	audioSetBgm(-1);
	s_elevatorCutscene = true;
	player.facing = 1;
	player.vx = 0.0f;
	player.dashing = 0;
	setCameraZoneEnabled(SIGMA3_ZONE_11, true);
	setCameraZoneEnabled(SIGMA3_ZONE_TRAIN2, false);
	setCameraZoneEnabled(SIGMA3_ZONE_TRAIN_DEFEATED, false);
}

void onStartVileFight()
{
	// sigma3_level.gd _start_vile_boss(): switch to CameraZoneNode12, enable VileBossFallCollision,
	// and arm the Phase 3 WARNING / vileboss trigger hook.
	setCameraZoneEnabled(SIGMA3_ZONE_12, true);
	setCameraZoneEnabled(SIGMA3_ZONE_11, false);
	setVileFallEnabled(true);
	s_vileFightTriggered = true;
	s_elevatorCutscene = false;
}

bool vileFightTriggered()
{
	return s_vileFightTriggered;
}

void overrideInput(PlayerInput& input, const Player&)
{
	if (s_elevatorCutscene)
		input = {};
}

bool locksControls()
{
	return s_elevatorCutscene;
}

bool instantDeath(float left, float right, float top, float bottom)
{
	if (!s_vileFallEnabled)
		return false;
	const WorldRect& rect = SIGMA3_VILE_FALL_RECT;
	return left < rect.right && right > rect.left && top < rect.bottom && bottom > rect.top;
}

void openTallDoor()
{
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		s_tallDoors[i].open = true;
		animPlay(s_tallDoors[i].anim, sigma3TallDoors[i].open);
	}
}

void closeTallDoor()
{
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		s_tallDoors[i].open = false;
		animPlay(s_tallDoors[i].anim, sigma3TallDoors[i].close);
	}
}

void start()
{
	resetCameraZones();
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(s_cameraZones, SIGMA3_CAMERA_ZONE_COUNT);
}

void reset(Player& player, int checkpoint, int warp)
{
	resetCameraZones();
	s_crossing = {};
	s_ambientTicks = 0;
	s_chargePhase = 0.0f;
	s_canStrike = true;
	s_vileFallEnabled = false;
	s_closedTallDoorAtCp5 = false;
	s_elevatorCutscene = false;
	s_vileFightTriggered = false;

	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& placement = sigma3Doors[i];
		const bool checkpointDoor = checkpoint > 0 && placement.checkpoint == checkpoint;
		s_doors[i] = { false, checkpointDoor, { placement.idle, 0, 0 } };
	}

	// sigma3_level.gd: checkpoints 2, 3, 5 and 6 emit SignalBus.close_tall_door.
	const bool tallClosed = checkpoint == 2 || checkpoint == 3 || checkpoint == 5 || checkpoint == 6;
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& placement = sigma3TallDoors[i];
		if (tallClosed)
		{
			const int lastFrame = sigma3Anims[placement.close].count - 1;
			s_tallDoors[i] = { false, true, { placement.close, lastFrame, 0 } };
		}
		else
			s_tallDoors[i] = { true, false, { placement.idle, 0, 0 } };
	}

	syncSolids();
	for (int i = 0; i < STATIC_WALL_COUNT; ++i)
	{
		const auto& wall = sigma3NoClimbWalls[i];
		propsSetExtraSolid(STATIC_WALL_SLOT + i, true,
		                   wall.left, wall.top, wall.right, wall.bottom, false);
	}
	setAirBossWalls(false);
	ladderBind(nullptr, 0);

	const int slot = warp >= 0 ? warp : checkpoint;
	const auto& target = gameflow::SIGMA3_WARP_TARGETS[slot];
	playerResetAt(&player, target.x, target.y);
	if (target.checkpoint >= 0 && target.checkpoint <= SIGMA3_FINAL_CHECKPOINT)
		player.facing = sigma3CheckpointFacing[target.checkpoint];

	s_water = {};
	s_water.wading = { SIGMA3_WATER_STILL, 0, 0 };
	s_water.entryTicks = SIGMA3_WATER_ENTRY_SECOND_TICKS;
	s_water.breathDelay = SIGMA3_WATER_BREATH_TICKS;
	resetWading(player.x, 0.0f);
	resetBackground(player);
}

void afterReset(int, int)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const auto& pickup : sigma3Pickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	audioSetBgm(SIGMA3_BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	const float originX = player.x - SIGMA3_PLAYER_ORIGIN_X;
	switch (checkpoint)
	{
		case 0:
			return originX >= 2400.0f;
		case 2:
			return originX >= 3592.0f;
		case 4:
			return originX >= 6832.0f;
		default:
			return false;
	}
}

bool freezePlayer()
{
	return dialogActive();
}

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void updateDoors(Player& player, bool worldFrozen, int checkpoint)
{
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		auto& door = s_tallDoors[i];
		const auto& placement = sigma3TallDoors[i];
		animAdvance(door.anim, sigma3Anims, sigma3AnimSteps);
		if (door.anim.id == placement.open && door.anim.frame >= TALL_DOOR_OPEN_CLEAR_FRAME)
			door.solid = false;
		else if (door.anim.id == placement.close && door.anim.frame >= TALL_DOOR_CLOSE_SOLID_FRAME)
			door.solid = true;
	}
	if (worldFrozen)
	{
		syncSolids();
		return;
	}
	if (checkpoint == 5 && !s_closedTallDoorAtCp5 && player.y > -700.0f && player.y < -640.0f)
	{
		closeTallDoor();
		s_closedTallDoorAtCp5 = true;
	}
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		auto& door = s_doors[i];
		const auto& placement = sigma3Doors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&](bool open) { animPlay(door.anim, open ? placement.open : placement.close); },
		                  [&] { animAdvance(door.anim, sigma3Anims, sigma3AnimSteps); });
	}
	syncSolids();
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
	if (s_elevatorCutscene)
		player.facing = 1;
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		if (!s_doors[i].solid())
			continue;
		const auto& placement = sigma3Doors[i];
		if (!placement.door.vertical)
			bossDoorConstrain(player, placement.door.x, placement.solid);
		else
			constrainVerticalBox(player, placement.door.y, placement.solid);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		if (!s_tallDoors[i].solid)
			continue;
		const auto& placement = sigma3TallDoors[i];
		if (!placement.vertical)
			bossDoorConstrain(player, placement.x, placement.solid);
		else
			constrainVerticalBox(player, placement.y, placement.solid);
	}
}

void damagePlayer(Player* player)
{
	if (player->hp <= 0 || player->invulnTimer > 0)
		return;
	for (const WorldRect& spikes : sigma3SpikeRects)
	{
		if (collision::playerBodyOverlaps(*player, { spikes.left, spikes.top, spikes.right, spikes.bottom }))
		{
			playerDamage(player, SPIKE_DAMAGE_HP, 999999.0f);
			return;
		}
	}
}

void updateAmbient(const Player& player, float dt, bool duringRespawn)
{
	if (!duringRespawn && freezePlayer())
		return;
	updateBackgroundVisibility(player);
	advanceBackground(dt);

	// sigma3_level.gd _lightning(): strikes on starsLightning frames 13, 15, 42.
	const float originX = player.x - SIGMA3_PLAYER_ORIGIN_X;
	const bool inLightningZone = (originX > 3350.0f && originX < 6650.0f) ||
	                             (originX > 7552.0f && player.y < 160.0f);
	const int frame = starsLightningFrame();
	if (inLightningZone && (frame == 13 || frame == 15 || frame == 42))
	{
		if (s_canStrike)
		{
			s_canStrike = false;
			audioPlaySfx(SFX_LIGHTNING_STRIKE);
			cameraShake(2.0f);
		}
	}
	else
		s_canStrike = true;

	++s_ambientTicks;
	if (gameState.currentWeapon == WEAPON_BUSTER && weaponsChargeLevel() > 0)
		s_chargePhase = std::fmod(s_chargePhase + dt * 60.0f, 6.283185307f);
}

void updateWaterEffects(const Player& player, const water::Contact& previous, const water::Contact& current)
{
	if (s_water.splashing && animAdvance(s_water.splash, sigma3Anims, sigma3AnimSteps))
		s_water.splashing = false;
	if (player.hp <= 0)
		return;
	if (current.surface != previous.surface)
	{
		const water::Zone* active = current.surface ? current.surface : previous.surface;
		const float sy = waterSurfaceY(active);
		triggerSplash(player.x, sy);
		if (current.surface)
			resetWading(player.x, sy);
	}
	if (current.submerged)
		updateBubbles(player, current.submerged, current.submerged != previous.submerged);
	if (current.surface)
		updateWading(player, current.surface);
}

void drawWaterTint()
{
	using namespace gameview;
	const auto& water = SIGMA3_WATER_TINT_BOUNDS;
	const float left = std::max(water.left, float(camPixelX));
	const float right = std::min(water.right, float(camPixelX + VIEW_WIDTH));
	const float top = std::max(water.top, float(camPixelY));
	const float bottom = std::min(water.bottom, float(camPixelY + VIEW_HEIGHT));
	if (left >= right || top >= bottom)
		return;

	const float ambient = ambientGain();
	const float blend = ambient * SIGMA3_WATER_TINT_AMOUNT;
	const float alpha = 1.0f - ambient * (1.0f - SIGMA3_WATER_TINT_AMOUNT);
	// The backdrop already received DarkLight. Grade only the blue added by the water shader.
	const auto tintAt = [&](float x, float y)
	{
		const float dark = darknessAt(x, y, SIGMA3_DARK_LIGHT.mask) / SIGMA3_DARK_LIGHT.energy;
		u8 rgb[3];
		for (int c = 0; c < 3; ++c)
			rgb[c] = shadeByte(blend * (sigma3WaterTintRgb[c] +
			                  (sigma3DarkWaterTintRgb[c] - sigma3WaterTintRgb[c]) * dark));
		return C2D_Color32(rgb[0], rgb[1], rgb[2], shadeByte(alpha));
	};
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
	C2D_DrawRectangle(VIEW_X + left - camPixelX, VIEW_Y + top - camPixelY, 0.0f,
	                  right - left, bottom - top,
	                  tintAt(left, top), tintAt(right, top), tintAt(left, bottom), tintAt(right, bottom));
	C2D_Flush();
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

void drawDoors(float offsetX, float offsetY)
{
	const bool lit = lighting::waterLightsActive();
	if (lit)
	{
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	const float ambient = ambientGain();
	// door.gd: SelfLight energy 0.01 + ambient_level (0.40); tall_door.tscn: SelfLight energy 0.25.
	const float doorSelf = 0.01f + SIGMA3_AMBIENT_ENERGY;
	constexpr float tallDoorSelf = 0.25f;
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& door = sigma3Doors[i];
		if (!enemyNearView(door.x, door.y, 40.0f))
			continue;
		const C2D_Image image = animImage(s_doors[i].anim);
		if (!image.subtex)
			continue;
		if (lit)
		{
			const float base = ambient - darknessAt(door.x, door.y, 2u) + doorSelf;
			const auto beam = lighting::waterBeamColor(door.x, door.y, 2u);
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, scaledLightTint(base + beam.rgb[0], base + beam.rgb[1],
			                                          base + beam.rgb[2]), 1.0f);
			C2D_DrawImageAtRotated(image, std::round(door.x + offsetX), std::round(door.y + offsetY),
			                       0.0f, door.angle, &tint);
		}
		else
			C2D_DrawImageAtRotated(image, std::round(door.x + offsetX), std::round(door.y + offsetY), 0.0f, door.angle);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& door = sigma3TallDoors[i];
		if (!enemyNearView(door.centerX, door.centerY, 48.0f))
			continue;
		const C2D_Image image = animImage(s_tallDoors[i].anim);
		if (!image.subtex)
			continue;
		if (lit)
		{
			const float base = ambient - darknessAt(door.centerX, door.centerY, 2u) + tallDoorSelf;
			const auto beam = lighting::waterBeamColor(door.centerX, door.centerY, 2u);
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, scaledLightTint(base + beam.rgb[0], base + beam.rgb[1],
			                                          base + beam.rgb[2]), 1.0f);
			C2D_DrawImageAtRotated(image, std::round(door.centerX + offsetX), std::round(door.centerY + offsetY),
			                       0.0f, door.angle, &tint);
		}
		else
			C2D_DrawImageAtRotated(image, std::round(door.centerX + offsetX), std::round(door.centerY + offsetY),
			                       0.0f, door.angle);
	}
	if (lit)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

void drawPickups(const C2D_Image* images, float offsetX, float offsetY)
{
	pickupsDrawPlaced(images, C2D_Image{}, offsetX, offsetY);
}

void drawWaterBubbles(float offsetX, float offsetY)
{
	const Sigma3AnimDef& clip = sigma3Anims[SIGMA3_WATER_BUBBLE];
	const int frameTicks = sigma3AnimSteps[clip.start].ticks;
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* fx = vfxAt(i);
		if (!fx || fx->anim != VFX_WATER_BUBBLE)
			continue;
		const int age = static_cast<int>(std::round((fx->lifeTotal - fx->life) * 60.0f));
		const int frame = (age / frameTicks) % clip.count;
		const float sway = ((age / SIGMA3_WATER_BUBBLE_SWAY_TICKS) % 2) * 2.0f;
		drawWaterFrame({ SIGMA3_WATER_BUBBLE, frame, 0 }, fx->x + sway, fx->y, offsetX, offsetY);
	}
}

void drawWaterSurface(float offsetX, float offsetY)
{
	if (s_water.splashing)
		drawWaterFrame(s_water.splash, s_water.splashX, s_water.splashY + SIGMA3_WATER_SPLASH_Y,
		               offsetX, offsetY, SIGMA3_WATER_SPLASH_ALPHA);
	if (water::contact().surface && s_water.wadingDelay == 0)
		drawWaterFrame(s_water.wading, s_water.wadingX, s_water.wadingY + SIGMA3_WATER_WADING_Y,
		               offsetX, offsetY, SIGMA3_WATER_WADING_ALPHA);
}

void drawAmbientParticles(const Player& player)
{
	const float originX = player.x - SIGMA3_PLAYER_ORIGIN_X;
	if (originX < 3135.0f)
	{
		if (originX > 2800.0f && player.y < 240.0f)
			return;
		if ((originX > 1570.0f && originX < 3120.0f) || player.y > 245.0f)
			drawWaterParticles();
	}
	else if (!(originX > 6650.0f && originX < 7630.0f))
	{
		drawRainfall();
	}
}

void submitLights(const Player& player)
{
	s_darkLightActive = false;
	if (!lighting::waterLightsActive())
		return;
	using namespace gameview;
	const float camCx = static_cast<float>(camPixelX) + VIEW_WIDTH * 0.5f;
	const float camCy = static_cast<float>(camPixelY) + VIEW_HEIGHT * 0.5f;
	s_darkLightActive =
		std::abs(camCx - SIGMA3_DARK_LIGHT.x) <= VIEW_WIDTH * 0.5f + SIGMA3_DARK_LIGHT.cullPad &&
		std::abs(camCy - SIGMA3_DARK_LIGHT.y) <= VIEW_HEIGHT * 0.5f + SIGMA3_DARK_LIGHT.cullPad;

	if (player.hp > 0)
	{
		const auto& back = SIGMA3_PLAYER_BACK_LIGHT;
		const float rgb[3] = { back.energy, back.energy, back.energy };
		const float y = player.y + (gameStateIsZeroActive() ? sigmaLighting::ZERO_BACK_LIGHT_Y : back.y);
		lighting::addWaterLight(player.x, y, back.radius, back.radius, 0.0f,
		                        rgb, back.mask, sigma3LightSamples[0],
		                        SIGMA3_LIGHT_GRADIENT_SIZE, SIGMA3_LIGHT_GRADIENT_SIZE);

		// PlayerSprite/ChargeLight (player_sprite.gd): mask 278 = 2|4|16|256, radius 32, colors 0x00AAFF/0xE3D100/0xFF83E3.
		const int chargeLvl = !gameStateIsZeroActive() && gameState.currentWeapon == WEAPON_BUSTER ? weaponsChargeLevel() : 0;
		if (chargeLvl > 0 && (player.invulnTimer / 4) % 2 == 0)
		{
			constexpr u32 CHARGE_COLORS[] = { 0x00AAFF, 0xE3D100, 0xFF83E3 };
			const float pulse = (std::sin(s_chargePhase) + 1.0f) * 0.5f;
			const float energy = -0.10f + pulse * 0.90f;
			if (energy > 0.0f)
			{
				const u32 c = CHARGE_COLORS[std::min(chargeLvl, 3) - 1];
				const float crgb[3] = {
					((c >> 16) & 255) * energy / 255.0f,
					((c >> 8) & 255) * energy / 255.0f,
					(c & 255) * energy / 255.0f,
				};
				lighting::addWaterLight(player.x + 1.0f, player.y - 17.0f, 32.0f, 32.0f, 0.0f,
				                        crgb, 278u, sigma3LightSamples[0],
				                        SIGMA3_LIGHT_GRADIENT_SIZE, SIGMA3_LIGHT_GRADIENT_SIZE);
			}
		}
	}

	// Reuse Water Stage's Buster shot light definitions (water_buster_lights.h) for shots in dark zones.
	for (int i = 0; i < MAX_PLAYER_SHOTS; ++i)
	{
		const PlayerShot* shot = weaponsShotAt(i);
		if (!shot || shot->weapon != WEAPON_BUSTER || (shot->kind == SHOT_CHARGE_BEAM && shot->hit))
			continue;
		int idx = -1;
		if (shot->kind == SHOT_LEMON) idx = 0;
		else if (shot->kind == SHOT_CHARGE1) idx = 1;
		else if (shot->kind == SHOT_CHARGE2) idx = 2;
		else if (shot->kind == SHOT_CHARGE_BEAM) idx = 3;
		if (idx < 0)
			continue;
		const WaterBusterShotLights& lights = waterBusterShotLights[idx];
		const int age = std::max(0, weapons::s_frame - shot->bornFrame);
		const bool beam = shot->kind == SHOT_CHARGE_BEAM;
		const bool initial = beam ? !shot->flying || age < lights.period : age < lights.period;
		const bool low = beam ? shot->spawnedNext : (((age / lights.period) % 2 != 0) == (shot->kind == SHOT_LEMON));
		const auto& world = lights.world;
		const float energy = initial ? world.energy.initial : low ? world.energy.low : world.energy.high;
		const float rgb[3] = { energy * world.color[0], energy * world.color[1], energy * world.color[2] };
		const auto& g = world.geometry;
		const auto& grad = waterBusterGradients[world.gradient];
		lighting::addWaterLight(shot->x + (shot->flip ? g.leftX : g.x), shot->y + shot->drawOffsetY + g.y,
		                        g.radiusX, g.radiusY, 0.0f, rgb, 22u, grad.samples, grad.width, grad.height);
	}

	lighting::addCachedWaterLights(submitStaticLights);
	s_lightTileX = static_cast<int>(std::floor(float(camPixelX) / STAGE_TILE_SIZE));
	s_lightTileY = static_cast<int>(std::floor(float(camPixelY) / STAGE_TILE_SIZE));
	++s_lightFrame;
}

void terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4])
{
	const int receiver = sigma3TerrainReceivers[layer];
	corners[0] = terrainVertex(receiver, tileX, tileY);
	corners[1] = terrainVertex(receiver, tileX + 1, tileY);
	corners[2] = terrainVertex(receiver, tileX, tileY + 1);
	corners[3] = terrainVertex(receiver, tileX + 1, tileY + 1);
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
	return shadeByte(1.0f - (rgb[0] + rgb[1] + rgb[2]) * (sigmaLighting::DISPLAY_GAIN / 3.0f));
}

void clearExtraSolids()
{
	for (int i = 0; i < EXTRA_SOLID_SLOTS; ++i)
		propsSetExtraSolid(i, false, 0.0f, 0.0f, 0.0f, 0.0f);
}

} // namespace sigma3
