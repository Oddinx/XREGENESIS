#include "train_stage.h"

#include <math.h>

#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "stage_manager.h"
#include "train_art.h"
#include "train_electric.h"
#include "train_mountains.h"
#include "train_tile_lights.h"
#include "train_wheel_sparks.h"
#include "vfx.h"

namespace train {
namespace {

constexpr int ART_COUNT = sizeof(trainArtRects) / sizeof(trainArtRects[0]);
constexpr int DETAIL_COUNT = sizeof(trainDetailRects) / sizeof(trainDetailRects[0]);
constexpr int STAR_FRAME_TICKS = 20; // 3.0 FPS in train_level.tscn
constexpr float FOREST_WIDTH = 1899.0f;

Tex3DS_SubTexture s_artRects[ART_COUNT];
Tex3DS_SubTexture s_detailRects[DETAIL_COUNT];
C3D_Tex* s_artTexture;
C3D_Tex* s_detailTexture;
Tex3DS_SubTexture s_mountainRect;
C2D_Image s_mountains;

float s_trees1X = -9217.0f;
float s_trees2X = -9213.0f;
float s_trees3X = -9218.0f;
float s_railX = -9138.0f;
float s_towerFrontX = -9295.0f;
float s_towerBackX = -7298.0f;
int s_starTicks;
float s_particleTime;

void drawWheelSparks()
{
	constexpr int EMITTER_COUNT = sizeof(trainWheelSparkEmitters) / sizeof(trainWheelSparkEmitters[0]);
	constexpr int DIRECTIONS = sizeof(trainWheelSparkDirections) / sizeof(trainWheelSparkDirections[0]);
	constexpr int RAMP_SIZE = sizeof(trainWheelSparkRamp) / sizeof(trainWheelSparkRamp[0]);
	constexpr float LAUNCH_REACH = TRAIN_WHEEL_SPARK_MAX_SPEED * TRAIN_WHEEL_SPARK_LIFE + TRAIN_WHEEL_SPARK_MAX_SIZE;
	constexpr float FALL_REACH = 0.5f * TRAIN_WHEEL_SPARK_GRAVITY * TRAIN_WHEEL_SPARK_LIFE *
	                             TRAIN_WHEEL_SPARK_LIFE + TRAIN_WHEEL_SPARK_MAX_SIZE;
	const float time = s_particleTime * TRAIN_WHEEL_SPARK_SPEED_SCALE;
	const VfxStream stream = { time, time };
	const float ox = (float)(VIEW_X - gameview::camPixelX);
	const float oy = (float)(VIEW_Y - gameview::camPixelY);
	const unsigned brightness = gameState.lightsEnabled ? TRAIN_TERRAIN_BRIGHTNESS : 255;
	for (int i = 0; i < EMITTER_COUNT; ++i)
	{
		const auto& emitter = trainWheelSparkEmitters[i];
		const float x = emitter.x + ox, y = emitter.y + oy;
		if (x + TRAIN_WHEEL_SPARK_MAX_SIZE <= VIEW_X || x - LAUNCH_REACH >= VIEW_RIGHT ||
		    y + FALL_REACH <= VIEW_Y || y - LAUNCH_REACH >= VIEW_BOTTOM)
			continue;

		for (int index = 0; index < TRAIN_WHEEL_SPARK_COUNT; ++index)
		{
			VfxStreamParticle spark;
			if (!vfxSampleStream(stream, TRAIN_WHEEL_SPARK_LIFE, TRAIN_WHEEL_SPARK_COUNT, index,
			                     (u32)(i + 1), spark, TRAIN_WHEEL_SPARK_RANDOMNESS))
				continue;
			const int rampIndex = (int)(spark.age * ((RAMP_SIZE - 1) / TRAIN_WHEEL_SPARK_LIFE) + 0.5f);
			const auto& rgba = trainWheelSparkRamp[rampIndex];
			if (!rgba[3])
				continue;
			const float choice = (spark.offsetX + 1.0f) * (0.5f * DIRECTIONS);
			const int sector = (int)choice;
			const auto& dir = trainWheelSparkDirections[sector];
			const float speed = TRAIN_WHEEL_SPARK_MIN_SPEED + (TRAIN_WHEEL_SPARK_MAX_SPEED - TRAIN_WHEEL_SPARK_MIN_SPEED) *
			                    (0.5f + 0.5f * spark.offsetY);
			const float travel = speed * spark.age;
			const float px = x + dir.x * travel;
			const float py = y + dir.y * travel + 0.5f * TRAIN_WHEEL_SPARK_GRAVITY * spark.age * spark.age;
			const float half = 0.5f * (TRAIN_WHEEL_SPARK_MIN_SIZE + (choice - sector) *
			                           (TRAIN_WHEEL_SPARK_MAX_SIZE - TRAIN_WHEEL_SPARK_MIN_SIZE));
			const float left = roundf(px - half), right = roundf(px + half);
			const float top = roundf(py - half), bottom = roundf(py + half);
			if (right > VIEW_X && left < VIEW_RIGHT && bottom > VIEW_Y && top < VIEW_BOTTOM)
				gameview::drawRect(left, top, right - left, bottom - top,
				                   C2D_Color32(rgba[0] * brightness / 255, rgba[1] * brightness / 255,
				                               rgba[2] * brightness / 255, rgba[3]));
		}
	}
}

Tex3DS_SubTexture subtexture(const C3D_Tex& tex, int x, int y, int w, int h)
{
	return { (u16)w, (u16)h, (float)x / tex.width, 1.0f - (float)y / tex.height,
	         (float)(x + w) / tex.width, 1.0f - (float)(y + h) / tex.height };
}

void drawTiledX(C2D_Image image, float originX, float y, float repeatX, const C2D_ImageTint* tint)
{
	if (!image.subtex)
		return;
	const float w = image.subtex->width;
	const float h = image.subtex->height;
	if (y + h <= 0.0f || y >= VIEW_HEIGHT)
		return;
	const float first = originX - floorf((originX + w) / repeatX) * repeatX;
	for (float x = first; x < VIEW_WIDTH; x += repeatX)
	{
		if (x + w > 0.0f)
			C2D_DrawImageAt(image, VIEW_X + roundf(x), VIEW_Y + roundf(y), 0.0f, tint);
	}
}

void drawTiledWithLight(C2D_Image image, float x, float y, float repeatX, u8 brightness)
{
	if (!gameState.lightsEnabled)
	{
		drawTiledX(image, x, y, repeatX, nullptr);
		return;
	}
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	drawTiledX(image, x, y, repeatX, &tint);
	C2D_SetTintMode(C2D_TintSolid);
}

void drawForestLayer(float posX, float posY, float scrollX, float scrollY, const unsigned char rgb[3])
{
	const C2D_Image left = detailImage(TRAIN_FOREST_LEFT_RECT);
	const C2D_Image right = detailImage(TRAIN_FOREST_RIGHT_RECT);
	if (!left.subtex || !right.subtex)
		return;
	// Godot Parallax2D with follow_viewport = false moves in screen space by -(1 - scroll_scale) * cam.
	const float y = roundf(posY - left.subtex->height * 0.5f - (1.0f - scrollY) * gameview::camPixelY);
	if (y + left.subtex->height <= 0.0f || y >= VIEW_HEIGHT)
		return;
	const float origin = roundf(posX - FOREST_WIDTH * 0.5f - (1.0f - scrollX) * gameview::camPixelX);
	const float first = origin - floorf((origin + FOREST_WIDTH) / FOREST_WIDTH) * FOREST_WIDTH;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(rgb[0], rgb[1], rgb[2], 255), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	for (float x = first; x < VIEW_WIDTH; x += FOREST_WIDTH)
	{
		if (x + left.subtex->width > 0.0f && x < VIEW_WIDTH)
			C2D_DrawImageAt(left, VIEW_X + x, VIEW_Y + y, 0.0f, &tint);
		const float rx = x + left.subtex->width;
		if (rx + right.subtex->width > 0.0f && rx < VIEW_WIDTH)
			C2D_DrawImageAt(right, VIEW_X + rx, VIEW_Y + y, 0.0f, &tint);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

} // namespace

bool load(C3D_Tex& mountainTexture)
{
	C3D_Tex* const art = stageManagerBgTexture();
	C3D_Tex* const detail = stageManagerBgAnimTexture();
	if (!art || !detail)
		return false;
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const TrainArtRect& r = trainArtRects[i];
		s_artRects[i] = subtexture(*art, r.x, r.y, r.w, r.h);
	}
	for (int i = 0; i < DETAIL_COUNT; ++i)
	{
		const TrainArtRect& r = trainDetailRects[i];
		s_detailRects[i] = subtexture(*detail, r.x, r.y, r.w, r.h);
	}
	s_artTexture = art;
	s_detailTexture = detail;
	s_mountainRect = subtexture(mountainTexture, 0, 0, TRAIN_MOUNTAIN_WIDTH, TRAIN_MOUNTAIN_HEIGHT);
	s_mountains = { &mountainTexture, &s_mountainRect };
	s_trees1X = -9217.0f;
	s_trees2X = -9213.0f;
	s_trees3X = -9218.0f;
	s_railX = -9138.0f;
	s_towerFrontX = -9295.0f;
	s_towerBackX = -7298.0f;
	s_starTicks = 0;
	s_particleTime = 0.0f;
	return true;
}

void exit()
{
	s_artTexture = s_detailTexture = nullptr;
	s_mountains = {};
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int step = trainAnims[anim.id].start + anim.frame;
	const int index = gameState.lightsEnabled ? trainDoorLitRects[step] : trainAnimSteps[step].rect;
	return artImage(index);
}

C2D_Image artImage(int rect)
{
	return s_artTexture && rect >= 0 ? C2D_Image{ s_artTexture, &s_artRects[rect] } : C2D_Image{};
}

C2D_Image detailImage(int rect)
{
	return s_detailTexture && rect >= 0 ? C2D_Image{ s_detailTexture, &s_detailRects[rect] } : C2D_Image{};
}

void updateAmbient(const Player&, float dt)
{
	s_particleTime += dt;
	if (++s_starTicks >= STAR_FRAME_TICKS * 4)
		s_starTicks = 0;

	if (s_trees1X <= -11276.0f)
		s_trees1X = -9381.0f;
	s_trees1X -= 500.0f * dt;

	if (s_trees2X <= -10010.0f)
		s_trees2X = -9377.0f;
	s_trees2X -= 400.0f * dt;

	if (s_trees3X <= -10015.0f)
		s_trees3X = -9382.0f;
	s_trees3X -= 300.0f * dt;

	if (s_railX <= -10468.0f)
		s_railX = -9444.0f;
	s_railX -= 600.0f * dt;

	if (s_towerFrontX < -25000.0f)
		s_towerFrontX = -9295.0f;
	s_towerFrontX -= 675.0f * dt;

	if (s_towerBackX < -20000.0f)
		s_towerBackX = -7298.0f;
	s_towerBackX -= 600.0f * dt;
}

void drawElectricSparks(float offsetX, float offsetY)
{
	constexpr int EMITTER_COUNT = sizeof(trainSparkEmitters) / sizeof(trainSparkEmitters[0]);
	constexpr int RAMP_SIZE = sizeof(trainSparkRamp) / sizeof(trainSparkRamp[0]);
	constexpr float HALF_LIFE_SQUARED = 0.5f * TRAIN_SPARK_LIFE * TRAIN_SPARK_LIFE;
	constexpr float VERTICAL_REACH = TRAIN_SPARK_EXTENT_Y + TRAIN_SPARK_MAX_SIZE;
	const float time = s_particleTime * TRAIN_SPARK_SPEED;
	const VfxStream stream{ time, time };
	for (int i = 0; i < EMITTER_COUNT; ++i)
	{
		const TrainSparkEmitter& emitter = trainSparkEmitters[i];
		const float x = emitter.x + offsetX;
		const float y = emitter.y + offsetY;
		const float reach = TRAIN_SPARK_EXTENT_X + fabsf(emitter.accelerationX) * HALF_LIFE_SQUARED + TRAIN_SPARK_MAX_SIZE;
		if (x + reach <= VIEW_X || x - reach >= VIEW_RIGHT ||
		    y + VERTICAL_REACH <= VIEW_Y || y - VERTICAL_REACH >= VIEW_BOTTOM)
			continue;

		for (int index = 0; index < TRAIN_SPARK_COUNT; ++index)
		{
			VfxStreamParticle spark;
			if (!vfxSampleStream(stream, TRAIN_SPARK_LIFE, TRAIN_SPARK_COUNT, index, (u32)i, spark))
				continue;
			const int rampIndex = (int)(spark.age * ((RAMP_SIZE - 1) / TRAIN_SPARK_LIFE) + 0.5f);
			const unsigned char* rgba = trainSparkRamp[rampIndex];
			if (!rgba[3])
				continue;
			const float size = roundf(TRAIN_SPARK_MIN_SIZE + (TRAIN_SPARK_MAX_SIZE - TRAIN_SPARK_MIN_SIZE) *
			                          (0.5f + 0.5f * spark.offsetX));
			const float px = x + spark.offsetX * TRAIN_SPARK_EXTENT_X +
			                 0.5f * emitter.accelerationX * spark.age * spark.age;
			const float py = y + spark.offsetY * TRAIN_SPARK_EXTENT_Y;
			gameview::drawRect(roundf(px - size * 0.5f), roundf(py - size * 0.5f), size, size,
			                   C2D_Color32(rgba[0], rgba[1], rgba[2], rgba[3]));
		}
	}
}

void drawParallax(bool foreground)
{
	if (!s_artTexture || !s_detailTexture)
		return;

	if (!foreground)
	{
		// Background6: Animated stars
		const int starFrame = (s_starTicks / STAR_FRAME_TICKS) & 3;
		const C2D_Image stars = detailImage(TRAIN_STAR_RECTS[starFrame]);
		if (stars.subtex)
		{
			for (float x = 0.0f; x < VIEW_WIDTH; x += stars.subtex->width)
				C2D_DrawImageAt(stars, VIEW_X + x, VIEW_Y, 0.0f);
		}

		// Background5 & Background4: Distant mountains
		C2D_SetTintMode(C2D_TintMult);
		for (const TrainMountainLayer& layer : trainMountainLayers)
		{
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32(layer.rgb[0], layer.rgb[1], layer.rgb[2], 255), 1.0f);
			drawTiledX(s_mountains, layer.x, layer.y - layer.scrollY * gameview::camPixelY,
			           TRAIN_MOUNTAIN_WIDTH, &tint);
		}
		C2D_SetTintMode(C2D_TintSolid);

		// Background3, Background2, Background1: Scrolling forest layers (follow_viewport = false)
		const unsigned char trees1NightRgb[3] = {
			(unsigned char)(TRAIN_TREES1_RGB[0] * 0.7f),
			(unsigned char)(TRAIN_TREES1_RGB[1] * 0.7f),
			(unsigned char)(TRAIN_TREES1_RGB[2] * 0.7f),
		};
		drawForestLayer(s_trees3X, -87.0f, 0.09f, 0.01f, TRAIN_TREES3_RGB);
		drawForestLayer(s_trees2X, -50.0f, 0.12f, 0.03f, TRAIN_TREES2_RGB);
		drawForestLayer(s_trees1X, -13.0f, 0.15f, 0.05f, trees1NightRgb);

		// Background7: PassingTowerBack (follow_viewport = false, scroll_scale = 0 -> world space)
		const C2D_Image towerBack = artImage(TRAIN_TOWER_BACK_RECT);
		if (towerBack.subtex)
			drawTiledWithLight(towerBack, -2397.0f + s_towerBackX - towerBack.subtex->width * 0.5f - gameview::camPixelX,
			                   -981.0f + 937.0f - towerBack.subtex->height * 0.5f - gameview::camPixelY,
			                   5000.0f, TRAIN_TERRAIN_BRIGHTNESS);
	}
	else
	{
		// Foreground1: TrainRail (follow_viewport = false, scroll_scale = 0 -> world space)
		const C2D_Image rail = artImage(TRAIN_RAIL_RECT);
		if (rail.subtex)
			drawTiledWithLight(rail, -15.0f + s_railX - rail.subtex->width * 0.5f - gameview::camPixelX,
			                   395.0f - 298.0f - rail.subtex->height * 0.5f - gameview::camPixelY,
			                   1024.0f, TRAIN_RAIL_LIT_BRIGHTNESS);

		// Foreground2: PassingTower (follow_viewport = false, scroll_scale = 0 -> world space)
		const C2D_Image towerFront = artImage(gameState.lightsEnabled ? TRAIN_TOWER_FRONT_LIT_RECT : TRAIN_TOWER_FRONT_RECT);
		if (towerFront.subtex)
			drawTiledX(towerFront, -173.0f + s_towerFrontX - towerFront.subtex->width * 0.5f - gameview::camPixelX,
			           1076.0f - 1046.0f - towerFront.subtex->height * 0.5f - gameview::camPixelY, 6000.0f, nullptr);

		// FX/Sparks follows the foreground rail and towers in the Godot scene.
		drawWheelSparks();
	}
}

void drawLandscapeTower(float offsetX, float offsetY)
{
	const C2D_Image tower = artImage(TRAIN_TOWER_BACK_RECT);
	if (!tower.subtex)
		return;
	const float x = roundf(TRAIN_LANDSCAPE_TOWER_X + offsetX);
	const float y = roundf(TRAIN_LANDSCAPE_TOWER_Y + offsetY);
	if (x + tower.subtex->width <= VIEW_X || x >= VIEW_RIGHT || y + tower.subtex->height <= VIEW_Y || y >= VIEW_BOTTOM)
		return;
	C2D_ImageTint tint;
	const unsigned ambient = gameState.lightsEnabled ? TRAIN_TERRAIN_BRIGHTNESS : 255;
	C2D_PlainImageTint(&tint, C2D_Color32(TRAIN_LANDSCAPE_TOWER_RGB[0] * ambient / 255,
	                                     TRAIN_LANDSCAPE_TOWER_RGB[1] * ambient / 255,
	                                     TRAIN_LANDSCAPE_TOWER_RGB[2] * ambient / 255, 255), 1.0f);
	C2D_SetTintMode(C2D_TintMult);
	C2D_DrawImageAt(tower, x, y, 0.0f, &tint);
	C2D_SetTintMode(C2D_TintSolid);
}

} // namespace train
