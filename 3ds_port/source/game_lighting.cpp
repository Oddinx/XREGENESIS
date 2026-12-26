/* Additive light masks of the Intro Stage, the Fire Stage, and the shots. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <algorithm>
#include <array>
#include <iterator>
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
#include "intro_bridge_lights.h"
#include "intro_progression.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "props.h"
#include "sigma2_bosses.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "vfx.h"
#include "weapons.h"

namespace gameview {

static const IntroBridgeTileLight* bridgeLightAt(const Stage& stage, int x, int y)
{
	const unsigned column = x - stage.originX, row = y - stage.originY;
	if (column >= (unsigned)stage.width || row >= (unsigned)stage.height)
		return nullptr;
	const unsigned cell = row * stage.width + column;
	const auto* end = std::end(introMidBridgeLights);
	const auto* light = std::lower_bound(std::begin(introMidBridgeLights), end, cell,
		[](const IntroBridgeTileLight& sample, unsigned index) { return sample.cell < index; });
	return light != end && light->cell == cell ? light : nullptr;
}

static u8 bridgeShadeAt(const IntroBridgeTileLight& light, float x, float y)
{
	const float u = x / STAGE_TILE_SIZE, v = y / STAGE_TILE_SIZE;
	const u8* c = light.corners;
	// Use the same two triangles as the matching road tile.
	const float shade = u + v <= 1.0f ? c[0] + (c[1] - c[0]) * u + (c[2] - c[0]) * v
	                                : c[3] + (c[2] - c[3]) * (1.0f - u) + (c[1] - c[3]) * (1.0f - v);
	return (u8)(shade + 0.5f);
}

static void tintBridgePiece(C2D_ImageTint& tint, const IntroBridgeTileLight& light,
                            float left, float top, float right, float bottom)
{
	const u8 tl = bridgeShadeAt(light, left, top), tr = bridgeShadeAt(light, right, top);
	const u8 bl = bridgeShadeAt(light, left, bottom), br = bridgeShadeAt(light, right, bottom);
	C2D_SetImageTint(&tint, C2D_TopLeft, C2D_Color32(tl, tl, tl, 255), 1.0f);
	C2D_SetImageTint(&tint, C2D_TopRight, C2D_Color32(tr, tr, tr, 255), 1.0f);
	C2D_SetImageTint(&tint, C2D_BotLeft, C2D_Color32(bl, bl, bl, 255), 1.0f);
	C2D_SetImageTint(&tint, C2D_BotRight, C2D_Color32(br, br, br, 255), 1.0f);
}

void drawIntroBridgePiece(C2D_Image image, float worldX, float worldY, bool flip)
{
	const Tex3DS_SubTexture& rect = *image.subtex;
	const float left = roundf(worldX) - rect.width * 0.5f, top = roundf(worldY) - rect.height * 0.5f;
	const float right = left + rect.width, bottom = top + rect.height;
	const float firstX = fmaxf(left, camPixelX), lastX = fminf(right, camPixelX + VIEW_WIDTH);
	const float firstY = fmaxf(top, camPixelY), lastY = fminf(bottom, camPixelY + VIEW_HEIGHT);
	if (firstX >= lastX || firstY >= lastY)
		return;

	const float offsetX = VIEW_X - camPixelX, offsetY = VIEW_Y - camPixelY;
	const u8 ambient = INTRO_TERRAIN_BRIGHTNESS;
	C2D_ImageTint ambientTint;
	C2D_PlainImageTint(&ambientTint, C2D_Color32(ambient, ambient, ambient, 255), 1.0f);
	const Stage* stage = stageGet();
	C2D_SetTintMode(C2D_TintMult);
	if (!stage || !gameState.lightsEnabled)
		C2D_DrawImageAt(image, left + offsetX, top + offsetY, 0.0f, &ambientTint, flip ? -1.0f : 1.0f);
	else
	{
		const float startU = flip ? rect.right : rect.left;
		const float endU = flip ? rect.left : rect.right;
		const float du = (endU - startU) / rect.width;
		const float dv = (rect.bottom - rect.top) / rect.height;
		for (int ty = (int)floorf(firstY / STAGE_TILE_SIZE); ty * STAGE_TILE_SIZE < lastY; ++ty)
		{
			const float gridY = ty * STAGE_TILE_SIZE;
			const float y0 = fmaxf(gridY, top), y1 = fminf(gridY + STAGE_TILE_SIZE, bottom);
			for (int tx = (int)floorf(firstX / STAGE_TILE_SIZE); tx * STAGE_TILE_SIZE < lastX; ++tx)
			{
				const float gridX = tx * STAGE_TILE_SIZE;
				const float x0 = fmaxf(gridX, left), x1 = fminf(gridX + STAGE_TILE_SIZE, right);
				Tex3DS_SubTexture part = rect;
				part.left = startU + (x0 - left) * du;
				part.right = startU + (x1 - left) * du;
				part.top = rect.top + (y0 - top) * dv;
				part.bottom = rect.top + (y1 - top) * dv;
				const IntroBridgeTileLight* light = bridgeLightAt(*stage, tx, ty);
				C2D_ImageTint tint;
				if (light)
					tintBridgePiece(tint, *light, x0 - gridX, y0 - gridY, x1 - gridX, y1 - gridY);
				const C2D_DrawParams params = { { x0 + offsetX, y0 + offsetY, x1 - x0, y1 - y0 },
				                                { 0.0f, 0.0f }, 0.0f, 0.0f };
				C2D_DrawImage({ image.tex, &part }, &params, light ? &tint : &ambientTint);
			}
		}
	}
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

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

static void drawStreetlightBeams()
{
	const float width = streetlightBeam.subtex->width, height = streetlightBeam.subtex->height;
	for (const IntroBridgeBeam& beam : introBridgeBeams)
	{
		const float x = roundf(beam.x - camPixelX - width * 0.5f);
		const float y = roundf(beam.y - camPixelY - height * 0.5f);
		if (x + width <= 0.0f || x >= VIEW_WIDTH || y + height <= 0.0f || y >= VIEW_HEIGHT)
			continue;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(251, 242, 54, beam.opacity), 1.0f);
		C2D_DrawImageAt(streetlightBeam, VIEW_X + x, VIEW_Y + y, 0.0f, &tint);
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
	C2D_Flush();
	// Clip the additive sprites to the viewport in tilted GPU coordinates.
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintSolid);
	drawRoomLights();
	bossDeathDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	propsDrawRailGlows((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);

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
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	drawStreetlightBeams();
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
}

void drawFireLights()
{
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintSolid);
	/* With the light table on, it already holds the wall lights of Fire. */
	if (!gameState.lightsEnabled)
		feDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	fireBossDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	bossDeathDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

void drawSigma2Lights()
{
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintSolid);
	const float ox = (float)(VIEW_X - camPixelX);
	const float oy = (float)(VIEW_Y - camPixelY);
	if (gameState.lightsEnabled)
		sigma2::bosses::drawLights(ox, oy, radialLight);
	bossDeathDrawLights(ox, oy, radialLight);
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

void drawSigma3Lights()
{
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintSolid);
	const float ox = (float)(VIEW_X - camPixelX);
	const float oy = (float)(VIEW_Y - camPixelY);
	bossDeathDrawLights(ox, oy, radialLight);
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

} // namespace gameview
