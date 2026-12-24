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

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_death.h"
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
#include "camera.h"
#include "collectibles.h"
#include "desert_progression.h"
#include "desert_stage.h"
#include "train_progression.h"
#include "train_tile_lights.h"
#include "train_enemies.h"
#include "train_stage.h"
#include "air_gimmicks.h"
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
#include "gameplay_anims.h"
#include "intro_bridge_lights.h"
#include "intro_progression.h"
#include "menu.h"
#include "pause_menu.h"
#include "pickups.h"
#include "player.h"
#include "props.h"
#include "stage.h"
#include "stage_flow.h"
#include "stage_manager.h"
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
#include "snow_stage.h"
#include "vfx.h"
#include "weapons.h"
#include "upgrade_pod.h"
#include "lighting.h"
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

static void setTileLightTint(C2D_ImageTint& tint, const IntroBridgeTileLight& light, const StageLayer& map,
                             u8 brightness, u8 opacity)
{
	constexpr C2D_Corner corners[] = { C2D_TopLeft, C2D_TopRight, C2D_BotLeft, C2D_BotRight };
	for (int i = 0; i < 4; ++i)
	{
		const u8 shade = light.corners[i] * brightness / 255;
		C2D_SetImageTint(&tint, corners[i], C2D_Color32(map.red * shade / 255,
		                 map.green * shade / 255, map.blue * shade / 255, opacity), 1.0f);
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
	const bool trainLights = stageId == STAGE_TRAIN && gameState.lightsEnabled;
	const bool airLights = stageId == STAGE_AIR && gameState.lightsEnabled;
	const bool waterStage = stageId == STAGE_WATER;
	const bool waterLights = waterStage && waterstage::terrainLightsVisible();
	const bool spaceLights = stageId == STAGE_SPACE && gameState.lightsEnabled;
	const bool sigma1Lights = stageId == STAGE_SIGMA1 && gameState.lightsEnabled;
	const bool spikeLights = isFire() && gameState.lightsEnabled;
	const IntroBridgeLightLayer* tileLights = trainLights ? trainTileLightLayers :
		(intro && gameState.lightsEnabled ? introBridgeLightLayers : nullptr);
	const int lightLayerCount = trainLights ? TRAIN_FRONT_LAYER + 1 : STAGE_FRONT_LAYER + 1;
	const u8 ambient = intro ? INTRO_TERRAIN_BRIGHTNESS : trainLights ? TRAIN_TERRAIN_BRIGHTNESS : 255;
	const u8 layerBrightness = brightness * ambient / 255;
	for (layer = firstLayer; layer <= lastLayer && layer < stage->layerCount;
	     ++layer)
	{
		const StageLayer* map = &stage->layers[layer];
		const WaterTileSpan* waterSpan = waterStage ? &waterTileSpans[layer] : nullptr;
		const IntroBridgeTileLight* light = nullptr;
		const IntroBridgeTileLight* end = nullptr;
		const FireSpikeGlowTile* spike = nullptr;
		const FireSpikeGlowTile* lastSpike = nullptr;
		const AirPillarFlame* flame = nullptr;
		const AirPillarFlame* lastFlame = nullptr;
		if (tileLights && layer < lightLayerCount && tileLights[layer].count)
		{
			light = tileLights[layer].tiles;
			end = light + tileLights[layer].count;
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
		const bool scaledLighting = waterLights || spaceLights || sigma1LayerLights;
		const bool shaded = scaledLighting || layerBrightness != 255 || map->red != 255 || map->green != 255 || map->blue != 255;
		C2D_ImageTint tint;
		if (shaded)
		{
			if (scaledLighting)
				lighting::beginWaterScaledTint();
			else
				C2D_Flush();
			C2D_SetTintMode(C2D_TintMult);
			C2D_PlainImageTint(&tint, C2D_Color32(map->red * layerBrightness / 255,
			                                   map->green * layerBrightness / 255,
			                                   map->blue * layerBrightness / 255, opacity), 1.0f);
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
			if (light != end || spike != lastSpike || flame != lastFlame)
			{
				const unsigned firstCell = rowOffset + std::max(0, firstX - stage->originX);
				light = firstLitCell(light, end, firstCell);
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
				if (tileLight)
				{
					setTileLightTint(lightTint, *tileLight, *map, brightness, opacity);
					tileTint = &lightTint;
				}
				u32 waterLight[4];
				const bool litWaterTile = waterLights && waterstage::terrainLightTile(layer, tileX, tileY, waterLight);
				if (litWaterTile)
				{
					setWaterTileLightTint(lightTint, waterLight, opacity);
					tileTint = &lightTint;
				}
				if (spaceLights || sigma1LayerLights)
				{
					u32 light[4];
					if (sigma1LayerLights)
						sigma1::terrainLightTile(layer, tileX, tileY, light);
					else
						space::terrainLightTile(layer, tileX, tileY, light);
					setWaterTileLightTint(lightTint, light, opacity);
					tileTint = &lightTint;
				}
				if (spike != lastSpike && spike->cell == cell)
				{
					number = spike->tile;
					tileTint = nullptr; // This tile already contains the ambient and red light.
					++spike;
				}
				if (flame != lastFlame && flame->cell == cell)
				{
					number = flame->tile;
					tileTint = nullptr; // The pillar tile already includes the Back layer tint.
					++flame;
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
		drawStageLayers(SIGMA1_BACK_LAYER, SIGMA1_BACK2_LAYER);
		drawWaterBackground(SIGMA1_WATER_BACKGROUND_LAYER);
		sigma1::gimmicks::drawBack(ox, oy);
		drawStageLayers(SIGMA1_MID_LAYER, SIGMA1_MID_LAYER);
		sigma1::drawDoors(ox, oy);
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

	const bool waterStage = stageManagerCurrent() == STAGE_WATER;
	const bool spaceStage = stageManagerCurrent() == STAGE_SPACE;
	const bool sigma1Stage = stageManagerCurrent() == STAGE_SIGMA1;
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	const u64 drawStarted = waterStage ? svcGetSystemTick() : 0;

	/* The top screen is cleared every frame, so the frames of the
	 * animation do not leave any ghosts behind. */
	C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));

	/* The display transfer of the linked top screen target can leave
	 * the shared graphics state in an unknown shape, so citro2d is
	 * told to prepare it again on every frame. */
	C2D_Prepare();

	C2D_SceneBegin(top);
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
	if (waterStage)
	{
		waterstage::prepareMovingLights(player);
		water::enemies::submitLights();
		water::gimmicks::submitLights();
	}
	else if (spaceStage)
	{
		lighting::beginWaterLights();
		space::enemies::submitLights();
		space::gimmicks::submitLights();
		space::submitLights();
	}
	else if (sigma1Stage)
	{
		lighting::beginWaterLights();
		sigma1::enemies::submitLights();
		sigma1::gimmicks::submitLights();
		sigma1::submitLights();
	}
	const u8 caveShade = desertStage ? desert::caveShade(player) : 0;
	const u8 backgroundShade = desertStage ? desert::backgroundShade(caveShade) : 0;
	const bool desertArena = desertStage && desert::boss::usesArenaHud();
	const u8 desertTerrainBrightness = 255 - (desertArena ? desert::ambientShade() : backgroundShade);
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
		desert::drawDustParticles(desert::DustLayer::Far);
		if (backgroundShade)
			drawRect(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT, C2D_Color32(0, 0, 0, backgroundShade));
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
	drawStageBackground(255 - backgroundShade, desertTerrainBrightness);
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
	}
	bossDeathDrawBackdrop((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
	/* X himself. */
	const bool podPose = upgradePodPlayerAnim() != nullptr;
	if ((podPose || (player.invulnTimer / 4) % 2 == 0) && vileOutroPose() != 5 && !bossDeathPlayerHidden() &&
	    !(snowStage && snow::enemies::rideHidesPlayer(player)) &&
	    !(trainStage && train::enemies::rideHidesPlayer(player)) &&
	    !(spaceStage && space::enemies::rideHidesPlayer(player)) &&
	    !(sigma1Stage && sigma1::enemies::rideHidesPlayer(player)))
	{
		const bool waterLight = waterStage && waterstage::terrainLightsVisible() &&
		                        gameState.currentWeapon == WEAPON_BUSTER;
		const bool spaceLight = (spaceStage || sigma1Stage) && gameState.lightsEnabled &&
		                        gameState.currentWeapon == WEAPON_BUSTER;
		const u32 lightTint = spaceLight ? (sigma1Stage ? sigma1::playerLightTint(player) : space::playerLightTint(player)) :
		                      waterStage && !waterLight ? waterstage::playerLightTint(player) : 0;
		const u8 playerShade = (spaceStage || sigma1Stage) && !spaceLight
		                     ? (sigma1Stage ? sigma1::playerShade(player) : space::playerShade(player))
		                     : waterStage && !waterLight && !lightTint ? waterstage::playerShade(player) : 0;
		if (playerShade)
		{
			C2D_Flush();
			C2D_Fade(C2D_Color32(0, 0, 0, playerShade));
		}
		drawSprite(animIndex, frameIndex, &player, lightTint, waterLight, spaceLight);
		if (playerShade)
		{
			C2D_Flush();
			C2D_Fade(0);
		}
		if (snowStage)
			snow::drawBreath(player, animName, offsetX, offsetY);
		if (player.state != PLAYER_HURT && player.state != PLAYER_DEAD)
			drawChargeAura(&player, animName);
	}
	enemiesDraw(gameplayImages, offsetX, offsetY);
	if (swampStage)
		swamp::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (snowStage)
		snow::enemies::draw(gameplayImages, offsetX, offsetY);
	else if (desertStage)
		desert::enemies::draw(gameplayImages, offsetX, offsetY, 255 - backgroundShade);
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
	pickupsDraw(gameplayImages, offsetX, offsetY);
	if (introStage)
	{
		beeBladerDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		introBossDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		vileDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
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
	vfxDrawExplosions(gameplayImages, offsetX, offsetY, radialLight);
	/* The shots of the buster and the effects of the movement. */
	drawShots();
	drawEffects();
	/* Moving walls (z=5) and shutter doors draw over X but BEHIND Front (z=9) and Lava (z=6). */
	if (fireStage)
	{
		upgradePodDrawEffects(offsetX, offsetY);
		feDrawDoors((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
	}
	if (swampStage || snowStage || desertStage || trainStage || airStage || waterStage || spaceStage)
		upgradePodDrawEffects(offsetX, offsetY);
	/* The layer of the stage in front of X: the railing of the
	 * highway hides X, like in the original game. */
	drawStageForeground(player, 255 - caveShade, desertTerrainBrightness);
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
		sigma1::enemies::drawFlames(offsetX, offsetY);
	bossDeathDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
	/* Lights affect the world only: composed before the HUD, dialogue and pause menu. */
	if (!waterStage && !spaceStage && !sigma1Stage)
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
		propsDrawAmbient((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		drawStageLighting();
	}
	if (swampStage)
		swamp::drawRain(player);
	if (snowStage)
		snow::drawSnow(player);
	// Desert's ColorRect covers the finished world. The HUD draws above it.
	if (desertStage)
	{
		desert::drawDustStorm();
		desert::boss::drawLowHealthPulse(VIEW_X, VIEW_Y, VIEW_WIDTH, VIEW_HEIGHT);
	}
	if (wakeDark > 0.0f)
		drawRect((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT,
		         C2D_Color32(0, 0, 0, (u8)(wakeDark * 255.0f)), 0.1f);
	if (!wakeState)
	{
		// health_bar.gd and weapon_bar.gd move their controls down by 115 px on entry.
		const float hudOffsetY = desertArena ? 115.0f : 0.0f;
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
		vileDrawOverlay((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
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
	dialogDraw((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
	if (paused)
		drawPauseMenu(pauseText, pauseSelection, warpSelection);
	/* The black bars around the picture of the game are drawn over
	 * the world, so that nothing of the stage shows beside it. */
	drawLetterbox();
	C2D_Flush();

	C3D_FrameEnd(0);
	return drawStarted;
}

} // namespace gameview
