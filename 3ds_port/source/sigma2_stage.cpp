#include "sigma2_stage.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "audio.h"
#include "audio_manifest.h"
#include "collectibles.h"
#include "dialog.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "ladder.h"
#include "lighting.h"
#include "player_internal.h"
#include "props.h"
#include "sigma2_contacts.h"
#include "sigma2_internal.h"
#include "sigma2_lights.h"
#include "sigma2_progression.h"
#include "stage.h"
#include "stage_flow.h"
#include "vfx.h"

namespace sigma2 {
namespace {

constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr int SPIKE_DAMAGE_HP = 99;
constexpr int TALL_DOOR_OPEN_CLEAR_FRAME = 21;
constexpr int TALL_DOOR_CLOSE_SOLID_FRAME = 4;
constexpr int LIGHT_COLUMNS = (VIEW_WIDTH + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int LIGHT_ROWS = (VIEW_HEIGHT + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int DOOR_COUNT = sizeof(sigma2Doors) / sizeof(*sigma2Doors);
constexpr int TALL_DOOR_COUNT = sizeof(sigma2TallDoors) / sizeof(*sigma2TallDoors);
constexpr int WALL_SLOT = DOOR_COUNT + TALL_DOOR_COUNT;
constexpr int EXTRA_SOLID_SLOTS = WALL_SLOT + 1;
constexpr int TERRAIN_LAYERS = sizeof(sigma2TerrainMasks) / sizeof(*sigma2TerrainMasks);
constexpr unsigned TERRAIN_MASK =
	sigma2TerrainMasks[0] | sigma2TerrainMasks[1] | sigma2TerrainMasks[2] | sigma2TerrainMasks[3] |
	sigma2TerrainMasks[4] | sigma2TerrainMasks[5] | sigma2TerrainMasks[6] | sigma2TerrainMasks[7];
constexpr float SURFACE_X_OFFSET = 20.0f - PLAYER_GODOT_X_OFFSET;
constexpr float COLD_BREATH_MAX_Y = -1000.0f; // cold_breath.gd: Sigma2Level global_position.y < -1000
constexpr float COLD_BREATH_MAX_X = 4704.0f;  // cold_breath.gd: Sigma2Level global_position.x < 4704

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

CameraZone s_cameraZones[SIGMA2_CAMERA_ZONE_COUNT];
Door s_doors[DOOR_COUNT];
TallDoor s_tallDoors[TALL_DOOR_COUNT];
BossDoorCrossing s_crossing;
SpriteAnim s_life;
SpriteAnim s_breath;
WaterEffects s_water;
unsigned s_snowTicks;
bool s_closedTallDoorAtCp3;
int s_lightTileX, s_lightTileY;
u32 s_terrainTints[TERRAIN_LAYERS][LIGHT_ROWS][LIGHT_COLUMNS];

void syncSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& rect = sigma2Doors[i].solid;
		propsSetExtraSolid(i, s_doors[i].solid(), rect.left, rect.top, rect.right, rect.bottom);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& rect = sigma2TallDoors[i].solid;
		propsSetExtraSolid(DOOR_COUNT + i, s_tallDoors[i].solid, rect.left, rect.top, rect.right, rect.bottom);
	}
}

void resetCameraZones()
{
	for (int i = 0; i < SIGMA2_CAMERA_ZONE_COUNT; ++i)
	{
		s_cameraZones[i] = sigma2CameraZones[i];
		if (!sigma2CameraZoneInitiallyEnabled[i])
			s_cameraZones[i].activation = { 0.0f, 0.0f, 0.0f, 0.0f };
	}
}

u8 shadeByte(float value)
{
	return static_cast<u8>(std::min(1.0f, std::max(0.0f, value)) * 255.0f + 0.5f);
}

void playerLight(const Player& player, float (&rgb)[3])
{
	const auto& self = SIGMA2_PLAYER_SELF_LIGHT;
	const float base = ambientGain() + self.energy;
	const float y = player.y + (gameStateIsZeroActive() ? sigmaLighting::ZERO_SELF_LIGHT_Y : self.y);
	const auto beam = lighting::waterBeamColor(player.x, y, self.mask);
	for (int i = 0; i < 3; ++i)
		rgb[i] = base + beam.rgb[i];
}

u32 terrainVertex(int layer, int tileX, int tileY, float ambient, const StageLayer& map)
{
	const auto beam = lighting::waterBeamVertex(tileX, tileY, sigma2TerrainMasks[layer]);
	constexpr float gain = sigmaLighting::DISPLAY_GAIN / (255.0f * lighting::WATER_TERRAIN_TINT_SCALE);
	constexpr float point = sigmaLighting::TERRAIN_POINT_GAIN;
	const u32 r = shadeByte((ambient + beam.rgb[0] * point) * map.red * gain);
	const u32 g = shadeByte((ambient + beam.rgb[1] * point) * map.green * gain);
	const u32 b = shadeByte((ambient + beam.rgb[2] * point) * map.blue * gain);
	return (r << 16) | (g << 8) | b;
}

float waterSurfaceY(const water::Zone* zone)
{
	if (!zone)
		return 0.0f;
	const ptrdiff_t index = zone - sigma2WaterZones;
	if (index >= 0 && index < SIGMA2_WATER_ZONE_COUNT)
		return sigma2WaterSurfaceY[index];
	return (zone->surface.top + zone->surface.bottom) * 0.5f;
}

void spawnBubble(float x, float y, float speed, const water::Zone* zone)
{
	const float popY = zone ? zone->surface.bottom + 3.0f : y - 64.0f;
	const float life = std::min((y - popY) / speed, SIGMA2_WATER_BUBBLE_LIFE);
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
		s_water.breathDelay = SIGMA2_WATER_BREATH_TICKS;
		spawnBubbleBurst(player, ENTRY_BUBBLES,
		                 ENTRY_BUBBLES + sizeof(ENTRY_BUBBLES) / sizeof(*ENTRY_BUBBLES), zone);
		return;
	}
	if (s_water.entryTicks < SIGMA2_WATER_ENTRY_SECOND_TICKS)
	{
		++s_water.entryTicks;
		if (s_water.entryTicks == SIGMA2_WATER_ENTRY_FIRST_TICKS ||
		    s_water.entryTicks == SIGMA2_WATER_ENTRY_SECOND_TICKS)
			spawnBubbleBurst(player, FOLLOWUP_BUBBLES,
			                 FOLLOWUP_BUBBLES + sizeof(FOLLOWUP_BUBBLES) / sizeof(*FOLLOWUP_BUBBLES), zone);
	}
	if (--s_water.breathDelay == 0)
	{
		const bool toRight = (player.facing > 0) != (player.wallSliding != 0);
		spawnBubble(player.x - PLAYER_GODOT_X_OFFSET + (toRight ? 30.0f : 10.0f),
		            player.y - 27.0f, 75.0f, zone);
		s_water.breathDelay = SIGMA2_WATER_BREATH_TICKS;
	}
}

void triggerSplash(float x, float y)
{
	if (s_water.splashing && s_water.splash.frame <= 1)
		return;
	s_water.splash = { SIGMA2_WATER_SPLASH, 0, 0 };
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
	s_water.sampleDelay = SIGMA2_WATER_WADING_SAMPLE_TICKS;
	s_water.wadingDelay = SIGMA2_WATER_WADING_DELAY_TICKS;
	s_water.wadingBubbleDelay = 0;
}

void updateWading(const Player& player, const water::Zone* zone)
{
	if (s_water.wadingDelay > 0 && --s_water.wadingDelay > 0)
		return;
	const bool moving = player.x != s_water.sampledX;
	s_water.wadingX = player.x + SURFACE_X_OFFSET;
	s_water.wadingY = waterSurfaceY(zone);
	animPlay(s_water.wading, moving ? SIGMA2_WATER_MOVING : SIGMA2_WATER_STILL);
	animAdvance(s_water.wading, sigma2Anims, sigma2AnimSteps);
	if (moving && s_water.wadingBubbleDelay == 0)
		s_water.wadingBubbleDelay = SIGMA2_WATER_WADING_BUBBLES_TICKS;
	else if (s_water.wadingBubbleDelay > 0 && --s_water.wadingBubbleDelay == 0 && moving)
	{
		spawnBubble(player.x + (player.facing < 0 ? 6.0f : -10.0f), player.y - 4.0f, 32.0f, zone);
		spawnBubble(player.x, player.y - 4.0f, 19.0f, zone);
	}
	if (--s_water.sampleDelay == 0)
	{
		s_water.sampledX = player.x;
		s_water.sampleDelay = SIGMA2_WATER_WADING_SAMPLE_TICKS;
	}
}

void drawWaterFrame(const SpriteAnim& anim, float x, float y, float ox, float oy,
                    float opacity = 1.0f, bool swampTint = false)
{
	const C2D_Image image = animImage(anim);
	if (!image.subtex)
		return;
	const float w = image.subtex->width, h = image.subtex->height;
	const float left = std::round(x + ox - w * 0.5f), top = std::round(y + oy - h * 0.5f);
	if (left >= VIEW_RIGHT || left + w <= VIEW_X || top >= VIEW_BOTTOM || top + h <= VIEW_Y)
		return;
	C2D_ImageTint tint;
	if (swampTint)
	{
		// water_line.gd: swamp_water sets self_modulate = Color("4a3523ca").
		const u8 alpha = shadeByte(opacity * (202.0f / 255.0f));
		C2D_Flush();
		C2D_SetTintMode(C2D_TintMult);
		C2D_PlainImageTint(&tint, C2D_Color32(74, 53, 35, alpha), 1.0f);
		C2D_DrawImageAt(image, left, top, 0.0f, &tint);
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
		return;
	}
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

} // namespace

float ambientGain()
{
	return gameState.lightsEnabled ? 1.0f - SIGMA2_AMBIENT_ENERGY : 1.0f;
}

u32 scaledLightTint(float red, float green, float blue)
{
	constexpr float gain = sigmaLighting::DISPLAY_GAIN / lighting::WATER_TERRAIN_TINT_SCALE;
	return C2D_Color32(shadeByte(red * gain), shadeByte(green * gain), shadeByte(blue * gain), 255);
}

void setCameraZoneEnabled(int zoneId, bool enabled)
{
	if (zoneId < 0 || zoneId >= SIGMA2_CAMERA_ZONE_COUNT)
		return;
	s_cameraZones[zoneId].activation = enabled ? sigma2CameraZones[zoneId].activation
	                                           : WorldRect{ 0.0f, 0.0f, 0.0f, 0.0f };
}

void setCameraZoneLimitBottom(int zoneId, float bottom)
{
	if (zoneId < 0 || zoneId >= SIGMA2_CAMERA_ZONE_COUNT)
		return;
	s_cameraZones[zoneId].limits.bottom = bottom;
}

void openTallDoor()
{
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		s_tallDoors[i].open = true;
		animPlay(s_tallDoors[i].anim, sigma2TallDoors[i].open);
	}
}

void closeTallDoor()
{
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		s_tallDoors[i].open = false;
		animPlay(s_tallDoors[i].anim, sigma2TallDoors[i].close);
	}
}

void start()
{
	resetCameraZones();
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(s_cameraZones, SIGMA2_CAMERA_ZONE_COUNT);
}

void reset(Player& player, int checkpoint, int warp)
{
	resetCameraZones();
	s_crossing = {};
	s_life = { SIGMA2_EXTRA_LIFE, 0, 0 };
	s_breath = { SIGMA2_COLD_BREATH, 0, 0 };
	s_snowTicks = 0;
	s_closedTallDoorAtCp3 = checkpoint >= 3;

	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& placement = sigma2Doors[i];
		// sigma2_level.gd: at checkpoint 5, door_4.checkpoint_door() locks Door4 closed.
		const bool checkpointDoor = checkpoint > 0 && placement.checkpoint == checkpoint;
		s_doors[i] = { false, checkpointDoor, { placement.idle, 0, 0 } };
	}

	// sigma2_level.gd: checkpoints 2, 3 and 4 emit SignalBus.close_tall_door.
	const bool tallClosed = checkpoint >= 2 && checkpoint <= 4;
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& placement = sigma2TallDoors[i];
		if (tallClosed)
		{
			const int lastFrame = sigma2Anims[placement.close].count - 1;
			s_tallDoors[i] = { false, true, { placement.close, lastFrame, 0 } };
		}
		else
			s_tallDoors[i] = { true, false, { placement.idle, 0, 0 } };
	}

	syncSolids();
	const auto& wall = SIGMA2_NO_CLIMB_WALL;
	propsSetExtraSolid(WALL_SLOT, true, wall.left, wall.top, wall.right, wall.bottom, false);
	ladderBind(nullptr, 0);

	const int slot = warp >= 0 ? warp : checkpoint;
	const auto& target = gameflow::SIGMA2_WARP_TARGETS[slot];
	playerResetAt(&player, target.x, target.y);
	if (target.checkpoint >= 0 && target.checkpoint <= SIGMA2_FINAL_CHECKPOINT)
		player.facing = sigma2CheckpointFacing[target.checkpoint];

	s_water = {};
	s_water.wading = { SIGMA2_WATER_STILL, 0, 0 };
	s_water.entryTicks = SIGMA2_WATER_ENTRY_SECOND_TICKS;
	s_water.breathDelay = SIGMA2_WATER_BREATH_TICKS;
	resetWading(player.x, 0.0f);
	resetBackground();
}

void afterReset(int, int)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const auto& pickup : sigma2Pickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	audioSetBgm(SIGMA2_BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	const float originX = player.x - SIGMA2_PLAYER_ORIGIN_X;
	switch (checkpoint)
	{
		case 0:
			return originX >= 1200.0f;
		case 4:
			return originX >= 4608.0f;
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
		const auto& placement = sigma2TallDoors[i];
		animAdvance(door.anim, sigma2Anims, sigma2AnimSteps);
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
	if (checkpoint == 3 && !s_closedTallDoorAtCp3 && player.y > -700.0f && player.y < -640.0f)
	{
		closeTallDoor();
		s_closedTallDoorAtCp3 = true;
	}
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		auto& door = s_doors[i];
		const auto& placement = sigma2Doors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&](bool open) { animPlay(door.anim, open ? placement.open : placement.close); },
		                  [&] { animAdvance(door.anim, sigma2Anims, sigma2AnimSteps); });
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
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		if (!s_doors[i].solid())
			continue;
		const auto& placement = sigma2Doors[i];
		if (!placement.door.vertical)
			bossDoorConstrain(player, placement.door.x, placement.solid);
		else
			constrainVerticalBox(player, placement.door.y, placement.solid);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		if (!s_tallDoors[i].solid)
			continue;
		const auto& placement = sigma2TallDoors[i];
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
	for (const WorldRect& spikes : sigma2SpikeRects)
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
	advanceBackground(dt);
	animAdvance(s_life, sigma2Anims, sigma2AnimSteps);
	animAdvance(s_breath, sigma2Anims, sigma2AnimSteps);
	++s_snowTicks;
}

void updateWaterEffects(const Player& player, const water::Contact& previous, const water::Contact& current)
{
	if (s_water.splashing && animAdvance(s_water.splash, sigma2Anims, sigma2AnimSteps))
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

void drawDoors(float offsetX, float offsetY)
{
	const bool lit = lighting::waterLightsActive();
	if (lit)
	{
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	const float ambient = ambientGain();
	const auto drawDoor = [&](C2D_Image image, float x, float y, float angle, float selfEnergy)
	{
		if (!image.subtex)
			return;
		C2D_ImageTint tint;
		if (lit)
		{
			const auto beam = lighting::waterBeamColor(x, y, 2u);
			const float base = ambient + selfEnergy;
			C2D_PlainImageTint(&tint, scaledLightTint(base + beam.rgb[0], base + beam.rgb[1],
			                                         base + beam.rgb[2]), 1.0f);
		}
		C2D_DrawImageAtRotated(image, std::round(x + offsetX), std::round(y + offsetY), 0.0f,
		                       angle, lit ? &tint : nullptr);
	};
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& door = sigma2Doors[i];
		if (!enemyNearView(door.x, door.y, 40.0f))
			continue;
		drawDoor(animImage(s_doors[i].anim), door.x, door.y, door.angle, SIGMA2_DOOR_SELF_ENERGY);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& door = sigma2TallDoors[i];
		if (!enemyNearView(door.centerX, door.centerY, 48.0f))
			continue;
		drawDoor(animImage(s_tallDoors[i].anim), door.centerX, door.centerY, door.angle, SIGMA2_TALL_DOOR_SELF_ENERGY);
	}
	if (lit)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

void drawPickups(const C2D_Image* images, float offsetX, float offsetY)
{
	pickupsDrawPlaced(images, animImage(s_life), offsetX, offsetY);
}

void drawBreath(const Player& player, const char* animName, float offsetX, float offsetY)
{
	// cold_breath.gd: active on Sigma2Level while idle/run inside y < -1000 && x < 4704.
	if (!animName || (std::strcmp(animName, "idle") != 0 && std::strcmp(animName, "run") != 0))
		return;
	const float flip = player.facing < 0 ? -1.0f : 1.0f;
	const float cx = player.x + flip * 15.0f;
	const float cy = player.y - 26.0f + 13.0f;
	if (cy >= COLD_BREATH_MAX_Y || cx >= COLD_BREATH_MAX_X)
		return;
	const C2D_Image image = animImage(s_breath);
	if (!image.subtex)
		return;
	const float w = static_cast<float>(image.subtex->width);
	const float h = static_cast<float>(image.subtex->height);
	C2D_DrawImageAt(image, std::round(cx + offsetX - w * 0.5f), std::round(cy + offsetY - h * 0.5f),
	                0.0f, nullptr, flip, 1.0f);
}

void drawSnow()
{
	const float camL = static_cast<float>(gameview::camPixelX);
	const float camT = static_cast<float>(gameview::camPixelY);
	const float camR = camL + VIEW_WIDTH;
	const float camB = camT + VIEW_HEIGHT;
	if (camR <= SIGMA2_SNOW_RECT.left || camL >= SIGMA2_SNOW_RECT.right ||
	    camB <= SIGMA2_SNOW_RECT.top || camT >= SIGMA2_SNOW_RECT.bottom)
		return;

	// FX/Snowflakes (snowflakeFar.tscn): 3 s lifetime, gravity (0, 90), speed_scale 0.8.
	constexpr int COUNT = 48;
	constexpr float LIFETIME = 3.0f;
	constexpr float CELL_W = 512.0f;
	constexpr float CELL_H = 256.0f;
	constexpr float TWO_PI = 6.2831853f;
	const float time = static_cast<float>(s_snowTicks) * (0.8f / 60.0f);

	for (int i = 0; i < COUNT; ++i)
	{
		unsigned h = static_cast<unsigned>(i + 1) * 2654435761u ^ 0x9E3779B9u;
		const auto next = [&h]() {
			h ^= h << 13;
			h ^= h >> 17;
			h ^= h << 5;
			return static_cast<float>(h & 1023u) * (1.0f / 1024.0f);
		};
		const float startX = next() * CELL_W;
		const float startY = next() * CELL_H;
		const float angle = next() * TWO_PI;
		const float speed = 8.0f + next() * 34.0f;
		const float age = std::fmod(time + next() * LIFETIME, LIFETIME);
		const float life = age * (1.0f / LIFETIME);
		float alpha = life < 0.16f ? life / 0.16f : life < 0.90f ? 1.0f : 1.0f - (life - 0.90f) / 0.10f;
		alpha *= 220.0f;
		if (alpha < 8.0f)
			continue;

		const float worldX = startX + std::cos(angle) * speed * age;
		const float worldY = startY + std::sin(angle) * speed * age + 0.5f * 90.0f * age * age;
		float px = std::fmod(worldX - camL, CELL_W);
		float py = std::fmod(worldY - camT, CELL_H);
		if (px < 0.0f)
			px += CELL_W;
		if (py < 0.0f)
			py += CELL_H;
		px = std::floor(px);
		py = std::floor(py);

		const u32 color = C2D_Color32(235, 244, 255, static_cast<u8>(alpha));
		const int shimmer = ((s_snowTicks / 12) + i) & 3;
		const bool cross = shimmer == 2;
		for (float dy = 0.0f; dy < static_cast<float>(VIEW_HEIGHT); dy += CELL_H)
		{
			const float wy = camT + py + dy;
			if (wy < SIGMA2_SNOW_RECT.top || wy > SIGMA2_SNOW_RECT.bottom)
				continue;
			const float sy = static_cast<float>(VIEW_Y) + py + dy;
			if (sy >= static_cast<float>(VIEW_BOTTOM))
				continue;
			for (float dx = 0.0f; dx < static_cast<float>(VIEW_WIDTH); dx += CELL_W)
			{
				const float wx = camL + px + dx;
				if (wx < SIGMA2_SNOW_RECT.left || wx > SIGMA2_SNOW_RECT.right)
					continue;
				const float sx = static_cast<float>(VIEW_X) + px + dx;
				if (sx >= static_cast<float>(VIEW_RIGHT))
					continue;
				if (cross)
				{
					C2D_DrawRectSolid(sx + 1.0f, sy, 0.0f, 1.0f, 3.0f, color);
					C2D_DrawRectSolid(sx, sy + 1.0f, 0.0f, 3.0f, 1.0f, color);
				}
				else
					C2D_DrawRectSolid(sx, sy, 0.0f, 2.0f, 2.0f, color);
			}
		}
	}
}

void drawWaterBubbles(float offsetX, float offsetY)
{
	const Sigma2AnimDef& clip = sigma2Anims[SIGMA2_WATER_BUBBLE];
	const int frameTicks = sigma2AnimSteps[clip.start].ticks;
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* fx = vfxAt(i);
		if (!fx || fx->anim != VFX_WATER_BUBBLE)
			continue;
		const int age = static_cast<int>(std::round((fx->lifeTotal - fx->life) * 60.0f));
		const int frame = (age / frameTicks) % clip.count;
		const float sway = ((age / SIGMA2_WATER_BUBBLE_SWAY_TICKS) % 2) * 2.0f;
		drawWaterFrame({ SIGMA2_WATER_BUBBLE, frame, 0 }, fx->x + sway, fx->y, offsetX, offsetY);
	}
}

void drawWaterSurface(float offsetX, float offsetY)
{
	if (s_water.splashing)
		drawWaterFrame(s_water.splash, s_water.splashX, s_water.splashY + SIGMA2_WATER_SPLASH_Y,
		               offsetX, offsetY, SIGMA2_WATER_SPLASH_ALPHA, SIGMA2_WATER_IS_SWAMP);
	if (water::contact().surface && s_water.wadingDelay == 0)
		drawWaterFrame(s_water.wading, s_water.wadingX, s_water.wadingY + SIGMA2_WATER_WADING_Y,
		               offsetX, offsetY, SIGMA2_WATER_WADING_ALPHA, SIGMA2_WATER_IS_SWAMP);
}

void submitLights()
{
	if (!lighting::waterLightsActive())
		return;
	using namespace gameview;
	constexpr unsigned receiverMask = TERRAIN_MASK | SIGMA2_PLAYER_SELF_LIGHT.mask;
	for (const auto& light : sigma2Lights)
	{
		if (!light.activeByDefault)
			continue;
		const float radius = light.cullRadius;
		const unsigned mask = light.mask & receiverMask;
		if (!mask ||
		    light.x + radius < camPixelX || light.x - radius > camPixelX + VIEW_WIDTH ||
		    light.y + radius < camPixelY || light.y - radius > camPixelY + VIEW_HEIGHT)
			continue;
		lighting::addWaterLight(light.x, light.y, light.rx, light.ry, light.angle, light.rgb,
		                        mask, sigma2LightSamples[light.gradient],
		                        SIGMA2_LIGHT_GRADIENT_SIZE, SIGMA2_LIGHT_GRADIENT_SIZE);
	}
	s_lightTileX = static_cast<int>(std::floor(float(camPixelX) / STAGE_TILE_SIZE));
	s_lightTileY = static_cast<int>(std::floor(float(camPixelY) / STAGE_TILE_SIZE));
	const Stage& map = *stageGet();
	const float ambient = ambientGain();
	for (int layer = 0; layer < TERRAIN_LAYERS; ++layer)
	{
		if (sigma2TerrainMasks[layer] == 0)
			continue;
		for (int y = 0; y < LIGHT_ROWS; ++y)
			for (int x = 0; x < LIGHT_COLUMNS; ++x)
				s_terrainTints[layer][y][x] = terrainVertex(layer, s_lightTileX + x, s_lightTileY + y,
				                                          ambient, map.layers[layer]);
	}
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
	return shadeByte(1.0f - (rgb[0] + rgb[1] + rgb[2]) * (sigmaLighting::DISPLAY_GAIN / 3.0f));
}

void clearExtraSolids()
{
	for (int i = 0; i < EXTRA_SOLID_SLOTS; ++i)
		propsSetExtraSolid(i, false, 0.0f, 0.0f, 0.0f, 0.0f);
}

} // namespace sigma2
