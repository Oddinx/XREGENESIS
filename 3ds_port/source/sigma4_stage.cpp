#include "sigma4_stage.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "boss_sigmawolf.h"
#include "audio_manifest.h"
#include "collectibles.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "ladder.h"
#include "lighting.h"
#include "player_internal.h"
#include "props.h"
#include "sigma4_art.h"
#include "sigma4_collision.h"
#include "sigma4_internal.h"
#include "sigma4_lights.h"
#include "sigma4_progression.h"
#include "stage.h"
#include "stage_flow.h"

namespace sigma4 {
namespace {

using namespace gameview;

constexpr int DOOR_SLOT = 0;
constexpr int WALL_FIRST_SLOT = 1;
constexpr int CAMERA_ZONES = sizeof(sigma4CameraZones) / sizeof(*sigma4CameraZones);
constexpr int WALL_COUNT = sizeof(sigma4NoClimbWalls) / sizeof(*sigma4NoClimbWalls);
constexpr float DOOR_WALK_SPEED = 20.0f;
// LCD calibration for the two surfaces highlighted in the corridor before the arena.
constexpr float CORRIDOR_FIXTURE_GAIN = 0.72f;
constexpr unsigned BACK_MASK = 4, FLOOR_MASK = 16, PLAYER_MASK = 2;
constexpr int LIGHT_COLUMNS = VIEW_WIDTH / STAGE_TILE_SIZE + 2;
constexpr int LIGHT_ROWS = (VIEW_HEIGHT + STAGE_TILE_SIZE - 1) / STAGE_TILE_SIZE + 2;

enum class LightFade { Idle, Down, Up };

CameraZone s_zones[CAMERA_ZONES];
BossDoorCrossing s_crossing;
SpriteAnim s_doorAnim, s_doorFx[2], s_lifeAnim, s_swingAnim;
bool s_doorOpen, s_doorPassed, s_checkpointDoor, s_finalArena;
float s_ambient, s_swingAngle;
LightFade s_fade;
int s_tileX, s_tileY;
u32 s_terrainLight[2][LIGHT_ROWS][LIGHT_COLUMNS];

u8 shadeByte(float gain)
{
	return static_cast<u8>(std::round(255.0f * std::max(0.0f, std::min(gain, 1.0f))));
}

bool doorSolid()
{
	return !s_finalArena && (s_checkpointDoor || bossDoorSolid(s_doorOpen, s_doorAnim.frame));
}

void syncSolids()
{
	const auto& door = sigma4DoorSolid;
	propsSetExtraSolid(DOOR_SLOT, doorSolid(), door.left, door.top, door.right, door.bottom, false);
	for (int i = 0; i < WALL_COUNT; ++i)
	{
		const auto& wall = sigma4NoClimbWalls[i];
		propsSetExtraSolid(WALL_FIRST_SLOT + i, s_finalArena, wall.left, wall.top, wall.right, wall.bottom, false);
	}
}

void resetCameraZones()
{
	for (int i = 0; i < CAMERA_ZONES; ++i)
	{
		s_zones[i] = sigma4CameraZones[i];
		const bool enabled = i == SIGMA4_ZONE_5 ? s_finalArena
		                   : sigma4CameraEnabled[i] && !(s_finalArena && (i == SIGMA4_ZONE_3 || i == SIGMA4_ZONE_4));
		if (!enabled)
			s_zones[i].activation = {};
	}
}

void submit(const Sigma4Light& light)
{
	constexpr int size = SIGMA4_LIGHT_SIZE;
	lighting::addWaterLight(light.x, light.y, light.rx, light.ry, light.angle,
	                        light.rgb, light.mask, sigma4LightSamples[light.profile], size, size);
}

lighting::BeamColor playerLight(const Player& player)
{
	const float offsetY = gameStateIsZeroActive() ? sigmaLighting::ZERO_SELF_LIGHT_Y : SIGMA4_PLAYER_LIGHT_Y;
	return lighting::waterBeamColor(player.x, player.y + offsetY, PLAYER_MASK);
}

void updateLightFade(float dt)
{
	if (s_fade == LightFade::Down)
	{
		s_ambient = std::min(s_ambient + SIGMA4_FADE_DOWN_RATE * dt, SIGMA4_FADE_DOWN_LIMIT);
		if (s_ambient == SIGMA4_FADE_DOWN_LIMIT)
			s_fade = LightFade::Idle;
	}
	else if (s_fade == LightFade::Up)
	{
		s_ambient = std::max(s_ambient - SIGMA4_FADE_UP_RATE * dt, SIGMA4_FADE_UP_LIMIT);
		if (s_ambient == SIGMA4_FADE_UP_LIMIT)
			s_fade = LightFade::Idle;
	}
}

void advance(SpriteAnim& anim)
{
	animAdvance(anim, sigma4PropClips, sigma4PropSteps);
}

} // namespace

void start()
{
	s_finalArena = false;
	resetCameraZones();
	cameraSetEncounterZone(nullptr, -1);
	cameraSetZones(s_zones, CAMERA_ZONES);
}

void reset(Player& player, int checkpoint, int warp)
{
	const bool warpToArena = warp == gameflow::SIGMA4_FINAL_ARENA_WARP;
	s_crossing = {};
	s_checkpointDoor = checkpoint == SIGMA4_FINAL_CHECKPOINT;
	// Godot's checkpoint_door latches the door and enables the closed collision.
	s_doorOpen = false;
	s_doorPassed = s_checkpointDoor;
	s_doorAnim = { SIGMA4_DOOR_DEFAULT, 0, 0 };
	for (auto& fx : s_doorFx)
		fx = { SIGMA4_DOOR_FX, 0, 0 };
	s_lifeAnim = { SIGMA4_LIFE, 0, 0 };
	s_swingAnim = { SIGMA4_SWING, 0, 0 };
	s_swingAngle = 0.0f;
	s_ambient = SIGMA4_AMBIENT_ENERGY;
	s_fade = LightFade::Idle;
	if (s_checkpointDoor && !warpToArena)
		fadeLightsDown();
	setFinalArena(warpToArena);
	ladderBind(nullptr, 0);
	const auto& target = gameflow::SIGMA4_WARP_TARGETS[warp >= 0 ? warp : checkpoint];
	playerResetAt(&player, target.x, target.y);
	resetBackground();
}

void afterReset(int checkpoint, int)
{
	gameStateRefillWeaponAmmo();
	collectiblesReset();
	collectiblesSetStage(nullptr);
	for (const auto& pickup : sigma4Pickups)
		pickupsSpawnPlaced(pickup.kind, pickup.x, pickup.y);
	if (checkpoint != SIGMA4_FINAL_CHECKPOINT)
		audioSetBgm(SIGMA4_BGM_TRACK);
}

bool reachedCheckpoint(const Player& player, int checkpoint)
{
	// Checkpoint 2 is set by the Velguarder encounter in Phase 2.
	return checkpoint == 0 && player.x - SIGMA4_PLAYER_ORIGIN_X > SIGMA4_CHECKPOINT_X;
}

void setFinalArena(bool enabled)
{
	s_finalArena = enabled;
	if (enabled)
		s_crossing = {};
	stageSetCollisionOverride(enabled ? sigma4FinalCollision : nullptr, sigma4FinalShapes,
	                          sizeof(sigma4FinalShapes) / sizeof(*sigma4FinalShapes));
	resetCameraZones();
	syncSolids();
}

bool finalArena() { return s_finalArena; }

void startFinalBoss()
{
	setFinalArena(true);
	wolf::spawn();
}
void fadeLightsDown() { s_fade = LightFade::Down; }
void fadeLightsUp() { s_fade = LightFade::Up; }

bool doorActive(int* direction, bool* walking)
{
	return s_crossing.active(direction, walking);
}

void updateDoor(Player& player, bool worldFrozen)
{
	if (worldFrozen || s_finalArena || s_checkpointDoor)
		return;
	s_crossing.update(sigma4Door, player, s_doorOpen, s_doorPassed, s_doorAnim.frame,
	                  [](bool open) { animPlay(s_doorAnim, open ? SIGMA4_DOOR_OPEN : SIGMA4_DOOR_CLOSED); },
	                  [] { advance(s_doorAnim); });
	syncSolids();
}

void walkThroughDoor(Player& player, int direction, float dt)
{
	const float fall = player.vy;
	player.vx = direction * DOOR_WALK_SPEED;
	player.vy = 0.0f;
	moveAndCollide(&player, dt, player.onGround, player.y);
	player.vx = 0.0f;
	player.vy = player.onGround ? 0.0f : fall;
}

void constrainPlayer(Player& player)
{
	if (doorSolid())
		bossDoorConstrain(player, sigma4Door.x, sigma4DoorSolid);
}

void updateAmbient(const Player&, float dt)
{
	updateLightFade(dt);
	updateBackground(dt);
	advance(s_lifeAnim);
	for (auto& fx : s_doorFx)
		advance(fx);
	advance(s_swingAnim);
	// The hidden lamp's clip still drives the beam, as in swinging_light.gd.
	constexpr int degrees[] = { 0, 3, 6, 9, 6, 3, 0, -3, -6, -9, -6, -3 };
	constexpr float radiansPerDegree = 3.14159265359f / 180.0f;
	s_swingAngle += (degrees[s_swingAnim.frame] * radiansPerDegree - s_swingAngle) * 0.1f;
}

float ambientGain()
{
	return gameState.lightsEnabled ? 1.0f - s_ambient : 1.0f;
}

u32 scaledTint(float red, float green, float blue)
{
	constexpr float gain = sigmaLighting::DISPLAY_GAIN / lighting::WATER_TERRAIN_TINT_SCALE;
	return C2D_Color32(shadeByte(red * gain), shadeByte(green * gain), shadeByte(blue * gain), 255);
}

void drawDoors(float ox, float oy)
{
	if (s_finalArena)
		return;
	const float x = sigma4DoorPosition[0], y = sigma4DoorPosition[1];
	const bool showFx = !s_doorOpen && !s_doorPassed;
	if (!gameState.lightsEnabled)
	{
		drawProp(s_doorAnim, x + ox, y + oy);
		if (showFx)
		{
			drawProp(s_doorFx[0], x + ox, y + oy - 18.0f);
			drawProp(s_doorFx[1], x + ox, y + oy + 18.0f, nullptr, 3.14159265359f);
		}
		return;
	}

	const C2D_Image image = propImage(s_doorAnim);
	if (!image.subtex)
		return;
	const Tex3DS_SubTexture& uv = *image.subtex;
	const float left = std::round(x + ox - uv.width * 0.5f);
	const float top = std::round(y + oy - uv.height * 0.5f);
	if (left + uv.width <= VIEW_X || left >= VIEW_RIGHT || top + uv.height <= VIEW_Y || top >= VIEW_BOTTOM)
		return;

	const auto beam = lighting::waterBeamColor(x, y, PLAYER_MASK);
	const float ambient = ambientGain();
	const auto tintAt = [&](u8 sample) {
		const float gain = ambient + sample / 255.0f;
		return scaledTint((gain + beam.rgb[0]) * CORRIDOR_FIXTURE_GAIN,
		                  (gain + beam.rgb[1]) * CORRIDOR_FIXTURE_GAIN,
		                  (gain + beam.rgb[2]) * CORRIDOR_FIXTURE_GAIN);
	};
	constexpr int patch = SIGMA4_DOOR_LIGHT_PATCH;
	constexpr int rows = sizeof(sigma4DoorLightSamples) / sizeof(*sigma4DoorLightSamples) - 1;
	constexpr int columns = sizeof(sigma4DoorLightSamples[0]) - 1;
	const float du = (uv.right - uv.left) / columns, dv = (uv.top - uv.bottom) / rows;
	u32 colors[rows + 1][columns + 1];
	for (int row = 0; row <= rows; ++row)
		for (int column = 0; column <= columns; ++column)
			colors[row][column] = tintAt(sigma4DoorLightSamples[row][column]);

	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	C2D_ImageTint tint;
	for (int row = 0; row < rows; ++row)
		for (int column = 0; column < columns; ++column)
		{
			const Tex3DS_SubTexture part = {
				patch, patch, uv.left + column * du, uv.top - row * dv,
				uv.left + (column + 1) * du, uv.top - (row + 1) * dv,
			};
			C2D_SetImageTint(&tint, C2D_TopLeft, colors[row][column], 1.0f);
			C2D_SetImageTint(&tint, C2D_TopRight, colors[row][column + 1], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotLeft, colors[row + 1][column], 1.0f);
			C2D_SetImageTint(&tint, C2D_BotRight, colors[row + 1][column + 1], 1.0f);
			C2D_DrawImageAt({ image.tex, &part }, left + column * patch, top + row * patch, 0.0f, &tint);
		}
	if (showFx)
	{
		C2D_PlainImageTint(&tint, tintAt(sigma4DoorFxLightSamples[0]), 1.0f);
		drawProp(s_doorFx[0], x + ox, y + oy - 18.0f, &tint);
		C2D_PlainImageTint(&tint, tintAt(sigma4DoorFxLightSamples[1]), 1.0f);
		drawProp(s_doorFx[1], x + ox, y + oy + 18.0f, &tint, 3.14159265359f);
	}
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

void drawPickups(const C2D_Image* images, float ox, float oy)
{
	pickupsDrawPlaced(images, propImage(s_lifeAnim), ox, oy);
}

void submitLights(const Player& player)
{
	if (!lighting::waterLightsActive())
		return;
	Sigma4Light swing = sigma4SwingLight;
	swing.angle += s_swingAngle;
	const float c = std::cos(swing.angle), s = std::sin(swing.angle);
	swing.x += c * sigma4SwingOffset[0] - s * sigma4SwingOffset[1];
	swing.y += s * sigma4SwingOffset[0] + c * sigma4SwingOffset[1];
	submit(swing);
	const float energy = SIGMA4_ENTRY_AMBIENT;
	const float radius = SIGMA4_PLAYER_BACK_RADIUS;
	const float backY = gameStateIsZeroActive() ? sigmaLighting::ZERO_BACK_LIGHT_Y : SIGMA4_PLAYER_LIGHT_Y;
	submit({ player.x, player.y + backY, radius, radius, 0.0f,
	         { energy, energy, energy }, BACK_MASK, 0 });
	for (const auto& light : sigma4Lights)
		submit(light);

	s_tileX = static_cast<int>(std::floor(float(camPixelX) / STAGE_TILE_SIZE));
	s_tileY = static_cast<int>(std::floor(float(camPixelY) / STAGE_TILE_SIZE));
	const float ambient = ambientGain();
	for (int m = 0; m < 2; ++m)
		for (int j = 0; j < LIGHT_ROWS; ++j)
			for (int i = 0; i < LIGHT_COLUMNS; ++i)
			{
				const auto beam = lighting::waterBeamVertex(s_tileX + i, s_tileY + j, m ? FLOOR_MASK : BACK_MASK);
				constexpr float point = sigmaLighting::TERRAIN_POINT_GAIN;
				s_terrainLight[m][j][i] = scaledTint(ambient + beam.rgb[0] * point,
				                                    ambient + beam.rgb[1] * point, ambient + beam.rgb[2] * point);
			}
}

void terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4])
{
	const int x = tileX - s_tileX, y = tileY - s_tileY;
	const auto& grid = s_terrainLight[sigma4TerrainMasks[layer] == FLOOR_MASK];
	// Godot's two-tile fixture below WallLight18 has a cap on Mid and a hanging section on Front.
	const bool fixture = tileX >= 47 && tileX <= 48 &&
	                     ((layer == SIGMA4_MID_LAYER && tileY >= -55 && tileY <= -49) ||
	                      (layer == SIGMA4_FRONT_LAYER && tileY >= -49 && tileY <= -42));
	// drawStageLayers stores the light corners as 0xRRGGBB.
	const u32 rgba[] = { grid[y][x], grid[y][x + 1], grid[y + 1][x], grid[y + 1][x + 1] };
	for (int i = 0; i < 4; ++i)
	{
		u32 red = rgba[i] & 255u;
		u32 green = (rgba[i] >> 8) & 255u;
		u32 blue = (rgba[i] >> 16) & 255u;
		if (fixture)
		{
			red = static_cast<u32>(red * CORRIDOR_FIXTURE_GAIN + 0.5f);
			green = static_cast<u32>(green * CORRIDOR_FIXTURE_GAIN + 0.5f);
			blue = static_cast<u32>(blue * CORRIDOR_FIXTURE_GAIN + 0.5f);
		}
		corners[i] = (red << 16) | (green << 8) | blue;
	}
}

u32 playerLightTint(const Player& player)
{
	const float base = ambientGain() + SIGMA4_ENTRY_AMBIENT;
	const auto beam = playerLight(player);
	return scaledTint(base + beam.rgb[0], base + beam.rgb[1], base + beam.rgb[2]);
}

u8 playerShade(const Player& player)
{
	if (!gameState.lightsEnabled)
		return 0;
	const auto beam = playerLight(player);
	const float gain = ambientGain() + SIGMA4_ENTRY_AMBIENT + (beam.rgb[0] + beam.rgb[1] + beam.rgb[2]) / 3.0f;
	return shadeByte(1.0f - gain * sigmaLighting::DISPLAY_GAIN);
}

} // namespace sigma4
