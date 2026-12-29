/* Additive light masks of the Intro Stage, the Fire Stage, and the shots. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <algorithm>
#include <array>
#include <cmath>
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
#include "fire_enemies.h"
#include "fire_progression.h"
#include "game_state.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "intro_bridge_lights.h"
#include "intro_progression.h"
#include "lighting.h"
#include "lighting_data.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "player_zero_sprites.h"
#include "props.h"
#include "sigma2_bosses.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "vfx.h"
#include "water_buster_lights.h"
#include "weapons.h"
#include "weapons_zero.h"
#include "zero_fx.h"

namespace gameview {

template <size_t N>
static const IntroBridgeTileLight* introLightAt(const IntroBridgeTileLight (&tiles)[N], const Stage& stage, int x, int y)
{
	const unsigned column = x - stage.originX, row = y - stage.originY;
	if (column >= (unsigned)stage.width || row >= (unsigned)stage.height)
		return nullptr;
	const unsigned cell = row * stage.width + column;
	const auto* end = std::end(tiles);
	const auto* light = std::lower_bound(std::begin(tiles), end, cell,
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

u32 introPlayerLightTint(const Player& player, bool zero)
{
	if (!gameState.lightsEnabled)
		return 0;
	const float x = player.x, y = player.y + (zero ? zeroSprites::selfLightY() : INTRO_PLAYER_LIGHT_Y);
	const int tx = static_cast<int>(floorf(x / STAGE_TILE_SIZE));
	const int ty = static_cast<int>(floorf(y / STAGE_TILE_SIZE));
	const Stage* stage = stageGet();
	const auto* light = stage ? introLightAt(introPlayerBridgeLights, *stage, tx, ty) : nullptr;
	const u8 gain = light ? bridgeShadeAt(*light, x - tx * STAGE_TILE_SIZE, y - ty * STAGE_TILE_SIZE)
	                      : INTRO_PLAYER_BRIGHTNESS;
	return C2D_Color32(gain, gain, gain, 255);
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
	const u8 ambient = INTRO_FOREGROUND_BRIGHTNESS;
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
				const IntroBridgeTileLight* light = introLightAt(introMidBridgeLights, *stage, tx, ty);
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

void submitIntroProjectileLights()
{
	if (!lighting::waterLightsActive())
		return;
	constexpr float ambientDelta = lightdata::INTRO_SHOT_AMBIENT - WATER_BUSTER_AMBIENT;
	for (int i = 0; i < MAX_PLAYER_SHOTS; ++i)
	{
		const PlayerShot* shot = weaponsShotAt(i);
		if (!shot || shot->weapon != WEAPON_BUSTER)
			continue;
		const bool beam = shot->kind == SHOT_CHARGE_BEAM;
		if ((beam && shot->hit) || (!beam && (shot->kind < SHOT_LEMON || shot->kind > SHOT_CHARGE2)))
			continue;
		const auto& definition = waterBusterShotLights[beam ? 3 : shot->kind - SHOT_LEMON];
		const auto& world = definition.world;
		const auto& geometry = world.geometry;
		const auto& gradient = waterBusterGradients[world.gradient];
		const int age = weaponsShotAgeTicks(*shot);
		const bool initial = age < definition.period || (beam && !shot->flying);
		const bool low = beam ? shot->spawnedNext : ((age / definition.period) % 2 != 0) == (shot->kind == SHOT_LEMON);
		const float energy = ambientDelta + (initial ? world.energy.initial : low ? world.energy.low : world.energy.high);
		const float rgb[] = { world.color[0] * energy, world.color[1] * energy, world.color[2] * energy };
		lighting::addWaterLight(shot->x + (shot->flip ? geometry.leftX : geometry.x),
		                        shot->y + shot->drawOffsetY + geometry.y, geometry.radiusX, geometry.radiusY,
		                        0.0f, rgb, definition.worldMask, gradient.samples, gradient.width, gradient.height);
	}
	const auto& gradient = waterBusterGradients[1]; // roundGradient.png, also used by these enemy shots.
	float beamX, beamY;
	if (vileExitBeamPosition(beamX, beamY))
	{
		const auto& rgb = lightdata::introTeleportLightRgb[gameStateIsZeroActive()];
		const float radius = lightdata::INTRO_TELEPORT_LIGHT_RADIUS;
		lighting::addWaterLight(beamX, beamY, radius, radius, 0.0f, rgb,
		                        lightdata::INTRO_TELEPORT_LIGHT_MASK, gradient.samples,
		                        gradient.width, gradient.height);
	}
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		EnemyShotView shot;
		if (!enemiesShotAt(i, shot))
			continue;
		const auto& light = lightdata::introEnemyShotLights[shot.missile];
		const float rgb[] = { light.energy, light.energy, light.energy };
		lighting::addWaterLight(shot.x + light.x, shot.y + light.y, light.radius, light.radius,
		                        0.0f, rgb, light.mask, gradient.samples, gradient.width, gradient.height);
	}
}

u32 introProjectileTint(u32 base, const lighting::BeamColor& beam)
{
	constexpr float ambient = 1.0f - lightdata::INTRO_AMBIENT.energy;
	const auto channel = [](u32 value, float light) {
		return u8(std::min(255.0f, std::round(value * (1.0f + light / ambient) /
		                                     lighting::WATER_TERRAIN_TINT_SCALE)));
	};
	return C2D_Color32(channel(base & 255, beam.rgb[0]), channel((base >> 8) & 255, beam.rgb[1]),
	                   channel((base >> 16) & 255, beam.rgb[2]), base >> 24);
}

void submitFireLights()
{
	if (!lighting::waterLightsActive())
		return;
	if (gameState.lightsEnabled)
		feEnemiesSubmitLights();
	const auto& gradient = waterBusterGradients[1];
	const float fixtureEnergy = feWallLightEnergy();
	for (const auto& light : lightdata::fireSceneLights)
	{
		const float energy = light.flickers ? fixtureEnergy : 1.0f;
		const float rgb[] = { light.rgb[0] * energy, light.rgb[1] * energy, light.rgb[2] * energy };
		lighting::addWaterLight(light.x, light.y, light.rx, light.ry, 0.0f, rgb,
		                        light.mask, gradient.samples, gradient.width, gradient.height);
	}
}

static void submitZeroLight(float x, float y, float rx, float ry, const float (&rgb)[3],
                            unsigned mask, const WaterBusterGradient& gradient, bool sampled)
{
	if (sampled)
		lighting::addWaterLight(x, y, rx, ry, 0.0f, rgb, mask, gradient.samples, gradient.width, gradient.height);
	else
	{
		const auto channel = [](float value) { return u8(std::min(value, 1.0f) * 255.0f); };
		lightingPushDynamicLight(x, y, rx, C2D_Color32(channel(rgb[0]), channel(rgb[1]), channel(rgb[2]), 255));
	}
}

void submitZeroBusterLights(const Player& player, bool sampledStage)
{
	if (!gameState.lightsEnabled)
		return;
	const StageId stage = stageManagerCurrent();
	const bool sampled = sampledStage && lighting::waterLightsActive();
	if (stage == STAGE_WATER || (!sampled && stage != STAGE_INTRO && stage != STAGE_FIRE && stage != STAGE_SWAMP))
		return;

	const int level = weaponsZero::chargeLevel();
	if (level && player.hp > 0 && (player.invulnTimer / 4) % 2 == 0)
	{
		// ChargeLight shares the 64 px round mask and pulses around the
		// stage ambient level, with blue and yellow colors from Godot.
		const float low = stage == STAGE_INTRO ? lightdata::INTRO_SHOT_AMBIENT - 0.5f : -0.10f;
		const float energy = std::max(0.0f, low + 0.90f * weaponsZero::chargePulse());
		const float rgb[3] = { level == 1 ? 0.0f : energy * 227.0f / 255.0f,
		                       energy * (level == 1 ? 170.0f : 209.0f) / 255.0f,
		                       level == 1 ? energy : 0.0f };
		if (energy > 0.0f)
			submitZeroLight(player.x, player.y + zeroSprites::spriteY() + 13.0f, 32.0f, 32.0f, rgb,
			                278u, waterBusterGradients[1], sampled);
	}
	if (stage == STAGE_INTRO || stage == STAGE_SIGMA3)
		return; // Their terrain passes already submit both characters' Buster lights.
	for (int i = 0; i < MAX_PLAYER_SHOTS; ++i)
	{
		const PlayerShot* shot = weaponsShotAt(i);
		if (!shot || !shot->zeroBuster)
			continue;
		const auto& definition = waterBusterShotLights[shot->kind - SHOT_LEMON];
		const auto& world = definition.world;
		const int age = weaponsShotAgeTicks(*shot);
		const bool low = ((age / definition.period) % 2 != 0) == (shot->kind == SHOT_LEMON);
		const float energy = age < definition.period ? world.energy.initial : low ? world.energy.low : world.energy.high;
		const float rgb[3] = { world.color[0] * energy, world.color[1] * energy, world.color[2] * energy };
		const auto& g = world.geometry;
		submitZeroLight(shot->x + (shot->flip ? g.leftX : g.x), shot->y + g.y, g.radiusX, g.radiusY, rgb,
		                260u, waterBusterGradients[world.gradient], sampled);
	}
}

void drawZeroSaberLights(const Player& player, bool showPlayer)
{
	if (!gameState.lightsEnabled)
		return;
	float x, y;
	const bool blade = showPlayer && zeroSprites::saberLightPosition(player, x, y);
	const Vfx* wave = nullptr;
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* fx = vfxAt(i);
		if (fx && fx->anim == zeroFx::animation(zeroFx::Fx::Wave))
			wave = fx;
	}
	if (!blade && !wave)
		return;

	// Approximate the Godot light masks in one viewport pass using the shared round gradient.
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintSolid);
	if (blade)
		drawRadialLight(x, y, 64.0f, 64.0f, C2D_Color32(94, 219, 93, 123));
	if (wave)
		drawRadialLight(wave->x, wave->y - 24.0f, 48.0f, 48.0f, C2D_Color32(108, 242, 107, 82));
	C2D_Flush();
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

void drawStageLighting()
{
	C2D_Flush();
	// Clip the additive sprites to the viewport in tilted GPU coordinates.
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
	C2D_SetTintMode(C2D_TintSolid);
	bossDeathDrawLights((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), radialLight);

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
