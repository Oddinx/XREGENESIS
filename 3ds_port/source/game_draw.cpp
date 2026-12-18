/* Top-screen frame composition: stage layers, letterbox and the draw order of every system. */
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
#include "boss_intro.h"
#include "boss_vile.h"
#include "boss_fire.h"
#include "boss_swamp.h"
#include "boss_snow.h"
#include "camera.h"
#include "collectibles.h"
#include "dialog.h"
#include "enemies.h"
#include "fire_entities.h"
#include "fire_progression.h"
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
#include "swamp_progression.h"
#include "swamp_enemies.h"
#include "snow_enemies.h"
#include "snow_gimmicks.h"
#include "swamp_gimmicks.h"
#include "swamp_stage.h"
#include "snow_progression.h"
#include "snow_stage.h"
#include "vfx.h"
#include "weapons.h"
#include "upgrade_pod.h"
#include "lighting.h"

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

/* Draw the layers of the stage between the first and the last layer.
 *
 * Only the tiles that lie in the picture of the camera are drawn, and every
 * tile is moved by the place of the camera, so that the stage scrolls while
 * X walks through it.  The layers are drawn from the back to the front. */
static void drawStageLayers(int firstLayer, int lastLayer, u8 opacity = 255)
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
	firstX = floorDivInt(camPixelX, STAGE_TILE_SIZE);
	lastX = floorDivInt(camPixelX + VIEW_WIDTH - 1, STAGE_TILE_SIZE);
	firstY = floorDivInt(camPixelY, STAGE_TILE_SIZE);
	lastY = floorDivInt(camPixelY + VIEW_HEIGHT - 1, STAGE_TILE_SIZE);

	for (layer = firstLayer; layer <= lastLayer && layer < stage->layerCount;
	     ++layer)
	{
		const StageLayer* map = &stage->layers[layer];
		const bool shaded = (map->red != 255 || map->green != 255 || map->blue != 255);
		C2D_ImageTint tint;
		if (shaded)
		{
			C2D_Flush();
			C2D_SetTintMode(C2D_TintMult);
			C2D_PlainImageTint(&tint, C2D_Color32(map->red, map->green, map->blue, opacity), 1.0f);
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

			for (tileX = firstX; tileX <= lastX; ++tileX)
			{
				int indexX = tileX - stage->originX;
				int number;
				C2D_DrawParams params;

				if (indexX < 0 || indexX >= stage->width)
					continue;

				number = map->grid[indexY * stage->width + indexX];
				if (number == 0xFFFF)
					continue;

				params.pos.x = (float)VIEW_X + (float)(tileX * STAGE_TILE_SIZE) -
				               (float)camPixelX;
				params.pos.y = (float)VIEW_Y + (float)(tileY * STAGE_TILE_SIZE) -
				               (float)camPixelY;
				params.pos.w = (float)STAGE_TILE_SIZE;
				params.pos.h = (float)STAGE_TILE_SIZE;
				params.center.x = 0.0f;
				params.center.y = 0.0f;
				params.depth = 0.0f;
				params.angle = 0.0f;

				C2D_DrawImage(stageTileImage(number), &params, layerTint);
				tilesDrawn++;
			}
		}
		if (shaded)
		{
			C2D_Flush();
			C2D_SetTintMode(C2D_TintSolid);
		}
	}
}

static void drawSwampWaterBackground()
{
	// water.gdshader multiplies the blue mask by the scene behind it.
	// The source mask has binary alpha, so discard holes before multiplying.
	C2D_Flush();
	C3D_AlphaTest(true, GPU_GREATER, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ZERO, GPU_ZERO, GPU_ONE);
	drawStageLayers(SWAMP_WATER_BACKGROUND_LAYER, SWAMP_WATER_BACKGROUND_LAYER);
	C2D_Flush();
	C3D_AlphaTest(false, GPU_ALWAYS, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
	               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}

/* Draw the layers of the stage that lie behind X. */
static void drawStageBackground(void)
{
	if (stageManagerCurrent() == STAGE_SWAMP)
	{
		drawStageLayers(0, 1); // Swamp's two back layers are below the shutters (z=0).
		swamp::drawDoors((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
		drawSwampWaterBackground();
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
static void drawStageForeground(void)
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
	if (isFire())
	{
		drawStageLayers(FIRE_FOREGROUND_FIRST_LAYER, STAGE_LAYER_COUNT - 1);
		return;
	}
	drawStageLayers(STAGE_FRONT_LAYER, STAGE_FRONT_LAYER);
}

void renderFrame(const FrameInfo& info)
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

	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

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
	drawStageBackground();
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
	bossDeathDrawBackdrop((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
	/* X himself. */
	const bool podPose = upgradePodPlayerAnim() != nullptr;
	if ((podPose || (player.invulnTimer / 4) % 2 == 0) && vileOutroPose() != 5 && !bossDeathPlayerHidden() &&
	    !(snowStage && snow::enemies::rideHidesPlayer(player)))
	{
		drawSprite(animIndex, frameIndex, &player);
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
	if (swampStage || snowStage)
		upgradePodDrawEffects(offsetX, offsetY);
	/* The layer of the stage in front of X: the railing of the
	 * highway hides X, like in the original game. */
	drawStageForeground();
	bossDeathDraw((float)(VIEW_X - camPixelX), (float)(VIEW_Y - camPixelY));
	/* Lights affect the world only: composed before the HUD, dialogue and pause menu. */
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
	if (wakeDark > 0.0f)
		drawRect((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT,
		         C2D_Color32(0, 0, 0, (u8)(wakeDark * 255.0f)), 0.1f);
	if (!wakeState)
	{
		drawHealthHud(&player);
		drawWeaponHud();
		if (snowStage)
			snow::enemies::rideDrawHud((float)VIEW_X, (float)VIEW_Y);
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
	dialogDraw((float)VIEW_X, (float)VIEW_Y, (float)VIEW_WIDTH, (float)VIEW_HEIGHT);
	if (paused)
		drawPauseMenu(pauseText, pauseSelection, warpSelection);
	/* The black bars around the picture of the game are drawn over
	 * the world, so that nothing of the stage shows beside it. */
	drawLetterbox();
	C2D_Flush();

	C3D_FrameEnd(0);
}

} // namespace gameview
