#include "sigma1_stage.h"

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
#include "sigma1_contacts.h"
#include "sigma1_dialog.h"
#include "sigma1_internal.h"
#include "sigma1_lights.h"
#include "sigma1_progression.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_intro_dialog.h"
#include "upgrade_pod.h"
#include "vfx.h"

namespace sigma1 {
namespace {

constexpr int INTRO_DELAY_TICKS = 120; // sigma1_level.gd: dialog.play_dialog(..., 2.0)
constexpr float DOOR_WALK_SPEED = 20.0f;
constexpr int SPIKE_DAMAGE_HP = 99;
constexpr int TALL_DOOR_OPEN_CLEAR_FRAME = 21;
constexpr int TALL_DOOR_CLOSE_SOLID_FRAME = 4;
constexpr int LIGHT_COLUMNS = (VIEW_WIDTH + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int LIGHT_ROWS = (VIEW_HEIGHT + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;
constexpr int DOOR_COUNT = sizeof(sigma1Doors) / sizeof(*sigma1Doors);
constexpr int TALL_DOOR_COUNT = sizeof(sigma1TallDoors) / sizeof(*sigma1TallDoors);
constexpr int WALL_SLOT = DOOR_COUNT + TALL_DOOR_COUNT;
constexpr int EXTRA_SOLID_SLOTS = WALL_SLOT + 1;
constexpr int TERRAIN_LAYERS = sizeof(sigma1TerrainMasks) / sizeof(*sigma1TerrainMasks);
constexpr unsigned TERRAIN_MASK =
	sigma1TerrainMasks[0] | sigma1TerrainMasks[1] | sigma1TerrainMasks[2] |
	sigma1TerrainMasks[3] | sigma1TerrainMasks[4] | sigma1TerrainMasks[5];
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

CameraZone s_cameraZones[SIGMA1_CAMERA_ZONE_COUNT];
Door s_doors[DOOR_COUNT];
TallDoor s_tallDoors[TALL_DOOR_COUNT];
BossDoorCrossing s_crossing;
SpriteAnim s_life;
WaterEffects s_water;
StageIntroDialog s_introDialog(sigma1IntroLines);
bool s_shutDoorAfterVile;
bool s_hadoukenAreaActive;
collision::Rect s_podSolids[UPGRADE_POD_SOLID_COUNT];
int s_lightTileX, s_lightTileY;
u32 s_terrainTints[TERRAIN_LAYERS][LIGHT_ROWS][LIGHT_COLUMNS];

void syncSolids()
{
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& rect = sigma1Doors[i].solid;
		propsSetExtraSolid(i, s_doors[i].solid(), rect.left, rect.top, rect.right, rect.bottom);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& rect = sigma1TallDoors[i].solid;
		propsSetExtraSolid(DOOR_COUNT + i, s_tallDoors[i].solid, rect.left, rect.top, rect.right, rect.bottom);
	}
}

void resetCameraZones()
{
	for (int i = 0; i < SIGMA1_CAMERA_ZONE_COUNT; ++i)
	{
		s_cameraZones[i] = sigma1CameraZones[i];
		if (!sigma1CameraZoneInitiallyEnabled[i])
			s_cameraZones[i].activation = { 0.0f, 0.0f, 0.0f, 0.0f };
	}
	// Match CameraZoneNodeVile1's left framing edge (1648.58) so enabling VileDefeated never
	// pulls left into the corridor behind the closed Door2 or clips TallDoor off the right edge.
	const WorldRect& vile1 = sigma1CameraZones[SIGMA1_ZONE_VILE1].limits;
	s_cameraZones[SIGMA1_ZONE_VILE_DEFEATED].limits.left =
		(vile1.left + vile1.right - CAMERA_WIDTH) * 0.5f;
}

// Old 3DS display compensation, applied after Sigma 1's authored lighting.
using sigmaLighting::TERRAIN_POINT_GAIN;

u8 shadeByte(float value)
{
	return static_cast<u8>(std::min(1.0f, std::max(0.0f, value)) * 255.0f + 0.5f);
}

void playerLight(const Player& player, float (&rgb)[3])
{
	const auto& self = SIGMA1_PLAYER_SELF_LIGHT;
	const float base = ambientGain() + self.energy;
	const auto beam = lighting::waterBeamColor(player.x, player.y + self.y, self.mask);
	for (int i = 0; i < 3; ++i)
		rgb[i] = (base + beam.rgb[i]) * DISPLAY_GAIN;
}

u32 terrainVertex(int layer, int tileX, int tileY, float ambient, const StageLayer& map)
{
	const auto beam = lighting::waterBeamVertex(tileX, tileY, sigma1TerrainMasks[layer]);
	constexpr float divisor = 255.0f * lighting::WATER_TERRAIN_TINT_SCALE;
	const u32 r = shadeByte((ambient + beam.rgb[0] * TERRAIN_POINT_GAIN) * DISPLAY_GAIN * map.red / divisor);
	const u32 g = shadeByte((ambient + beam.rgb[1] * TERRAIN_POINT_GAIN) * DISPLAY_GAIN * map.green / divisor);
	const u32 b = shadeByte((ambient + beam.rgb[2] * TERRAIN_POINT_GAIN) * DISPLAY_GAIN * map.blue / divisor);
	return (r << 16) | (g << 8) | b;
}

float waterSurfaceY(const water::Zone* zone)
{
	if (!zone)
		return 0.0f;
	const ptrdiff_t index = zone - sigma1WaterZones;
	if (index >= 0 && index < SIGMA1_WATER_ZONE_COUNT)
		return sigma1WaterSurfaceY[index];
	return (zone->surface.top + zone->surface.bottom) * 0.5f;
}

void spawnBubble(float x, float y, float speed, const water::Zone* zone)
{
	const float popY = zone ? zone->surface.bottom + 3.0f : y - 64.0f;
	const float life = std::min((y - popY) / speed, SIGMA1_WATER_BUBBLE_LIFE);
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
		s_water.breathDelay = SIGMA1_WATER_BREATH_TICKS;
		spawnBubbleBurst(player, ENTRY_BUBBLES,
		                 ENTRY_BUBBLES + sizeof(ENTRY_BUBBLES) / sizeof(*ENTRY_BUBBLES), zone);
		return;
	}
	if (s_water.entryTicks < SIGMA1_WATER_ENTRY_SECOND_TICKS)
	{
		++s_water.entryTicks;
		if (s_water.entryTicks == SIGMA1_WATER_ENTRY_FIRST_TICKS ||
		    s_water.entryTicks == SIGMA1_WATER_ENTRY_SECOND_TICKS)
			spawnBubbleBurst(player, FOLLOWUP_BUBBLES,
			                 FOLLOWUP_BUBBLES + sizeof(FOLLOWUP_BUBBLES) / sizeof(*FOLLOWUP_BUBBLES), zone);
	}
	if (--s_water.breathDelay == 0)
	{
		const bool toRight = (player.facing > 0) != (player.wallSliding != 0);
		spawnBubble(player.x - PLAYER_GODOT_X_OFFSET + (toRight ? 30.0f : 10.0f),
		            player.y - 27.0f, 75.0f, zone);
		s_water.breathDelay = SIGMA1_WATER_BREATH_TICKS;
	}
}

void triggerSplash(float x, float y)
{
	if (s_water.splashing && s_water.splash.frame <= 1)
		return;
	s_water.splash = { SIGMA1_WATER_SPLASH, 0, 0 };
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
	s_water.sampleDelay = SIGMA1_WATER_WADING_SAMPLE_TICKS;
	s_water.wadingDelay = SIGMA1_WATER_WADING_DELAY_TICKS;
	s_water.wadingBubbleDelay = 0;
}

void updateWading(const Player& player, const water::Zone* zone)
{
	if (s_water.wadingDelay > 0 && --s_water.wadingDelay > 0)
		return;
	const bool moving = player.x != s_water.sampledX;
	s_water.wadingX = player.x + SURFACE_X_OFFSET;
	s_water.wadingY = waterSurfaceY(zone);
	animPlay(s_water.wading, moving ? SIGMA1_WATER_MOVING : SIGMA1_WATER_STILL);
	animAdvance(s_water.wading, sigma1Anims, sigma1AnimSteps);
	if (moving && s_water.wadingBubbleDelay == 0)
		s_water.wadingBubbleDelay = SIGMA1_WATER_WADING_BUBBLES_TICKS;
	else if (s_water.wadingBubbleDelay > 0 && --s_water.wadingBubbleDelay == 0 && moving)
	{
		spawnBubble(player.x + (player.facing < 0 ? 6.0f : -10.0f), player.y - 4.0f, 32.0f, zone);
		spawnBubble(player.x, player.y - 4.0f, 19.0f, zone);
	}
	if (--s_water.sampleDelay == 0)
	{
		s_water.sampledX = player.x;
		s_water.sampleDelay = SIGMA1_WATER_WADING_SAMPLE_TICKS;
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

} // namespace

float ambientGain()
{
	return gameState.lightsEnabled ? 1.0f - SIGMA1_AMBIENT_ENERGY : 1.0f;
}

u32 scaledLightTint(float red, float green, float blue)
{
	constexpr float scale = lighting::WATER_TERRAIN_TINT_SCALE;
	return C2D_Color32(shadeByte(red / scale), shadeByte(green / scale), shadeByte(blue / scale), 255);
}

void setCameraZoneEnabled(int zoneId, bool enabled)
{
	if (zoneId < 0 || zoneId >= SIGMA1_CAMERA_ZONE_COUNT)
		return;
	s_cameraZones[zoneId].activation = enabled ? sigma1CameraZones[zoneId].activation
	                                           : WorldRect{ 0.0f, 0.0f, 0.0f, 0.0f };
}

void openTallDoor()
{
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		s_tallDoors[i].open = true;
		animPlay(s_tallDoors[i].anim, sigma1TallDoors[i].open);
	}
}

void closeTallDoor()
{
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		s_tallDoors[i].open = false;
		animPlay(s_tallDoors[i].anim, sigma1TallDoors[i].close);
	}
}

void start()
{
	resetCameraZones();
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(s_cameraZones, SIGMA1_CAMERA_ZONE_COUNT);
	s_introDialog.reset();
}

void reset(Player& player, int checkpoint, int warp)
{
	resetCameraZones();
	s_crossing = {};
	s_life = { SIGMA1_EXTRA_LIFE, 0, 0 };
	s_shutDoorAfterVile = checkpoint >= 2;

	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& placement = sigma1Doors[i];
		// Godot's door.checkpoint_door() starts Door closed and locked at checkpoint 1.
		const bool checkpointDoor = checkpoint > 0 && placement.checkpoint == checkpoint;
		s_doors[i] = { false, checkpointDoor, { placement.idle, 0, 0 } };
	}

	const bool tallClosed = checkpoint >= 2;
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& placement = sigma1TallDoors[i];
		if (tallClosed)
		{
			const int lastFrame = sigma1Anims[placement.close].count - 1;
			s_tallDoors[i] = { false, true, { placement.close, lastFrame, 0 } };
		}
		else
			s_tallDoors[i] = { true, false, { placement.idle, 0, 0 } };
	}

	syncSolids();
	const auto& wall = SIGMA1_NO_CLIMB_WALL;
	propsSetExtraSolid(WALL_SLOT, true, wall.left, wall.top, wall.right, wall.bottom, false);
	ladderBind(sigma1Ladders, sizeof(sigma1Ladders) / sizeof(*sigma1Ladders), true);

	// Replicate hadouken_area.gd / upgrade_pod.gd visibility rules on every stage load/reset.
	const bool everything = gameStateEverythingCollected();
	const bool hasHadouken = (gameState.upgradesUnlocked & UPGRADE_HADOUKEN) != 0;
	const bool forcePod = gameStateDebugHadoukenPod;
	const bool podVisible = !hasHadouken && (forcePod ||
	                        (everything && (gameState.totalDeaths == 0 || gameState.hadoukenPlatformCount >= 3)));
	s_hadoukenAreaActive = everything && !hasHadouken && !podVisible;
	upgradePodSetActive(podVisible, forcePod);
	if (podVisible && upgradePodSolids(s_podSolids))
		worldBindPodSolids(s_podSolids, UPGRADE_POD_SOLID_COUNT);
	else
		worldBindPodSolids(nullptr, 0);

	const int slot = warp >= 0 ? warp : checkpoint;
	const auto& target = gameflow::SIGMA1_WARP_TARGETS[slot];
	playerResetAt(&player, target.x, target.y);
	if (warp == SIGMA1_POD_WARP_INDEX)
		player.facing = -1;
	else if (target.checkpoint >= 0 && target.checkpoint <= SIGMA1_FINAL_CHECKPOINT)
		player.facing = sigma1CheckpointFacing[target.checkpoint];

	s_water = {};
	s_water.wading = { SIGMA1_WATER_STILL, 0, 0 };
	s_water.entryTicks = SIGMA1_WATER_ENTRY_SECOND_TICKS;
	s_water.breathDelay = SIGMA1_WATER_BREATH_TICKS;
	resetWading(player.x, 0.0f);
	resetBackground(player);
}

void afterReset(int checkpoint, int warp)
{
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const auto& pickup : sigma1Pickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	s_introDialog.schedule(checkpoint == 0 && warp <= 0 && !gameStateSigma1Complete(), INTRO_DELAY_TICKS);
	audioSetBgm(SIGMA1_BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	const float originX = player.x - SIGMA1_PLAYER_ORIGIN_X;
	switch (checkpoint)
	{
		case 0:
			return originX >= 1432.0f;
		case 2:
			if (originX >= 1704.0f && player.y >= -1780.0f)
			{
				closeTallDoor();
				return true;
			}
			return false;
		case 4:
			return originX >= 1040.0f && player.y >= -1000.0f;
		case 6:
			return originX >= 2720.0f;
		default:
			return false;
	}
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
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		auto& door = s_tallDoors[i];
		const auto& placement = sigma1TallDoors[i];
		animAdvance(door.anim, sigma1Anims, sigma1AnimSteps);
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
	if (s_hadoukenAreaActive && player.hp > 0 &&
	    collision::overlap(collision::playerRect(player), SIGMA1_HADOUKEN_AREA))
	{
		++gameState.hadoukenPlatformCount;
		s_hadoukenAreaActive = false;
	}
	if (!s_shutDoorAfterVile && player.x - SIGMA1_PLAYER_ORIGIN_X > 2300.0f && player.y < -2100.0f)
	{
		closeTallDoor();
		s_shutDoorAfterVile = true;
		setCameraZoneEnabled(SIGMA1_ZONE_VILE_DEFEATED, false);
		setCameraZoneEnabled(SIGMA1_ZONE_VILE3, true);
	}
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		auto& door = s_doors[i];
		const auto& placement = sigma1Doors[i];
		s_crossing.update(placement.door, player, door.open, door.passed, door.anim.frame,
		                  [&](bool open) { animPlay(door.anim, open ? placement.open : placement.close); },
		                  [&] { animAdvance(door.anim, sigma1Anims, sigma1AnimSteps); });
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
		const auto& placement = sigma1Doors[i];
		if (!placement.door.vertical)
			bossDoorConstrain(player, placement.door.x, placement.solid);
		else
			constrainVerticalBox(player, placement.door.y, placement.solid);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		if (!s_tallDoors[i].solid)
			continue;
		const auto& placement = sigma1TallDoors[i];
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
	for (const WorldRect& spikes : sigma1SpikeRects)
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
	animAdvance(s_life, sigma1Anims, sigma1AnimSteps);
}

void updateWaterEffects(const Player& player, const water::Contact& previous, const water::Contact& current)
{
	if (s_water.splashing && animAdvance(s_water.splash, sigma1Anims, sigma1AnimSteps))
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
	const bool lit = gameState.lightsEnabled;
	C2D_ImageTint tint;
	if (lit)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintMult);
		const u8 shade = shadeByte(DISPLAY_GAIN);
		C2D_PlainImageTint(&tint, C2D_Color32(shade, shade, shade, 255), 1.0f);
	}
	for (int i = 0; i < DOOR_COUNT; ++i)
	{
		const auto& door = sigma1Doors[i];
		if (!enemyNearView(door.x, door.y, 40.0f))
			continue;
		const C2D_Image image = animImage(s_doors[i].anim);
		if (image.subtex)
			C2D_DrawImageAtRotated(image, std::round(door.x + offsetX), std::round(door.y + offsetY),
			                       0.0f, door.angle, lit ? &tint : nullptr);
	}
	for (int i = 0; i < TALL_DOOR_COUNT; ++i)
	{
		const auto& door = sigma1TallDoors[i];
		if (!enemyNearView(door.centerX, door.centerY, 48.0f))
			continue;
		const C2D_Image image = animImage(s_tallDoors[i].anim);
		if (image.subtex)
			C2D_DrawImageAtRotated(image, std::round(door.centerX + offsetX), std::round(door.centerY + offsetY),
			                       0.0f, door.angle, lit ? &tint : nullptr);
	}
	if (lit)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

void drawPickups(const C2D_Image* images, float offsetX, float offsetY)
{
	pickupsDrawPlaced(images, animImage(s_life), offsetX, offsetY);
}

void drawWaterBubbles(float offsetX, float offsetY)
{
	const Sigma1AnimDef& clip = sigma1Anims[SIGMA1_WATER_BUBBLE];
	const int frameTicks = sigma1AnimSteps[clip.start].ticks;
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* fx = vfxAt(i);
		if (!fx || fx->anim != VFX_WATER_BUBBLE)
			continue;
		const int age = static_cast<int>(std::round((fx->lifeTotal - fx->life) * 60.0f));
		const int frame = (age / frameTicks) % clip.count;
		const float sway = ((age / SIGMA1_WATER_BUBBLE_SWAY_TICKS) % 2) * 2.0f;
		drawWaterFrame({ SIGMA1_WATER_BUBBLE, frame, 0 }, fx->x + sway, fx->y, offsetX, offsetY);
	}
}

void drawWaterSurface(float offsetX, float offsetY)
{
	if (s_water.splashing)
		drawWaterFrame(s_water.splash, s_water.splashX, s_water.splashY + SIGMA1_WATER_SPLASH_Y,
		               offsetX, offsetY, SIGMA1_WATER_SPLASH_ALPHA);
	if (water::contact().surface && s_water.wadingDelay == 0)
		drawWaterFrame(s_water.wading, s_water.wadingX, s_water.wadingY + SIGMA1_WATER_WADING_Y,
		               offsetX, offsetY, SIGMA1_WATER_WADING_ALPHA);
}

void submitLights()
{
	if (!lighting::waterLightsActive())
		return;
	using namespace gameview;
	constexpr unsigned receiverMask = TERRAIN_MASK | SIGMA1_PLAYER_SELF_LIGHT.mask;
	for (const auto& light : sigma1Lights)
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
		                        mask, sigma1LightSamples[light.gradient],
		                        SIGMA1_LIGHT_GRADIENT_SIZE, SIGMA1_LIGHT_GRADIENT_SIZE);
	}
	s_lightTileX = static_cast<int>(std::floor(float(camPixelX) / STAGE_TILE_SIZE));
	s_lightTileY = static_cast<int>(std::floor(float(camPixelY) / STAGE_TILE_SIZE));
	const Stage& map = *stageGet();
	const float ambient = ambientGain();
	for (int layer = 0; layer < TERRAIN_LAYERS; ++layer)
	{
		if (layer == SIGMA1_WATER_BACKGROUND_LAYER)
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
	return shadeByte(1.0f - (rgb[0] + rgb[1] + rgb[2]) / 3.0f);
}

void clearExtraSolids()
{
	for (int i = 0; i < EXTRA_SOLID_SLOTS; ++i)
		propsSetExtraSolid(i, false, 0.0f, 0.0f, 0.0f, 0.0f);
}

} // namespace sigma1
