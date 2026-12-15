/* Additive light masks of the Intro Stage, the Fire Stage, and the shots. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <array>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_death.h"
#include "boss_fire.h"
#include "boss_intro.h"
#include "boss_vile.h"
#include "camera.h"
#include "dialog.h"
#include "enemies.h"
#include "fire_entities.h"
#include "fire_progression.h"
#include "game_state.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "intro_progression.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "vfx.h"
#include "weapons.h"

namespace gameview {

static void drawRadialLight(float worldX, float worldY, float rx, float ry, u32 color)
{
	const float x = worldX - camPixelX;
	const float y = worldY - camPixelY;
	if (x + rx <= 0.0f || x - rx >= VIEW_WIDTH ||
	    y + ry <= 0.0f || y - ry >= VIEW_HEIGHT)
		return;

	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	C2D_DrawImageAt(radialLight, VIEW_X + x - rx, VIEW_Y + y - ry, 0.0f, &tint,
	                2.0f * rx / radialLight.subtex->width,
	                2.0f * ry / radialLight.subtex->height);
}

static void drawSpotlight(float worldX, float worldY, float width, float height, float angle, u32 color)
{
	const float x = worldX - camPixelX;
	const float y = worldY - camPixelY;
	const float extent = 0.5f * sqrtf(width * width + height * height);
	if (x + extent <= 0.0f || x - extent >= VIEW_WIDTH ||
	    y + extent <= 0.0f || y - extent >= VIEW_HEIGHT)
		return;

	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, color, 1.0f);
	C2D_DrawImageAtRotated(spotlight, VIEW_X + x, VIEW_Y + y, 0.0f, angle, &tint,
	                       width / spotlight.subtex->width, height / spotlight.subtex->height);
}

static void drawRoomLights()
{
	// FX/SpotLight uses triangleGradientSoft at scale 0.15 and rotates it upward.
	const u32 cool = C2D_Color32(82, 167, 213, 96);
	drawSpotlight(-112, -102, 165.0f, 165.0f, 3.14159f, cool);
	drawSpotlight(2, -102, 165.0f, 165.0f, 3.14159f, cool);

	// FX/GreenLights has two lights on the floor and two at the console screens.
	const u32 floorGreen = C2D_Color32(25, 193, 130, 78);
	drawRadialLight(-112, -11, 32.0f, 32.0f, floorGreen);
	drawRadialLight(-1, -11, 32.0f, 32.0f, floorGreen);
	const u32 screenGreen = C2D_Color32(40, 201, 161, 54);
	drawRadialLight(-168, -46, 32.0f, 32.0f, screenGreen);
	drawRadialLight(56, -45, 32.0f, 32.0f, screenGreen);

	// The warm lights below the floor are part of FX/OrangeLights.
	static constexpr int orange[][2] = { {89, 42}, {-7, 41}, {-105, 41}, {-200, 43} };
	for (const auto& light : orange)
		drawRadialLight(light[0], light[1], 32.0f, 32.0f, C2D_Color32(240, 128, 70, 68));

	// The red fixtures and the glass of the console screens emit their own light.
	static constexpr int red[][2] = { {-121, -20}, {-249, -31}, {8, -21}, {152, -30} };
	for (const auto& light : red)
		drawRadialLight(light[0], light[1], 25.6f, 25.6f, C2D_Color32(199, 67, 99, 41));
	drawRadialLight(-56, -134, 32.0f, 27.0f, C2D_Color32(255, 80, 117, 130));
	const u32 screenGlow = C2D_Color32(48, 219, 176, 28);
	drawRadialLight(-168, -46, 28.0f, 29.0f, screenGlow);
	drawRadialLight(56, -45, 28.0f, 29.0f, screenGlow);
}

struct Streetlight
{
	int headX, headY;
	int beamX, beamY;
	int roadX, roadY;
};

// FX/LampLights origins and Landscape/BridgeLights sprite centers.
static constexpr Streetlight FRONT_STREETLIGHTS[] = {
	{1413, -807, 1339, -730, 1320, -685}, {2264, -773, 2188, -697, 2169, -653},
	{3511, -901, 3435, -827, 3416, -768}, {4276, -903, 4203, -826, 4175, -749},
	{4550, -903, 4473, -821, 4454, -781}, {5108, -824, 5035, -749, 5014, -703},
	{6660, -856, 6589, -779, 6573, -722}
};

struct RearStreetlight { int headX, headY, roadX, roadY; };
static constexpr RearStreetlight REAR_STREETLIGHTS[] = {
	{1772, -796, 1720, -717}, {2477, -733, 2424, -653}, {3277, -828, 3225, -747},
	{4397, -859, 4345, -781}, {4909, -812, 4857, -733}, {5868, -717, 5815, -637},
	{6462, -781, 6440, -748}
};

static void drawStreetlightBeam(float left, float top, float scale, bool rear)
{
	const float x = left - camPixelX;
	const float y = top - camPixelY;
	const float width = streetlightBeam.subtex->width * scale;
	const float height = streetlightBeam.subtex->height * scale;
	if (x + width <= 0.0f || x >= VIEW_WIDTH || y + height <= 0.0f || y >= VIEW_HEIGHT)
		return;

	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(251, 242, 54, rear ? 10 : 14), 1.0f);
	C2D_DrawImageAt(streetlightBeam, VIEW_X + x, VIEW_Y + y, 0.0f, &tint, scale, scale);
}

static void drawRoadPool(int x, int roadY, bool rear)
{
	const int radius = rear ? 30 : 48;
	if (x + radius <= camPixelX || x - radius >= camPixelX + VIEW_WIDTH ||
	    roadY + 24 <= camPixelY || roadY - 24 >= camPixelY + VIEW_HEIGHT)
		return;

	const int floorY = worldColumnFloor(x, roadY - 4);
	if (floorY <= roadY + 4)
		drawRadialLight(x, floorY + 3, radius, rear ? 11.0f : 17.0f,
		                C2D_Color32(251, 226, 161, rear ? 28 : 50));
}

static void drawHighwayLights()
{
	// FX/BridgeLights uses a 64 px mask at scale 1.7 to light the supports.
	static constexpr int supports[][2] = {
		{1135, -638}, {1280, -640}, {1425, -638}, {1568, -638}, {1713, -670}, {1824, -671},
		{1936, -669}, {2128, -606}, {2272, -606}, {2400, -605}, {2544, -607}, {3520, -734},
		{3695, -702}, {3840, -702}, {3984, -701}, {4128, -702}, {4288, -734}, {4433, -732},
		{4561, -734}, {4705, -734}, {4895, -686}, {5120, -654}, {5231, -654}, {5440, -590},
		{5568, -589}, {5695, -590}, {5792, -589}, {5905, -590}, {6672, -687}, {7777, -687}
	};
	for (const auto& light : supports)
		drawRadialLight(light[0], light[1], 54.4f, 54.4f, C2D_Color32(204, 202, 194, 80));
	for (const Streetlight& lamp : FRONT_STREETLIGHTS)
	{
		// The cone child sits at (-9, 4), rotated 43 degrees from vertical.
		drawSpotlight(lamp.beamX - 9, lamp.beamY + 4, 155.1f, 330.0f, 0.75049156f,
		              C2D_Color32(148, 141, 103, 47));
		drawRadialLight(lamp.headX, lamp.headY, 27.0f, 24.0f, C2D_Color32(255, 247, 214, 61));
		drawRoadPool(lamp.roadX, lamp.roadY, false);
	}
	for (const RearStreetlight& lamp : REAR_STREETLIGHTS)
	{
		drawRadialLight(lamp.headX, lamp.headY, 22.0f, 22.0f, C2D_Color32(255, 247, 214, 47));
		drawRoadPool(lamp.roadX, lamp.roadY, true);
	}
}

static void drawStreetlightBeams()
{
	const float halfWidth = streetlightBeam.subtex->width * 0.5f;
	const float halfHeight = streetlightBeam.subtex->height * 0.5f;
	constexpr float tipX = 129.0f;
	for (const Streetlight& beam : FRONT_STREETLIGHTS)
	{
		const float top = beam.beamY - halfHeight;
		const float drop = beam.roadY - top;
		// Extend the beam over the breakable deck if the original crop falls short.
		const float scale = drop >= 2.0f * halfHeight ? drop / 132.0f : 1.0f;
		const float left = beam.beamX - halfWidth + tipX * (1.0f - scale);
		drawStreetlightBeam(left, top, scale, false);
	}

	// Align the crop's tip to each rear lamp, then fit its bright section to the road.
	for (const RearStreetlight& lamp : REAR_STREETLIGHTS)
	{
		const float scale = (lamp.roadY - lamp.headY) / 120.0f;
		drawStreetlightBeam(lamp.headX - tipX * scale, lamp.headY, scale, true);
	}
}

static u32 busterGlowColor(ShotKind kind, u8 alpha)
{
	// The WorldLight colors from the standard and charged shot scenes.
	switch (kind)
	{
		case SHOT_CHARGE1: return C2D_Color32(104, 248, 176, alpha);
		case SHOT_CHARGE2: return C2D_Color32(99, 216, 255, alpha);
		default: return C2D_Color32(254, 255, 231, alpha);
	}
}

void drawStageLighting()
{
	// The world atlases already contain the ambient palette.
	C2D_Flush();
	// Clip the additive sprites to the viewport in tilted GPU coordinates.
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintSolid);
	drawRoomLights();
	bossDeathDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	propsDrawRailGlows((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	drawHighwayLights();
	drawStreetlightBeams();

	const MuzzleFlash* flash = weaponsMuzzleFlash();
	if (flash)
	{
		const float radius = flash->kind == SHOT_LEMON ? 15.0f : 25.0f;
		drawRadialLight(flash->x, flash->y, radius, radius,
		                busterGlowColor(flash->kind, 28 * flash->ticks));
	}

	for (int i = 0; i < MAX_PLAYER_SHOTS; ++i)
	{
		const PlayerShot* shot = weaponsShotAt(i);
		if (!shot || shot->weapon != WEAPON_BUSTER)
			continue;

		// WorldLight uses a 256 px texture scaled to 0.4 or 0.6 in Godot.
		static constexpr u8 strengths[] = { 0, 58, 74, 92 };
		float radius = shot->kind == SHOT_LEMON ? 51.2f : 76.8f;
		u8 alpha = strengths[shot->kind];
		if (shot->hit || !shot->flying)
		{
			radius *= 0.65f;
			alpha /= 2;
		}
		drawRadialLight(shot->x, shot->y, radius, radius, busterGlowColor(shot->kind, alpha));
	}

	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		EnemyShotView shot;
		if (!enemiesShotAt(i, shot))
			continue;

		// Hunter and carrier missile WorldLight nodes use the 64 px gradient.
		const float radius = shot.missile ? 16.0f : 48.0f;
		const u8 alpha = shot.missile ? 58 : (shot.impact ? 31 : 69);
		drawRadialLight(shot.x, shot.y, radius, radius, C2D_Color32(255, 255, 255, alpha));
	}

	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

void drawFireLights()
{
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintSolid);
	/* With the light table on, it already holds the spike and wall lights of Fire. */
	if (!gameState.lightsEnabled)
		feDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	fireBossDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	bossDeathDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

} // namespace gameview
