#include "water_stage.h"

#include <algorithm>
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
u32 s_plantTicks;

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
	if (period <= 0.0f)
		return origin;
	const float first = origin - std::floor((origin + extent) / period) * period;
	// Snap the anchor once for integer periods. Rounding each copy can put
	// opposite sides of a half-pixel seam on different pixel boundaries.
	return period == std::floor(period) ? std::floor(first + 0.5f) : first;
}

void drawWaterfallFill(float x, float y, float ambient)
{
	const auto& box = WATER_FALL_FILL;
	const auto& rgba = WATER_FALL_FILL_RGBA;
	const float top = std::round(y + box[1]);
	if (top < VIEW_HEIGHT && y + box[3] > 0)
		drawRect(VIEW_X + std::round(x + box[0]), VIEW_Y + top, box[2] - box[0], box[3] - box[1],
		         C2D_Color32(std::round(rgba[0] * ambient), std::round(rgba[1] * ambient),
		                     std::round(rgba[2] * ambient), rgba[3]));
}

void drawCaveImage(C2D_Image image, float screenX, float screenY)
{
	const Tex3DS_SubTexture& original = *image.subtex;
	const float left = std::max(0.0f, -screenX);
	const float right = std::min(float(original.width), VIEW_WIDTH - screenX);
	const float top = std::max(0.0f, -screenY);
	const float bottom = std::min(float(original.height), VIEW_HEIGHT - screenY);
	if (left >= right || top >= bottom)
		return;
	const float worldX = camPixelX + screenX, worldY = camPixelY + screenY;
	const auto& bounds = darknessBounds();
	const auto cut = [&](float x) { return std::max(left, std::min(x - worldX, right)); };
	const float cuts[] = { left, cut(bounds.left), cut(bounds.right), right };
	const float texelX = (original.right - original.left) / original.width;
	const float texelY = (original.top - original.bottom) / original.height;
	for (int column = 0; column < 3; ++column)
	{
		const float x = cuts[column], width = cuts[column + 1] - x;
		if (width <= 0.0f)
			continue;
		const float sampleX = worldX + x + width * 0.5f;
		for (float y = top; y < bottom;)
		{
			const float end = column == 1 ? std::min(y + 16.0f, bottom) : bottom;
			const float bottomY = std::nextafter(worldY + end, worldY + y);
			const u8 a = caveBackgroundShade(sampleX, worldY + y);
			const u8 b = caveBackgroundShade(sampleX, bottomY);
			const Tex3DS_SubTexture slice = { static_cast<u16>(width), static_cast<u16>(end - y),
				original.left + x * texelX, original.top - y * texelY,
				original.left + (x + width) * texelX, original.top - end * texelY };
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32(a, a, a, 255), 1.0f);
			C2D_SetImageTint(&tint, C2D_BotLeft, C2D_Color32(b, b, b, 255), 1.0f);
			C2D_SetImageTint(&tint, C2D_BotRight, C2D_Color32(b, b, b, 255), 1.0f);
			C2D_DrawImageAt({ image.tex, &slice }, VIEW_X + screenX + x, VIEW_Y + screenY + y, 0, &tint);
			y = end;
		}
	}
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
	const bool cavern = layer.id == 6;
	const float ambient = ambientLight();
	const bool tinted = cavern || ambient < 1.0f;
	C2D_ImageTint tint;
	if (tinted)
	{
		C2D_SetTintMode(C2D_TintMult);
		const u8 shade = std::round(255 * ambient);
		C2D_PlainImageTint(&tint, C2D_Color32(shade, shade, shade, 255), 1.0f);
	}
	for (float y = firstY; y < VIEW_HEIGHT; y += stepY)
	{
		for (float x = firstX; x < VIEW_WIDTH; x += stepX)
		{
			if (x + w > 0 && y + h > 0)
			{
				if (cavern)
					drawCaveImage(image, std::round(x), std::round(y));
				else
					C2D_DrawImageAt(image, VIEW_X + std::round(x), VIEW_Y + std::round(y), 0, tinted ? &tint : nullptr);
			}
			if (layer.animation == WATER_WATERFALL && x + w > 0)
				drawWaterfallFill(x + w * 0.5f, y + h * 0.5f, ambient);
			if (layer.period[0] <= 0)
				break;
		}
		if (layer.period[1] <= 0)
			break;
	}
	if (tinted)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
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

C3D_Tex* playerTexture()
{
	return s_textures ? &s_textures[WATER_PLAYER_TEXTURE] : nullptr;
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
	s_plantTicks = 0;
	s_waterfall = { WATER_WATERFALL, 0, 0 };
	for (int i = 0; i < BIRD_COUNT; ++i)
		s_birds[i] = { waterBirds[i].animation, 0, 0 };
}

void advanceBackground(const Player& player, float dt, bool finalCheckpoint)
{
	s_background = backgroundFor(player, finalCheckpoint);
	++s_plantTicks;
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

void drawPlants(bool front)
{
	if (!s_textures)
		return;
	const float ambient = ambientLight();
	C2D_SetTintMode(C2D_TintMult);
	for (const auto& plant : waterPlants)
	{
		if (plant.front != front || !enemyNearView(plant.x, plant.y, 40.0f))
			continue;
		SpriteAnim anim = { plant.animation, 0, 0 };
		animAdvance(anim, waterAnims, waterAnimSteps, (s_plantTicks + plant.phase) % plant.period);
		const auto& step = waterAnimSteps[waterAnims[anim.id].start + anim.frame];
		const C2D_Image image = animImage(anim);
		if (!image.subtex)
			continue;
		const float facing = plant.flip ? -1.0f : 1.0f;
		const float left = plant.x + VIEW_X - camPixelX + (step.ox * facing - image.subtex->width) * 0.5f;
		const float top = plant.y + VIEW_Y - camPixelY + (step.oy - image.subtex->height) * 0.5f;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(std::round(ambient * plant.rgb[0]),
		                 std::round(ambient * plant.rgb[1]), std::round(ambient * plant.rgb[2]), 255), 1.0f);
		C2D_DrawImageAt(image, std::round(left), std::round(top), 0.0f, &tint, facing);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

}
