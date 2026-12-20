#include "water_stage.h"

#include <cmath>

#include "enemy_common.h"
#include "game_view.h"
#include "water_art.h"
#include "water_internal.h"
#include "water_progression.h"

namespace waterstage {
namespace {

using namespace gameview;

enum class Background { Entrance, Waterfall, Cavern };

constexpr int ART_COUNT = sizeof(waterArtRects) / sizeof(*waterArtRects);
constexpr int BIRD_COUNT = sizeof(waterBirds) / sizeof(*waterBirds);
C3D_Tex* s_textures;
Tex3DS_SubTexture s_art[ART_COUNT];
SpriteAnim s_waterfall;
SpriteAnim s_birds[BIRD_COUNT];
Background s_background;
float s_birdTime;

Background backgroundFor(const Player& player, bool finalCheckpoint)
{
	if (finalCheckpoint)
		return Background::Cavern;
	if (player.x - WATER_PLAYER_ORIGIN_X <= -10950.0f)
		return Background::Entrance;
	return player.y <= 900.0f ? Background::Waterfall : Background::Cavern;
}

bool visible(int layer)
{
	switch (s_background)
	{
		case Background::Entrance: return layer == 1 || layer == 2;
		case Background::Waterfall: return layer == 5 || layer == 7;
		case Background::Cavern: return layer == 6;
	}
	return false;
}

C2D_Image artImage(int index)
{
	return { &s_textures[waterArtRects[index].texture], &s_art[index] };
}

float firstRepeat(float origin, float extent, float period)
{
	return period > 0.0f ? origin - std::floor((origin + extent) / period) * period : origin;
}

void drawWaterfallFill(float x, float y)
{
	const auto& box = WATER_FALL_FILL;
	const auto& rgba = WATER_FALL_FILL_RGBA;
	const float top = std::round(y + box[1]);
	if (top < VIEW_HEIGHT && y + box[3] > 0)
		drawRect(VIEW_X + std::round(x + box[0]), VIEW_Y + top, box[2] - box[0], box[3] - box[1],
		         C2D_Color32(rgba[0], rgba[1], rgba[2], rgba[3]));
}

void drawLayer(const WaterParallaxLayer& layer)
{
	const C2D_Image image = layer.image >= 0 ? artImage(layer.image) : animImage(s_waterfall);
	if (!image.subtex)
		return;
	const float w = image.subtex->width, h = image.subtex->height;
	const float centerX = layer.offset[0] - layer.factor[0] * camPixelX;
	const float centerY = layer.offset[1] - layer.factor[1] * camPixelY;
	const float firstX = firstRepeat(centerX - w * 0.5f, w, layer.period[0]);
	const float firstY = firstRepeat(centerY - h * 0.5f, h, layer.period[1]);
	const float stepX = layer.period[0] > 0 ? layer.period[0] : VIEW_WIDTH + w;
	const float stepY = layer.period[1] > 0 ? layer.period[1] : VIEW_HEIGHT + h;
	for (float y = firstY; y < VIEW_HEIGHT; y += stepY)
	{
		for (float x = firstX; x < VIEW_WIDTH; x += stepX)
		{
			if (x + w > 0 && y + h > 0)
				C2D_DrawImageAt(image, VIEW_X + std::round(x), VIEW_Y + std::round(y), 0);
			if (layer.animation == WATER_WATERFALL && x + w > 0)
				drawWaterfallFill(x + w * 0.5f, y + h * 0.5f);
			if (layer.period[0] <= 0)
				break;
		}
		if (layer.period[1] <= 0)
			break;
	}
}

void drawBirds()
{
	for (int i = 0; i < BIRD_COUNT; ++i)
	{
		const auto& bird = waterBirds[i];
		const float x = bird.x + bird.vx * s_birdTime;
		const float y = bird.y + bird.vy * s_birdTime;
		if (!enemyNearView(x, y, 16.0f))
			continue;
		const C2D_Image image = animImage(s_birds[i]);
		if (image.subtex)
			C2D_DrawImageAt(image, std::round(VIEW_X - camPixelX + x - image.subtex->width * 0.5f),
			                std::round(VIEW_Y - camPixelY + y - image.subtex->height * 0.5f), 0);
	}
}

}

bool load(C3D_Tex* textures)
{
	if (!textures)
		return false;
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const auto& rect = waterArtRects[i];
		const C3D_Tex& tex = textures[rect.texture];
		s_art[i] = { static_cast<u16>(rect.w), static_cast<u16>(rect.h),
		             float(rect.x) / tex.width, 1.0f - float(rect.y) / tex.height,
		             float(rect.x + rect.w) / tex.width, 1.0f - float(rect.y + rect.h) / tex.height };
	}
	s_textures = textures;
	return true;
}

void exit()
{
	s_textures = nullptr;
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int index = waterAnimSteps[waterAnims[anim.id].start + anim.frame].rect;
	return s_textures && index >= 0 ? artImage(index) : C2D_Image{};
}

void resetBackground(const Player& player, bool finalCheckpoint)
{
	s_background = backgroundFor(player, finalCheckpoint);
	s_birdTime = 0.0f;
	s_waterfall = { WATER_WATERFALL, 0, 0 };
	for (int i = 0; i < BIRD_COUNT; ++i)
		s_birds[i] = { waterBirds[i].animation, 0, 0 };
}

void advanceBackground(const Player& player, float dt, bool finalCheckpoint)
{
	s_background = backgroundFor(player, finalCheckpoint);
	if (s_background == Background::Waterfall)
		animAdvance(s_waterfall, waterAnims, waterAnimSteps);
	const auto& lead = waterBirds[0];
	if (lead.x + lead.vx * s_birdTime > -10140.0f)
		s_birdTime = 0.0f;
	const float x = player.x - WATER_PLAYER_ORIGIN_X;
	if (x > -10860.0f && x < -10150.0f && player.y < 800.0f)
	{
		s_birdTime += dt;
		for (auto& anim : s_birds)
			animAdvance(anim, waterAnims, waterAnimSteps);
	}
}

void drawParallax()
{
	if (!s_textures)
		return;
	for (const auto& layer : waterParallaxLayers)
		if (visible(layer.id))
			drawLayer(layer);
	drawBirds();
}

}
