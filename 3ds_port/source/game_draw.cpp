/* Top-screen frame composition: stage layers, letterbox and the draw order of every system. */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>
#include <algorithm>
#include <array>
#include <iterator>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "achievements.h"
#include "audio.h"
#include "boss_beeblader.h"
#include "boss_death.h"
#include "boss_sigmawolf.h"
#include "boss_intro.h"
#include "boss_vile.h"
#include "boss_fire.h"
#include "boss_swamp.h"
#include "boss_snow.h"
#include "boss_desert.h"
#include "boss_train.h"
#include "boss_air.h"
#include "boss_water.h"
#include "boss_space.h"
#include "sigma1_bosses.h"
#include "sigma2_bosses.h"
#include "sigma3_bosses.h"
#include "camera.h"
#include "character_swap.h"
#include "collectibles.h"
#include "desert_progression.h"
#include "desert_stage.h"
#include "train_progression.h"
#include "train_tile_lights.h"
#include "train_enemies.h"
#include "train_stage.h"
#include "air_gimmicks.h"
#include "air_ambient.h"
#include "air_enemies.h"
#include "air_pillar_flames.h"
#include "air_stage.h"
#include "air_progression.h"
#include "dialog.h"
#include "enemies.h"
#include "fire_entities.h"
#include "fire_progression.h"
#include "fire_spike_glow.h"
#include "game_state.h"
#include "game_view.h"
#include "bottom_hud.h"
#include "results_menu.h"
#include "gameplay_anims.h"
#include "intro_bridge_lights.h"
#include "intro_progression.h"
#include "intro_room_lights.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "player_zero_sprites.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
#include "stage_respawn.h"
#include "swamp_progression.h"
#include "swamp_enemies.h"
#include "snow_enemies.h"
#include "snow_gimmicks.h"
#include "desert_enemies.h"
#include "desert_gimmicks.h"
#include "train_gimmicks.h"
#include "swamp_gimmicks.h"
#include "swamp_stage.h"
#include "snow_progression.h"
#include "snow_tile_lights.h"
#include "snow_stage.h"
#include "vfx.h"
#include "weapons.h"
#include "upgrade_pod.h"
#include "lighting.h"
#include "lighting_data.h"
#include "water_progression.h"
#include "water_gimmicks.h"
#include "water_enemies.h"
#include "water_stage.h"
#include "water_tile_spans.h"
#include "space_progression.h"
#include "space_enemies.h"
#include "space_gimmicks.h"
#include "space_stage.h"
#include "sigma1_progression.h"
#include "sigma1_enemies.h"
#include "sigma1_gimmicks.h"
#include "sigma1_stage.h"
#include "sigma2_lights.h"
#include "sigma2_progression.h"
#include "sigma2_enemies.h"
#include "sigma2_gimmicks.h"
#include "sigma2_stage.h"
#include "sigma3_lights.h"
#include "sigma3_progression.h"
#include "sigma3_enemies.h"
#include "sigma3_gimmicks.h"
#include "sigma3_stage.h"
#include "sigma4_progression.h"
#include "sigma4_stage.h"
#include "sigma4_bosses.h"

using namespace gameflow;
using namespace pausemenu;

int gameview::camPixelX;
int gameview::camPixelY;
int gameview::tilesDrawn;

namespace gameview {

/* ------------------------------------------------------------------ */
/* Drawing                                                            */
/* ------------------------------------------------------------------ */

/* Draw a filled rectangle. */
void drawRect(float x, float y, float w, float h, u32 colour, float depth)
{
	C2D_DrawRectSolid(x, y, depth, w, h, colour);
}

/* The division that rounds down, also for the negative numbers. */
static int floorDivInt(int value, int divisor)
{
	int quotient = value / divisor;
	if ((value % divisor != 0) && ((value < 0) != (divisor < 0)))
		quotient--;
	return quotient;
}

/* Draw the black bars around the picture of the game.
 *
 * The bars are drawn after the world, so that the parts of the stage that
 * lie outside of the picture are covered. */
static void drawLetterbox(void)
{
	drawRect(0.0f, 0.0f, (float)TOP_WIDTH, (float)VIEW_Y, COLOUR_BLACK);
	drawRect(0.0f, (float)VIEW_BOTTOM, (float)TOP_WIDTH,
	         (float)(TOP_HEIGHT - VIEW_BOTTOM), COLOUR_BLACK);
	drawRect(0.0f, (float)VIEW_Y, (float)VIEW_X, (float)VIEW_HEIGHT, COLOUR_BLACK);
	drawRect((float)VIEW_RIGHT, (float)VIEW_Y,
	         (float)(TOP_WIDTH - VIEW_RIGHT), (float)VIEW_HEIGHT, COLOUR_BLACK);
}

/* The layer of the stage that lies in front of X.
 *
 * The layers of the stage are, from the back to the front, "Back3", "Back",
 * "Mid" and "Front".  The layer "Front" holds the railing of the highway,
 * and the original game draws it in front of X, so X walks behind it. */
#define STAGE_FRONT_LAYER 3
#define STAGE_BACK3_LAYER 0
#define STAGE_BACK_LAYER 1

static void setTileLightTint(C2D_ImageTint& tint, const IntroBridgeTileLight& light,
                             u8 red, u8 green, u8 blue, u8 brightness, u8 opacity)
{
	constexpr C2D_Corner corners[] = { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight };
	for (int i = 0; i < 4; ++i)
	{
		const u8 shade = light.corners[i] * brightness / 255;
		C2D_SetImageTint(&tint, corners[i], C2D_Color32(red * shade / 255, green * shade / 255,
		                                            blue * shade / 255, opacity), 1.0f);
	}
}

static void setWaterTileLightTint(C2D_ImageTint& tint, const u32 (&light)[4], u8 opacity)
{
	constexpr C2D_Corner corners[] = { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight };
	for (int i = 0; i < 4; ++i)
	{
		const u32 rgb = light[i];
		C2D_SetImageTint(&tint, corners[i], C2D_Color32(rgb >> 16, (rgb >> 8) & 255, rgb & 255, opacity), 1.0f);
	}
}

static void setIntroProjectileTileTint(C2D_ImageTint& tint, int x, int y, unsigned mask,
                                       const C2D_ImageTint* existing, u8 opacity)
{
	constexpr C2D_Corner corners[] = { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight };
	for (int i = 0; i < 4; ++i)
	{
		const u32 base = existing ? existing->corners[corners[i]].color : C2D_Color32(255, 255, 255, opacity);
		const auto beam = lighting::waterBeamVertex(x + i % 2, y + i / 2, mask);
		C2D_SetImageTint(&tint, corners[i], introProjectileTint(base, beam), 1.0f);
	}
}

static void setFireTileLightTint(C2D_ImageTint& tint, int x, int y, unsigned mask,
                                 u8 ambient, bool bakedSpike, u8 opacity)
{
	constexpr C2D_Corner corners[] = { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight };
	const float base = bakedSpike ? 1.0f : ambient / 255.0f;
	const float gain = bakedSpike ? 1.0f / (1.0f - lightdata::FIRE_AMBIENT.energy) : 1.0f;
	const auto channel = [base, gain](float light) {
		return u8(std::min(255.0f, std::round((base + light * gain) * 255.0f /
		                                     lighting::WATER_TERRAIN_TINT_SCALE)));
	};
	for (int i = 0; i < 4; ++i)
	{
		const auto light = lighting::waterBeamVertex(x + i % 2, y + i / 2, mask);
		C2D_SetImageTint(&tint, corners[i],
		                 C2D_Color32(channel(light.rgb[0]), channel(light.rgb[1]), channel(light.rgb[2]), opacity),
		                 1.0f);
	}
}

static int waterTileSpanLength(const u16* tiles, int maxLength, int layer, int tileX, int tileY,
                               const u32* firstLight)
{
	const u16 tile = tiles[0];
	if (firstLight && (firstLight[0] != firstLight[1] || firstLight[2] != firstLight[3]))
		return 1;
	int length = 1;
	for (; length < maxLength && tiles[length] == tile; ++length)
	{
		if (!firstLight)
			continue;
		// The left edge is shared with the previous tile. Matching both
		// right corners preserves the original vertical tint across the run.
		u32 light[4];
		waterstage::terrainLightTile(layer, tileX + length, tileY, light);
		if (light[1] != firstLight[1] || light[3] != firstLight[3])
			break;
	}
	return length;
}

template<typename LitTile>
static const LitTile* firstLitCell(const LitTile* start, const LitTile* end, unsigned cell)
{
	return start == end ? end : std::lower_bound(start, end, cell,
		[](const LitTile& tile, unsigned index) { return tile.cell < index; });
}

/* Draw the layers of the stage between the first and the last layer.
 *
 * Only the tiles that lie in the picture of the camera are drawn, and every
 * tile is moved by the place of the camera, so that the stage scrolls while
 * X walks through it.  The layers are drawn from the back to the front. */
static void drawStageLayers(int firstLayer, int lastLayer, u8 opacity = 255, int offsetX = 0,
                            u8 brightness = 255)
{
	const Stage* stage = stageGet();
	int firstX;
	int lastX;
	int firstY;
	int lastY;
	int layer;

	if (!stage)
		return;

	/* Include the partly visible tiles at both edges of the viewport. */
	firstX = floorDivInt(camPixelX - offsetX, STAGE_TILE_SIZE);
	lastX = floorDivInt(camPixelX - offsetX + VIEW_WIDTH - 1, STAGE_TILE_SIZE);
	firstY = floorDivInt(camPixelY, STAGE_TILE_SIZE);
	lastY = floorDivInt(camPixelY + VIEW_HEIGHT - 1, STAGE_TILE_SIZE);

	const StageId stageId = stageManagerCurrent();
	const bool intro = stageId == STAGE_INTRO;
	const bool fire = stageId == STAGE_FIRE;
	const bool desertLights = stageId == STAGE_DESERT && gameState.lightsEnabled;
	const bool trainLights = stageId == STAGE_TRAIN && gameState.lightsEnabled;
	const bool snowLights = stageId == STAGE_SNOW && gameState.lightsEnabled;
	const bool airLights = stageId == STAGE_AIR && gameState.lightsEnabled;
	const bool swampStage = stageId == STAGE_SWAMP;
	const bool waterStage = stageId == STAGE_WATER;
	const bool waterLights = waterStage && waterstage::terrainLightsVisible();
	const bool spaceLights = stageId == STAGE_SPACE && gameState.lightsEnabled;
	const bool sigma1Lights = stageId == STAGE_SIGMA1 && gameState.lightsEnabled;
	const bool sigma2Lights = stageId == STAGE_SIGMA2 && gameState.lightsEnabled;
	const bool sigma3Lights = stageId == STAGE_SIGMA3 && gameState.lightsEnabled;
	const bool sigma4Lights = stageId == STAGE_SIGMA4 && gameState.lightsEnabled;
	const bool spikeLights = fire && gameState.lightsEnabled;
	const IntroBridgeLightLayer* tileLights = trainLights ? trainTileLightLayers : snowLights ? snowTileLightLayers :
		(intro && gameState.lightsEnabled ? introBridgeLightLayers : nullptr);
	const int lightLayerCount = trainLights ? TRAIN_FRONT_LAYER + 1 : snowLights ? SNOW_FRONT_LAYER + 1 :
	                            STAGE_FRONT_LAYER + 1;
	const u8 ambient = intro ? INTRO_TERRAIN_BRIGHTNESS : trainLights ? TRAIN_TERRAIN_BRIGHTNESS :
	                   snowLights ? SNOW_TERRAIN_BRIGHTNESS : airLights ? AIR_AMBIENT_BRIGHTNESS :
	                   swampStage ? swamp::ambientBrightness() : 255;
	// Keep the authored light contrast while reducing the Train tiles' output on the LCD.
	constexpr int TRAIN_TERRAIN_DISPLAY_PERCENT = 90;
	const u8 terrainGain = trainLights ? brightness * TRAIN_TERRAIN_DISPLAY_PERCENT / 100 : brightness;
	for (layer = firstLayer; layer <= lastLayer && layer < stage->layerCount;
	     ++layer)
	{
		const StageLayer* map = &stage->layers[layer];
		// The mud foreground layers already include their lighting tint.
		const bool swampMud = swampStage && (layer == SWAMP_WATER_BACK_LAYER || layer == SWAMP_WATER_FRONT_LAYER);
		const u8 layerAmbient = intro && layer > STAGE_BACK_LAYER
			? INTRO_FOREGROUND_BRIGHTNESS : ambient;
		const u8 layerBrightness = terrainGain * (swampMud ? 255 : layerAmbient) / 255;
		const bool fireLightsOff = fire && !gameState.lightsEnabled;
		const u8 red = intro ? introTerrainModulation[layer][0] : fireLightsOff ? 255 : map->red;
		const u8 green = intro ? introTerrainModulation[layer][1] : fireLightsOff ? 255 : map->green;
		const u8 blue = intro ? introTerrainModulation[layer][2] : fireLightsOff ? 255 : map->blue;
		const WaterTileSpan* waterSpan = waterStage ? &waterTileSpans[layer] : nullptr;
		const IntroBridgeTileLight* light = nullptr;
		const IntroBridgeTileLight* end = nullptr;
		const IntroRoomTile* roomLight = nullptr;
		const IntroRoomTile* lastRoomLight = nullptr;
		const FireSpikeGlowTile* spike = nullptr;
		const FireSpikeGlowTile* lastSpike = nullptr;
		const AirPillarFlame* flame = nullptr;
		const AirPillarFlame* lastFlame = nullptr;
		if (tileLights && layer < lightLayerCount && tileLights[layer].count)
		{
			light = tileLights[layer].tiles;
			end = light + tileLights[layer].count;
		}
		if (intro && gameState.lightsEnabled && layer < STAGE_FRONT_LAYER + 1 && introRoomLayers[layer].count)
		{
			roomLight = introRoomLayers[layer].tiles;
			lastRoomLight = roomLight + introRoomLayers[layer].count;
		}
		if (spikeLights && layer == FIRE_SPIKE_GLOW_LAYER)
		{
			spike = std::begin(fireSpikeGlowTiles);
			lastSpike = std::end(fireSpikeGlowTiles);
		}
		if (airLights && layer == AIR_PILLAR_FLAME_LAYER)
		{
			flame = std::begin(airPillarFlames);
			lastFlame = std::end(airPillarFlames);
		}
		const bool sigma1LayerLights = sigma1Lights && layer != SIGMA1_WATER_BACKGROUND_LAYER;
		const bool sigma2LayerLights = sigma2Lights && sigma2TerrainMasks[layer] != 0;
		const bool sigma3LayerLights = sigma3Lights && sigma3TerrainMasks[layer] != 0;
		const bool sigma4LayerLights = sigma4Lights && sigma4TerrainMasks[layer] != 0;
		const unsigned introMask = intro ? lightdata::introTileMasks[layer] : 0;
		const bool introProjectileLights = intro && gameState.lightsEnabled && lighting::hasWaterLight(introMask);
		const unsigned fireMask = fire ? lightdata::fireTileMasks[layer] : 0;
		const bool fireLayerLights = spikeLights && lighting::hasWaterLight(fireMask);
		const bool scaledLighting = waterLights || spaceLights || sigma1LayerLights || sigma2LayerLights ||
		                            sigma3LayerLights || sigma4LayerLights || introProjectileLights || fireLayerLights;
		const u32 baseTint = C2D_Color32(red * layerBrightness / 255, green * layerBrightness / 255,
		                                 blue * layerBrightness / 255, opacity);
		const bool shaded = scaledLighting || desertLights || layerBrightness != 255 ||
		                    red != 255 || green != 255 || blue != 255;
		C2D_ImageTint tint;
		if (shaded)
		{
			if (scaledLighting)
				lighting::beginWaterScaledTint();
			else
				C2D_Flush();
			C2D_SetTintMode(C2D_TintMult);
			C2D_PlainImageTint(&tint, baseTint, 1.0f);
		}
		else if (opacity != 255)
			C2D_AlphaImageTint(&tint, opacity / 255.0f);
		const C2D_ImageTint* layerTint = (shaded || opacity != 255) ? &tint : nullptr;
		int tileY;

		for (tileY = firstY; tileY <= lastY; ++tileY)
		{
			int indexY = tileY - stage->originY;
			int tileX;

			if (indexY < 0 || indexY >= stage->height)
				continue;
			const int rowOffset = indexY * stage->width;
			if (light != end || roomLight != lastRoomLight || spike != lastSpike || flame != lastFlame)
			{
				const unsigned firstCell = rowOffset + std::max(0, firstX - stage->originX);
				light = firstLitCell(light, end, firstCell);
				roomLight = firstLitCell(roomLight, lastRoomLight, firstCell);
				spike = firstLitCell(spike, lastSpike, firstCell);
				flame = firstLitCell(flame, lastFlame, firstCell);
			}

			for (tileX = firstX; tileX <= lastX; ++tileX)
			{
				int indexX = tileX - stage->originX;
				int number;
				C2D_DrawParams params;

				if (indexX < 0 || indexX >= stage->width)
					continue;

				const unsigned cell = rowOffset + indexX;
				const IntroBridgeTileLight* tileLight = light != end && light->cell == cell ? light++ : nullptr;
				number = map->grid[cell];
				if (number == 0xFFFF)
					continue;

				params.pos.x = (float)VIEW_X + (float)(tileX * STAGE_TILE_SIZE + offsetX) -
				               (float)camPixelX;
				params.pos.y = (float)VIEW_Y + (float)(tileY * STAGE_TILE_SIZE) -
				               (float)camPixelY;
				params.pos.w = (float)STAGE_TILE_SIZE;
				params.pos.h = (float)STAGE_TILE_SIZE;
				params.center.x = 0.0f;
				params.center.y = 0.0f;
				params.depth = 0.0f;
				params.angle = 0.0f;

				const C2D_ImageTint* tileTint = layerTint;
				C2D_ImageTint lightTint;
				if (desertLights)
				{
					const u8 sun = desert::terrainBrightnessAt(
					    layer, tileX * STAGE_TILE_SIZE + offsetX + STAGE_TILE_SIZE * 0.5f,
					    tileY * STAGE_TILE_SIZE + STAGE_TILE_SIZE * 0.5f);
					C2D_PlainImageTint(&lightTint,
					                   C2D_Color32(red * sun / 255, green * sun / 255,
					                               blue * sun / 255, opacity), 1.0f);
					tileTint = &lightTint;
				}
				if (tileLight)
				{
					setTileLightTint(lightTint, *tileLight, red, green, blue, terrainGain, opacity);
					tileTint = &lightTint;
				}
				u32 waterLight[4];
				const bool litWaterTile = waterLights && waterstage::terrainLightTile(layer, tileX, tileY, waterLight);
				if (litWaterTile)
				{
					setWaterTileLightTint(lightTint, waterLight, opacity);
					tileTint = &lightTint;
				}
				if (spaceLights || sigma1LayerLights || sigma2LayerLights || sigma3LayerLights || sigma4LayerLights)
				{
					u32 light[4];
					if (sigma1LayerLights)
						sigma1::terrainLightTile(layer, tileX, tileY, light);
					else if (sigma2LayerLights)
						sigma2::terrainLightTile(layer, tileX, tileY, light);
					else if (sigma3LayerLights)
						sigma3::terrainLightTile(layer, tileX, tileY, light);
					else if (sigma4LayerLights)
						sigma4::terrainLightTile(layer, tileX, tileY, light);
					else
						space::terrainLightTile(layer, tileX, tileY, light);
					setWaterTileLightTint(lightTint, light, opacity);
					tileTint = &lightTint;
				}
				const bool bakedSpike = spike != lastSpike && spike->cell == cell;
				if (bakedSpike)
				{
					number = spike->tile;
					tileTint = nullptr; // This tile already contains the ambient and red light.
					++spike;
				}
				if (flame != lastFlame && flame->cell == cell)
				{
					number = flame->tile;
					tileTint = nullptr; // The pillar tile already includes ambient and local light.
					++flame;
				}
				if (roomLight != lastRoomLight && roomLight->cell == cell)
				{
					number = roomLight++->tile;
					tileTint = nullptr;
				}
				if (introProjectileLights)
				{
					setIntroProjectileTileTint(lightTint, tileX, tileY, introMask, tileTint, opacity);
					tileTint = &lightTint;
				}
				if (fireLayerLights)
				{
					setFireTileLightTint(lightTint, tileX, tileY, fireMask, red, bakedSpike, opacity);
					tileTint = &lightTint;
				}
				int spanLength = 1;
				C2D_Image image = stageTileImage(number);
				Tex3DS_SubTexture spanRect;
				if (waterSpan && number == waterSpan->tile)
				{
					const int limit = std::min({ lastX - tileX + 1, stage->width - indexX, stage->atlasColumns });
					spanLength = waterTileSpanLength(map->grid + cell, limit, layer, tileX, tileY,
					                                litWaterTile ? waterLight : nullptr);
					if (spanLength > 1)
					{
						image = stageTileImage(waterSpan->atlasStart);
						spanRect = *image.subtex;
						spanRect.width *= spanLength;
						spanRect.right = spanRect.left + (spanRect.right - spanRect.left) * spanLength;
						image.subtex = &spanRect;
						params.pos.w = spanRect.width;
					}
				}
				C2D_DrawImage(image, &params, tileTint);
				tilesDrawn++;
				tileX += spanLength - 1;
			}
		}
		if (shaded)
		{
			if (scaledLighting)
				lighting::endWaterScaledTint();
			else
				C2D_Flush();
			C2D_SetTintMode(C2D_TintSolid);
		}
	}
}

static void drawWaterBackground(int layer)
{
	// water.gdshader multiplies the blue mask by the scene behind it.
	// The source mask has binary alpha, so discard holes before multiplying.
	C2D_Flush();
	C3D_AlphaTest(true, GPU_GREATER, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ZERO, GPU_ZERO, GPU_ONE);
	drawStageLayers(layer, layer);
	C2D_Flush();
	C3D_AlphaTest(false, GPU_ALWAYS, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

static void drawDesertBackLayers(u8 brightness)
{
	const bool maskLampBeams = gameState.lightsEnabled && (spotlight.subtex || radialLight.subtex);
	for (int layer = 0; layer < DESERT_WATER_BACKGROUND_LAYER; ++layer)
	{
		if (maskLampBeams)
		{
			// Godot's rotating lamps include Back2 and Back in their light mask.
			// Write a distinct depth only where those tiles cover the parallax.
			C2D_Flush();
			C3D_AlphaTest(true, GPU_GREATER, 0);
			C3D_DepthMap(true, 0.0f, desert::BACK_WALL_LIGHT_DEPTH);
			C3D_DepthTest(true, GPU_ALWAYS, GPU_WRITE_ALL);
		}
		drawStageLayers(layer, layer, 255, 0, brightness);
		if (maskLampBeams)
		{
			C2D_Flush();
			C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
			C3D_DepthMap(true, -1.0f, 0.0f);
			C3D_AlphaTest(false, GPU_ALWAYS, 0);
		}
		desert::drawTileLights(layer);
		if (layer == 0) // Back2/FallingSand3 draws behind the grilles on Back.
			desert::gimmicks::drawArenaSand(VIEW_X - camPixelX, VIEW_Y - camPixelY, brightness);
	}
}

/* Draw the layers of the stage that lie behind X. */
static void drawStageBackground(u8 desertBrightness, u8 desertTerrainBrightness)
{
	if (stageManagerCurrent() == STAGE_SWAMP)
	{
		drawStageLayers(0, 1); // Swamp's two back layers are below the shutters (z=0).
		swamp::drawDoors((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		drawWaterBackground(SWAMP_WATER_BACKGROUND_LAYER);
		drawStageLayers(SWAMP_WATER_BACKGROUND_LAYER + 1, SWAMP_WATER_BACK_LAYER - 1);
		swamp::gimmicks::drawBack((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		drawStageLayers(SWAMP_WATER_BACK_LAYER, SWAMP_WATER_BACK_LAYER, SWAMP_MUD_ALPHA);
		return;
	}
	if (stageManagerCurrent() == STAGE_SNOW)
	{
		// Back2/Back/Mid sit below the doors (z=2); Front2 and Front draw over X.
		drawStageLayers(0, SNOW_MID_LAYER);
		snow::drawDoors((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		snow::gimmicks::drawBack((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		return;
	}
	if (stageManagerCurrent() == STAGE_DESERT)
	{
		const float ox = (float)(VIEW_X - camPixelX), oy = (float)(VIEW_Y - camPixelY);
		drawDesertBackLayers(desertBrightness);
		desert::drawSpinningLampBeams(ox, oy);
		desert::gimmicks::drawCrusherLights(ox, oy);
		desert::boss::drawShotLights(ox, oy);
		desert::drawMonitors(ox, oy, desertBrightness);
		desert::drawSpinningLamps(ox, oy, desertBrightness, false);
		desert::gimmicks::drawBack(ox, oy, desertBrightness);
		drawWaterBackground(DESERT_WATER_BACKGROUND_LAYER);
		drawStageLayers(DESERT_MID_LAYER, DESERT_MID_LAYER, 255, 0, desertTerrainBrightness);
		desert::drawTileLights(DESERT_MID_LAYER);
		desert::drawSpinningLamps(ox, oy, desertBrightness, true);
		desert::drawDoors(ox, oy, desertBrightness);
		desert::gimmicks::drawTerrain(ox, oy, desertTerrainBrightness);
		return;
	}
	if (stageManagerCurrent() == STAGE_TRAIN)
	{
		const float ox = (float)(VIEW_X - camPixelX), oy = (float)(VIEW_Y - camPixelY);
		train::drawLandscapeTower(ox, oy);
		drawStageLayers(0, TRAIN_MID_LAYER);
		train::drawDoors(ox, oy);
		train::gimmicks::drawBack(ox, oy);
		train::drawElectricSparks(ox, oy);
		return;
	}
	if (stageManagerCurrent() == STAGE_AIR)
	{
		const float ox = (float)(VIEW_X - camPixelX), oy = (float)(VIEW_Y - camPixelY);
		drawStageLayers(0, AIR_MID_LAYER);
		air::drawPlatform(ox, oy);
		air::drawDoors(ox, oy);
		air::drawWallPanels(ox, oy);
		return;
	}
	if (stageManagerCurrent() == STAGE_WATER)
	{
		drawStageLayers(WATER_BACK_LAYER, WATER_BACK_LAYER);
		drawStageLayers(WATER_BACK2_LAYER, WATER_BACK2_LAYER);
		waterstage::drawPlants(false);
		waterstage::drawWaterTint();
		drawStageLayers(WATER_MID_LAYER, WATER_MID_LAYER);
		waterstage::drawDoors(VIEW_X - camPixelX, VIEW_Y - camPixelY);
		return;
	}
	if (stageManagerCurrent() == STAGE_SPACE)
	{
		drawStageLayers(0, SPACE_MID_LAYER);
		space::drawDoors(VIEW_X - camPixelX, VIEW_Y - camPixelY);
		return;
	}
	if (stageManagerCurrent() == STAGE_SIGMA1)
	{
		const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
		sigma1::gimmicks::drawArenaSand(ox, oy);
		drawStageLayers(SIGMA1_BACK_LAYER, SIGMA1_BACK2_LAYER);
		drawWaterBackground(SIGMA1_WATER_BACKGROUND_LAYER);
		sigma1::gimmicks::drawBack(ox, oy);
		drawStageLayers(SIGMA1_MID_LAYER, SIGMA1_MID_LAYER);
		sigma1::drawDoors(ox, oy);
		return;
	}
	if (stageManagerCurrent() == STAGE_SIGMA2)
	{
		const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
		drawStageLayers(SIGMA2_BACK_LAYER, SIGMA2_LAVA_LAYER);
		sigma2::gimmicks::drawBack(ox, oy);
		drawStageLayers(SIGMA2_WATER_BACK_LAYER, SIGMA2_WATER_BACK_LAYER, SIGMA2_MUD_ALPHA);
		sigma2::drawDoors(ox, oy);
		return;
	}
	if (stageManagerCurrent() == STAGE_SIGMA3)
	{
		const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
		drawStageLayers(SIGMA3_BACK_LAYER, SIGMA3_BACK2_LAYER);
		sigma3::drawWaterTint();
		sigma3::gimmicks::drawBack(ox, oy);
		sigma3::drawBridgeFlags(0); // In front of the Back towers, behind the Mid deck.
		drawStageLayers(SIGMA3_MID_LAYER, SIGMA3_MID_LAYER);
		sigma3::drawDoors(ox, oy);
		return;
	}
	if (stageManagerCurrent() == STAGE_SIGMA4)
	{
		const bool finalArena = sigma4::finalArena();
		const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
		if (finalArena)
			sigma4::wolf::drawBody(ox, oy); // Body and charge particles have effective z = -2.
		drawStageLayers(SIGMA4_FINAL_BACK_LAYER, finalArena ? SIGMA4_FINAL_BACK_LAYER : SIGMA4_BACK_LAYER);
		if (finalArena)
			sigma4::wolf::draw(ox, oy); // The mask and paws share FinalBack's z = -1 and enter the tree later.
		if (gameStateOptions().environmentParticles)
			sigma4::drawRainOnGlass();
		drawStageLayers(SIGMA4_FINAL_LAYER, finalArena ? SIGMA4_FINAL_LAYER : SIGMA4_MID_LAYER);
		if (finalArena)
			sigma4::wolf::drawArena(ox, oy);
		sigma4::drawDoors(ox, oy);
		return;
	}
	if (isFire())
	{
		drawStageLayers(0, FIRE_FOREGROUND_FIRST_LAYER - 1);
		return;
	}
	const float offsetX = (float)(VIEW_X - camPixelX);
	const float offsetY = (float)(VIEW_Y - camPixelY);
	drawStageLayers(STAGE_BACK3_LAYER, STAGE_BACK3_LAYER);
	propsDrawSwingingLamps(offsetX, offsetY, spotlight);
	drawStageLayers(STAGE_BACK_LAYER, STAGE_BACK_LAYER);
	propsDrawSpinningLamps(offsetX, offsetY, spotlight);
	drawStageLayers(STAGE_BACK_LAYER + 1, STAGE_FRONT_LAYER - 1);
}

/* Draw the layer of the stage that lies in front of X. */
static void drawStageForeground(const Player& player, u8 desertBrightness, u8 desertTerrainBrightness)
{
	if (stageManagerCurrent() == STAGE_SWAMP)
	{
		const float ox = (float)(VIEW_X - camPixelX), oy = (float)(VIEW_Y - camPixelY);
		swamp::gimmicks::drawAcid(ox, oy);
		drawStageLayers(SWAMP_WATER_FRONT_LAYER, SWAMP_WATER_FRONT_LAYER, SWAMP_MUD_ALPHA);
		swamp::drawPlacedPickups(ox, oy);
		swamp::gimmicks::drawWater(ox, oy);
		drawStageLayers(SWAMP_FRONT_LAYER, SWAMP_FRONT_LAYER);
		swamp::drawParallax(true);
		return;
	}
	if (stageManagerCurrent() == STAGE_SNOW)
	{
		const float ox = (float)(VIEW_X - camPixelX), oy = (float)(VIEW_Y - camPixelY);
		snow::drawPlacedPickups(ox, oy);
		drawStageLayers(SNOW_FRONT2_LAYER, SNOW_FRONT_LAYER);
		snow::drawParallax(true);
		return;
	}
	if (stageManagerCurrent() == STAGE_DESERT)
	{
		const float ox = (float)(VIEW_X - camPixelX), oy = (float)(VIEW_Y - camPixelY);
		desert::drawPlacedPickups(ox, oy);
		desert::drawWaterBubbles(ox, oy);
		// Front contains sand edges that continue the Mid terrain through the dust.
		drawStageLayers(DESERT_FRONT_LAYER, DESERT_FRONT_LAYER, 255, 0, desertTerrainBrightness);
		desert::drawWaterSurface(ox, oy);
		drawStageLayers(DESERT_WATER_FOREGROUND_LAYER, DESERT_WATER_FOREGROUND_LAYER, 51, 0, desertBrightness);
		desert::gimmicks::drawFront(ox, oy);
		desert::drawParallax(player, true);
		drawStageLayers(DESERT_FRONT2_LAYER, DESERT_FRONT2_LAYER, 255, DESERT_FRONT2_OFFSET_X, desertBrightness);
		return;
	}
	if (stageManagerCurrent() == STAGE_TRAIN)
	{
		drawStageLayers(TRAIN_FRONT_LAYER, TRAIN_FRONT_LAYER);
		train::drawParallax(true);
		return;
	}
	if (stageManagerCurrent() == STAGE_AIR)
	{
		const float ox = (float)(VIEW_X - camPixelX), oy = (float)(VIEW_Y - camPixelY);
		air::drawPlacedPickups(ox, oy);
		air::gimmicks::drawSmallRotors(ox, oy);
		drawStageLayers(AIR_FRONT_LAYER, AIR_FRONT_LAYER);
		air::drawForeground();
		return;
	}
	if (stageManagerCurrent() == STAGE_WATER)
	{
		const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
		waterstage::drawWaterBubbles(ox, oy);
		waterstage::drawPlants(true);
		drawStageLayers(WATER_FRONT_LAYER, WATER_FRONT_LAYER);
		waterstage::drawWaterSurface(ox, oy);
		drawStageLayers(WATER_OVERLAY_LAYER, WATER_OVERLAY_LAYER, WATER_OVERLAY_ALPHA);
		return;
	}
	if (stageManagerCurrent() == STAGE_SPACE)
	{
		drawStageLayers(SPACE_FRONT_LAYER, SPACE_FRONT_LAYER);
		return;
	}
	if (stageManagerCurrent() == STAGE_SIGMA1)
	{
		const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
		sigma1::gimmicks::drawOverPlayer(ox, oy);
		sigma1::drawWaterBubbles(ox, oy);
		sigma1::drawWaterSurface(ox, oy);
		sigma1::gimmicks::drawPipeSmoke(ox, oy);
		drawStageLayers(SIGMA1_WATER_FOREGROUND_LAYER, SIGMA1_WATER_FOREGROUND_LAYER,
		                SIGMA1_WATER_FOREGROUND_ALPHA);
		drawStageLayers(SIGMA1_FRONT_LAYER, SIGMA1_FRONT_LAYER);
		sigma1::gimmicks::drawWarnings(ox, oy);
		return;
	}
	if (stageManagerCurrent() == STAGE_SIGMA2)
	{
		const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
		sigma2::drawWaterBubbles(ox, oy);
		sigma2::drawWaterSurface(ox, oy);
		drawStageLayers(SIGMA2_WATER_FRONT_LAYER, SIGMA2_WATER_FRONT_LAYER, SIGMA2_MUD_ALPHA);
		drawStageLayers(SIGMA2_FRONT_LAYER, SIGMA2_FRONT_LAYER);
		return;
	}
	if (stageManagerCurrent() == STAGE_SIGMA3)
	{
		const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
		sigma3::drawWaterBubbles(ox, oy);
		sigma3::drawWaterSurface(ox, oy);
		sigma3::gimmicks::drawPipeSmoke(ox, oy);
		drawStageLayers(SIGMA3_WATER_FOREGROUND_LAYER, SIGMA3_WATER_FOREGROUND_LAYER,
		                SIGMA3_WATER_FOREGROUND_ALPHA);
		drawStageLayers(SIGMA3_FRONT_LAYER, SIGMA3_FRONT_LAYER);
		sigma3::gimmicks::drawWarnings(ox, oy);
		drawStageLayers(SIGMA3_RAIN_HIT_LAYER, SIGMA3_RAIN_HIT_LAYER, SIGMA3_RAIN_HIT_ALPHA);
		sigma3::gimmicks::drawElevatorRain(ox, oy);
		return;
	}
	if (stageManagerCurrent() == STAGE_SIGMA4)
	{
		if (sigma4::finalArena())
		{
			sigma4::wolf::drawAttacks(VIEW_X - camPixelX, VIEW_Y - camPixelY);
			if (gameStateOptions().environmentParticles)
			{
				sigma4::drawRain();
				drawStageLayers(SIGMA4_RAINFALL_LAYER, SIGMA4_RAINFALL_LAYER, SIGMA4_RAIN_TILE_ALPHA);
			}
		}
		else
			drawStageLayers(SIGMA4_FRONT_LAYER, SIGMA4_FRONT_LAYER);
		return;
	}
	if (isFire())
	{
		drawStageLayers(FIRE_FOREGROUND_FIRST_LAYER, STAGE_LAYER_COUNT - 1);
		return;
	}
	drawStageLayers(STAGE_FRONT_LAYER, STAGE_FRONT_LAYER);
}

u64 renderFrame(const FrameInfo& info)
{
	C3D_RenderTarget* top = info.top;
	const Player& player = *info.player;
	const int animIndex = info.animIndex;
	const int frameIndex = info.frameIndex;
	const char* animName = info.animName;
	const bool paused = info.paused;
	const pausemenu::PauseText& pauseText = *info.pauseText;
	const int pauseSelection = info.pauseSelection;
	const int warpSelection = info.warpSelection;
	const GameOptions options = gameStateOptions();

	const bool waterStage = stageManagerCurrent() == STAGE_WATER;
	const bool spaceStage = stageManagerCurrent() == STAGE_SPACE;
	const bool sigma1Stage = stageManagerCurrent() == STAGE_SIGMA1;
	const bool sigma2Stage = stageManagerCurrent() == STAGE_SIGMA2;
	const bool sigma3Stage = stageManagerCurrent() == STAGE_SIGMA3;
	const bool sigma4Stage = stageManagerCurrent() == STAGE_SIGMA4;
	const bool stageScaledLights = spaceStage || sigma1Stage || sigma2Stage || sigma3Stage || sigma4Stage;
	const bool zero = gameStateIsZeroActive();
	if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW))
		return 0;
	const u64 drawStarted = waterStage ? svcGetSystemTick() : 0;

	/* The top screen is cleared every frame, so the frames of the
	 * animation do not leave any ghosts behind. */
	C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));

	/* The display transfer of the linked top screen target can leave
	 * the shared graphics state in an unknown shape, so citro2d is
	 * told to prepare it again on every frame. */
	C2D_Prepare();

	C2D_SceneBegin(top);
	const int respawnCover = stageRespawn::coverAlpha(info.respawnTick);
	if (respawnCover == 255)
	{
		saveIndicator::draw();
		achievementsDrawPopup();
		C2D_Flush();
		bottomHud::draw(info.bottom, bottomHud::Mode::Gameplay);
		C3D_FrameEnd(0);
		return drawStarted;
	}
	/* The stage of the game, only the tiles that are on the screen
	 * are drawn.  The layers behind X are drawn first. */
	tilesDrawn = 0;
	const bool fireStage = isFire();
	const bool introStage = stageManagerCurrent() == STAGE_INTRO;
	const bool swampStage = stageManagerCurrent() == STAGE_SWAMP;
	const bool snowStage = stageManagerCurrent() == STAGE_SNOW;
	const bool desertStage = stageManagerCurrent() == STAGE_DESERT;
	const bool trainStage = stageManagerCurrent() == STAGE_TRAIN;
	const bool airStage = stageManagerCurrent() == STAGE_AIR;
	if (stageScaledLights || introStage || fireStage)
		lighting::beginWaterLights();
	if (introStage)
		submitIntroProjectileLights();
	if (fireStage)
		submitFireLights();
	if (zero)
		submitZeroBusterLights(player, stageScaledLights || introStage || fireStage);
	if (waterStage)
	{
		waterstage::prepareMovingLights(player);
		water::enemies::submitLights();
		water::gimmicks::submitLights();
	}
	else if (spaceStage)
	{
		space::enemies::submitLights();
		space::gimmicks::submitLights();
		space::submitLights();
	}
	else if (sigma1Stage)
	{
		sigma1::enemies::submitLights();
		sigma1::gimmicks::submitLights();
		sigma1::submitLights();
	}
	else if (sigma2Stage)
	{
		sigma2::gimmicks::submitLights();
		sigma2::submitLights();
	}
	else if (sigma3Stage)
	{
		sigma3::gimmicks::submitLights();
		sigma3::enemies::submitLights();
		sigma3::bosses::submitLights();
		sigma3::submitLights(player);
	}
	else if (sigma4Stage)
	{
		sigma4::bosses::submitLights();
		sigma4::submitLights(player);
	}
	const u8 caveShade = desertStage ? desert::caveShade(player) : 0;
	const u8 desertWorldBrightness = desertStage ? desert::sunlightBrightness(player.x, player.y, 16) : 255;
	const bool desertArena = desertStage && desert::boss::usesArenaHud();
	const bool shiftedArenaHud = desertArena || (sigma1Stage && sigma1::bosses::usesDesertArenaHud());
	const u8 desertTerrainBrightness = desertArena ? 255 - desert::ambientShade() : desertWorldBrightness;
	if (fireStage)
	{
		drawFireBackground(player);
		feDrawFlowLava((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
	}
	else if (introStage)
	{
		drawIntroBackground();
		introBossDrawBackdrop((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
		propsDrawBackgroundBees((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY), streetlightBeam);
	}
	else if (swampStage)
		swamp::drawParallax(false);
	else if (snowStage)
		snow::drawParallax(false);
	else if (desertStage)
	{
		desert::drawParallax(player, false);
		desert::drawBackgroundLight();
		desert::drawDustParticles(desert::DustLayer::Far);
	}
	else if (trainStage)
		train::drawParallax(false);
	else if (airStage)
		air::drawParallax();
	else if (waterStage)
		waterstage::drawParallax();
	else if (spaceStage)
		space::drawParallax();
	else if (sigma1Stage)
		sigma1::drawParallax();
	else if (sigma2Stage)
		sigma2::drawParallax();
	else if (sigma3Stage)
		sigma3::drawParallax();
	else if (sigma4Stage)
		sigma4::drawParallax();
	drawStageBackground(desertWorldBrightness, desertTerrainBrightness);
	const float offsetX = (float)(VIEW_X - camPixelX);
	const float offsetY = (float)(VIEW_Y - camPixelY);
	if (introStage)
	{
		propsDraw(offsetX, offsetY);
		collectiblesDraw(gameplayImages, offsetX, offsetY);
	}
	else if (fireStage)
	{
		/* z_index 0 to 2, then the Chips and the Heart Tank (z_index 3), then the destroyable
		 * boxes, the pickups and the enemies (z_index 4 and up): an item behind a box stays
		 * hidden until the box is destroyed. */
		feDrawBack(offsetX, offsetY);
		collectiblesDraw(gameplayImages, offsetX, offsetY);
		upgradePodDraw(offsetX, offsetY);
		feDraw(gameplayImages, offsetX, offsetY);
	}
	else if (snowStage)
	{
		collectiblesDraw(gameplayImages, offsetX, offsetY);
		upgradePodDraw(offsetX, offsetY);
		snow::gimmicks::draw(offsetX, offsetY);
	}
	else if (swampStage)
	{
		collectiblesDraw(gameplayImages, offsetX, offsetY);
		swamp::gimmicks::drawBoxes(offsetX, offsetY);
		upgradePodDraw(offsetX, offsetY);
	}
	else if (desertStage)
	{
		collectiblesDraw(gameplayImages, offsetX, offsetY);
		upgradePodDraw(offsetX, offsetY);
		desert::gimmicks::drawRacks(offsetX, offsetY);
	}
	else if (trainStage)
	{
		collectiblesDraw(gameplayImages, offsetX, offsetY);
		train::gimmicks::draw(offsetX, offsetY);
		upgradePodDraw(offsetX, offsetY);
	}
	else if (airStage)
	{
		collectiblesDraw(gameplayImages, offsetX, offsetY);
		air::gimmicks::draw(offsetX, offsetY, player);
		upgradePodDraw(offsetX, offsetY);
	}
	else if (waterStage)
	{
		water::gimmicks::drawBubbles(offsetX, offsetY);
		water::gimmicks::draw(offsetX, offsetY);
		waterstage::drawCollectibles(gameplayImages, offsetX, offsetY);
		upgradePodDraw(offsetX, offsetY);
	}
	else if (spaceStage)
	{
		// Landscape lamps use z=0 in Godot. X's character is at z=5.
		space::gimmicks::drawLamps(offsetX, offsetY);
		collectiblesDraw(gameplayImages, offsetX, offsetY);
		space::drawPickups(gameplayImages, offsetX, offsetY);
		space::gimmicks::draw(offsetX, offsetY);
		upgradePodDraw(offsetX, offsetY, space::drawPodShell);
	}
	else if (sigma1Stage)
	{
		sigma1::drawPickups(gameplayImages, offsetX, offsetY);
		sigma1::gimmicks::draw(offsetX, offsetY);
		upgradePodDraw(offsetX, offsetY);
	}
	else if (sigma2Stage)
	{
		sigma2::drawPickups(gameplayImages, offsetX, offsetY);
		sigma2::gimmicks::draw(offsetX, offsetY);
	}
	else if (sigma3Stage)
	{
		sigma3::drawPickups(gameplayImages, offsetX, offsetY);
		sigma3::gimmicks::draw(offsetX, offsetY);
	}
	else if (sigma4Stage)
		sigma4::drawPickups(gameplayImages, offsetX, offsetY);
	bossDeathDrawBackdrop((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
	if (sigma3Stage)
		sigma3::bosses::drawBeforePlayer(offsetX, offsetY);
	const bool podPose = upgradePodPlayerAnim() != nullptr;
	const bool respawnHidden = stageRespawn::playerHidden(info.respawnTick);
	const bool playerDying = player.state == PLAYER_DEAD &&
	                         player.deathTimer <= PLAYER_DEATH_TICKS - PLAYER_DEATH_POSE_TICKS;
	const bool showPlayer = !respawnHidden && !playerDying && !characterSwap::playerHidden() &&
	    (podPose || (zero && player.state == PLAYER_HURT) || (player.invulnTimer / 4) % 2 == 0) &&
	    !(introStage && vileOutroPlayerHidden()) && !bossDeathPlayerHidden() &&
	    !(snowStage && snow::enemies::rideHidesPlayer(player)) &&
	    !(trainStage && train::enemies::rideHidesPlayer(player)) &&
	    !(spaceStage && space::enemies::rideHidesPlayer(player)) &&
	    !(sigma1Stage && sigma1::enemies::rideHidesPlayer(player));
	const auto drawPlayer = [&]() {
		if (respawnHidden)
		{
			stageRespawn::drawBeam(player, info.respawnTick);
			return;
		}
		if (playerDying)
		{
			drawPlayerDeath(player);
			return;
		}
		if (!showPlayer)
			return;
		if (!zero)
			drawPlayerAfterimages();
		const bool waterLight = !zero && waterStage && waterstage::terrainLightsVisible() &&
		                        gameState.currentWeapon == WEAPON_BUSTER;
		const bool spaceLight = stageScaledLights && gameState.lightsEnabled &&
		                        gameState.currentWeapon == WEAPON_BUSTER;
		// Match the Fire Stage display grade without changing either character's sprite atlas.
		const u32 firePlayerTint = C2D_Color32(172, 172, 172, 255);
		const u32 airPlayerTint = C2D_Color32(AIR_AMBIENT_BRIGHTNESS, AIR_AMBIENT_BRIGHTNESS,
		                                    AIR_AMBIENT_BRIGHTNESS, 255);
		const u32 trainPlayerTint = C2D_Color32(TRAIN_TERRAIN_BRIGHTNESS, TRAIN_TERRAIN_BRIGHTNESS,
		                                      TRAIN_TERRAIN_BRIGHTNESS, 255);
		const u8 snowBrightness = zero ? SNOW_ZERO_BRIGHTNESS : SNOW_X_BRIGHTNESS;
		const u32 snowPlayerTint = C2D_Color32(snowBrightness, snowBrightness, snowBrightness, 255);
		constexpr int SWAMP_PLAYER_DISPLAY_PERCENT = 88;
		const u8 swampBrightness = swampStage ? swamp::ambientBrightness() * SWAMP_PLAYER_DISPLAY_PERCENT / 100 : 255;
		const u32 swampPlayerTint = C2D_Color32(swampBrightness, swampBrightness, swampBrightness, 255);
		const u32 lightTint = fireStage ? firePlayerTint :
		                      airStage && gameState.lightsEnabled ? airPlayerTint :
		                      trainStage && gameState.lightsEnabled ? trainPlayerTint :
		                      snowStage && gameState.lightsEnabled ? snowPlayerTint :
		                      swampStage && gameState.lightsEnabled ? swampPlayerTint :
		                      introStage ? introPlayerLightTint(player, zero) : spaceLight
		                    ? (sigma4Stage ? sigma4::playerLightTint(player)
		                       : sigma3Stage ? sigma3::playerLightTint(player)
		                       : sigma2Stage ? sigma2::playerLightTint(player)
		                       : sigma1Stage ? sigma1::playerLightTint(player)
		                                     : space::playerLightTint(player))
		                    : waterStage && !waterLight ? waterstage::playerLightTint(player) : 0;
		const u8 playerShade = stageScaledLights && !spaceLight
		                     ? (sigma4Stage ? sigma4::playerShade(player)
		                        : sigma3Stage ? sigma3::playerShade(player)
		                        : sigma2Stage ? sigma2::playerShade(player)
		                        : sigma1Stage ? sigma1::playerShade(player)
		                                      : space::playerShade(player))
		                     : waterStage && !waterLight && !lightTint ? waterstage::playerShade(player) : 0;
		if (playerShade)
		{
			C2D_Flush();
			C2D_Fade(C2D_Color32(0, 0, 0, playerShade));
		}
		if (zero)
			zeroSprites::draw(player, lightTint, spaceLight);
		else
			drawSprite(animIndex, frameIndex, &player, lightTint, waterLight, spaceLight);
		if (playerShade)
		{
			C2D_Flush();
			C2D_Fade(0);
		}
		if (snowStage)
			snow::drawBreath(player, animName, offsetX, offsetY);
		else if (sigma2Stage)
			sigma2::drawBreath(player, animName, offsetX, offsetY);
		if (player.state != PLAYER_HURT && player.state != PLAYER_DEAD)
			drawChargeAura(&player, animName);
	};
	if (!zero)
		drawPlayer();
	if (stageManagerZeroAssetsLoaded())
		characterSwap::drawBeams(player);
	enemiesDraw(gameplayImages, offsetX, offsetY);
	if (swampStage)
		swamp::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (snowStage)
		snow::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (desertStage)
		desert::enemies::draw(gameplayImages, offsetX, offsetY, desertWorldBrightness);
	else if (trainStage)
		train::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (airStage)
		air::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (waterStage)
		water::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (spaceStage)
		space::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (sigma1Stage)
		sigma1::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (sigma2Stage)
		sigma2::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (sigma3Stage)
		sigma3::enemies::draw(gameplayImages, offsetX, offsetY);
	pickupsDraw(gameplayImages, offsetX, offsetY);
	if (introStage)
	{
		beeBladerDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		introBossDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		vileDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		vileDrawExitBeam();
	}
	if (fireStage)
		fireBossDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
	if (swampStage)
		swamp::boss::draw(offsetX, offsetY);
	else if (snowStage)
		snow::boss::draw(offsetX, offsetY);
	else if (desertStage)
		desert::boss::draw(offsetX, offsetY);
	else if (trainStage)
		train::boss::draw(offsetX, offsetY);
	else if (airStage)
		air::boss::draw(offsetX, offsetY);
	else if (waterStage)
		water::boss::draw(offsetX, offsetY);
	else if (spaceStage)
		space::boss::draw(offsetX, offsetY);
	else if (sigma1Stage)
		sigma1::bosses::draw(offsetX, offsetY);
	else if (sigma2Stage)
		sigma2::bosses::draw(offsetX, offsetY);
	else if (sigma3Stage)
		sigma3::bosses::draw(offsetX, offsetY);
	else if (sigma4Stage)
		sigma4::bosses::draw(offsetX, offsetY);
	// Zero's Godot sprite (including the saber arc) is above enemy bodies.
	if (zero)
		drawPlayer();
	if (swampStage)
		swamp::boss::drawForeground(offsetX, offsetY);
	vfxDrawExplosions(gameplayImages, offsetX, offsetY, radialLight, !sigma4Stage);
	/* The shots of the buster and the effects of the movement. */
	drawShots();
	drawEffects();
	/* Shutter doors draw over the player and behind Front and Lava. */
	if (fireStage)
	{
		upgradePodDrawEffects(offsetX, offsetY);
		feDrawDoors((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
	}
	if (swampStage || snowStage || desertStage || trainStage || airStage || waterStage || spaceStage || sigma1Stage)
		upgradePodDrawEffects(offsetX, offsetY);
	/* The layer of the stage in front of X: the railing of the
	 * highway hides X, like in the original game. */
	drawStageForeground(player, 255 - caveShade, desertTerrainBrightness);
	drawSandSpreaderFlashes();
	if (desertStage)
		desert::boss::drawBlastEffects(offsetX, offsetY);
	else if (waterStage)
		water::boss::drawFlashes(offsetX, offsetY);
	else if (spaceStage)
	{
		space::enemies::drawFlames(offsetX, offsetY);
		space::boss::drawFlashes(offsetX, offsetY);
	}
	else if (sigma1Stage)
	{
		sigma1::enemies::drawFlames(offsetX, offsetY);
		sigma1::bosses::drawEffects(offsetX, offsetY);
	}
	else if (sigma2Stage)
		sigma2::bosses::drawEffects(offsetX, offsetY);
	else if (sigma3Stage)
		sigma3::bosses::drawEffects(offsetX, offsetY);
	else if (sigma4Stage)
		sigma4::bosses::drawEffects(offsetX, offsetY);
	bossDeathDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
	/* Lights affect the world only: composed before the HUD, dialogue and pause menu. */
	if (!waterStage && !spaceStage && !sigma1Stage && !sigma2Stage && !sigma3Stage && !sigma4Stage)
		lightingComposite();
	if (fireStage)
	{
		feDrawFlames((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		fireBossDrawForeground((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		drawFireLights();
	}
	if (introStage)
	{
		propsDrawDoors((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		if (options.environmentParticles)
			propsDrawAmbient((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		drawStageLighting();
	}
	if (swampStage && options.environmentParticles)
		swamp::drawRain(player);
	if (snowStage && options.environmentParticles)
		snow::drawSnow(player);
	if (sigma2Stage)
	{
		drawSigma2Lights();
		if (options.environmentParticles)
			sigma2::drawSnow();
	}
	if (sigma3Stage)
	{
		drawSigma3Lights();
		if (options.environmentParticles)
			sigma3::drawAmbientParticles(player);
	}
	if (zero)
		drawZeroSaberLights(player, showPlayer && player.hp > 0 && !podPose);
	// Desert's ColorRect covers the finished world. The HUD draws above it.
	if (desertStage)
	{
		desert::drawDustStorm();
		if (options.lowHealthPulse)
			desert::boss::drawLowHealthPulse(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	}
	else if (sigma1Stage && options.lowHealthPulse)
		sigma1::bosses::drawLowHealthPulse(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	if (wakeDark > 0.0f)
	{
		C2D_Flush();
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		drawRect(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT, COLOUR_BLACK);
		if (introStage && gameState.lightsEnabled)
			propsDrawWakeLight(offsetX, offsetY, wakeLightAge());
		C2D_Flush();
		C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
	}
	if (const int alpha = wakeFlashAlpha())
	{
		C2D_Flush();
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		drawRect(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT, C2D_Color32(255, 255, 255, alpha));
		C2D_Flush();
		C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
	}
	if (!wakeState || (wakeState == 3 && wakeDark == 0.0f))
	{
		// health_bar.gd and weapon_bar.gd move their controls down by 115 px on entry.
		const float hudOffsetY = shiftedArenaHud ? 115.0f : 0.0f;
		drawHealthHud(&player, hudOffsetY);
		drawWeaponHud(hudOffsetY);
		if (snowStage)
			snow::enemies::rideDrawHud((float)VIEW_X, (float)VIEW_Y);
		else if (trainStage)
			train::enemies::rideDrawHud((float)VIEW_X, (float)VIEW_Y);
		else if (spaceStage)
			space::enemies::rideDrawHud((float)VIEW_X, (float)VIEW_Y);
		else if (sigma1Stage)
			sigma1::enemies::rideDrawHud((float)VIEW_X, (float)VIEW_Y);
	}
	if (introStage)
	{
		introBossDrawHud((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH);
		introBossDrawOverlay((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
		vileDrawHud((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH);
		vileDrawWarning((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
	}
	if (fireStage)
	{
		fireBossDrawHud((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH);
		fireBossDrawOverlay((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
	}
	if (swampStage)
		swamp::boss::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (snowStage)
		snow::boss::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (desertStage)
		desert::boss::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (trainStage)
		train::boss::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (airStage)
		air::boss::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (waterStage)
		water::boss::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (spaceStage)
		space::boss::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (sigma1Stage)
		sigma1::bosses::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (sigma2Stage)
		sigma2::bosses::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (sigma3Stage)
		sigma3::bosses::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	else if (sigma4Stage)
		sigma4::bosses::drawHud(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	dialogDraw((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
	if (paused)
		drawPauseMenu(pauseText, pauseSelection, warpSelection);
	stageRespawn::drawReady(info.readyAge);
	stageRespawn::drawReady(wakeReadyAge());
	if (respawnCover)
		drawRect(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT, C2D_Color32(0, 0, 0, respawnCover), 0.94f);
	/* The black bars around the picture of the game are drawn over
	 * the world, so that nothing of the stage shows beside it. */
	drawLetterbox();
	saveIndicator::draw();
	if (!paused)
		achievementsDrawPopup();
	C2D_Flush();

	bottomHud::draw(info.bottom, bottomHud::Mode::Gameplay);
	C3D_FrameEnd(0);
	return drawStarted;
}

} // namespace gameview
