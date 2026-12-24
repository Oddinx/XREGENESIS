#include "space_stage.h"

#include <algorithm>
#include <cmath>

#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "ladder.h"
#include "lighting.h"
#include "space_art.h"
#include "space_internal.h"

namespace space {
namespace {

constexpr int STAR_COUNT = sizeof(spaceStars) / sizeof(*spaceStars);
constexpr int PROP_COUNT = sizeof(spaceArtRects) / sizeof(*spaceArtRects);
constexpr float SKY_DISPLAY_GAIN = 0.78f;
constexpr float EARTH_BASE_DISPLAY_GAIN = 0.72f;
constexpr float EARTH_PULSE_DISPLAY_GAIN = 0.55f;
constexpr int EARTH_COLUMNS = (SPACE_EARTH_WIDTH + SPACE_EARTH_PATCH - 1) / SPACE_EARTH_PATCH;
constexpr int EARTH_ROWS = (SPACE_EARTH_HEIGHT + SPACE_EARTH_PATCH - 1) / SPACE_EARTH_PATCH;
static_assert(sizeof(spaceEarthLight) == (EARTH_COLUMNS + 1) * (EARTH_ROWS + 1),
              "Earth's lighting grid must cover the visible artwork");

C3D_Tex* s_textures;
Tex3DS_SubTexture s_sky, s_earth;
Tex3DS_SubTexture s_props[PROP_COUNT];
SpriteAnim s_stars[STAR_COUNT];
float s_earthEnergy;
bool s_earthBrightening;

Tex3DS_SubTexture subTexture(const C3D_Tex& texture, int x, int y, int w, int h)
{
	return { static_cast<u16>(w), static_cast<u16>(h), float(x) / texture.width,
	         1.0f - float(y) / texture.height, float(x + w) / texture.width,
	         1.0f - float(y + h) / texture.height };
}

float firstRepeat(float origin, int period)
{
	return std::round(origin - std::ceil(origin / period) * period);
}

void drawStars(const C2D_ImageTint* tint)
{
	for (int i = 0; i < STAR_COUNT; ++i)
	{
		const C2D_Image image = animImage(s_stars[i]);
		if (!image.subtex)
			continue;
		const float halfWidth = image.subtex->width * 0.5f;
		const float halfHeight = image.subtex->height * 0.5f;
		const float x = firstRepeat(SPACE_SKY_X + spaceStars[i].x + halfWidth, SPACE_SKY_WIDTH)
		              + SPACE_SKY_WIDTH - halfWidth;
		const float y = firstRepeat(SPACE_SKY_Y + spaceStars[i].y + halfHeight, SPACE_SKY_HEIGHT)
		              + SPACE_SKY_HEIGHT - halfHeight;
		if (x - halfWidth < VIEW_WIDTH && y - halfHeight < VIEW_HEIGHT)
			C2D_DrawImageAtRotated(image, VIEW_X + x, VIEW_Y + y, 0.0f, 0.0f, tint);
	}
}

u32 earthTint(int column, int row, float base, float pulse)
{
	const float strength = spaceEarthLight[row * (EARTH_COLUMNS + 1) + column] / 255.0f;
	const float value = base + strength * pulse;
	return scaledLightTint(value, value, value);
}

void drawEarth()
{
	C3D_Tex& texture = s_textures[SPACE_EARTH_TEXTURE];
	const float x = std::round(SPACE_EARTH_X), y = std::round(SPACE_EARTH_Y);
	if (!gameState.lightsEnabled)
	{
		C2D_DrawImageAt({ &texture, &s_earth }, VIEW_X + x, VIEW_Y + y, 0.0f);
		return;
	}
	// Keep headroom for the moving light so Earth's blue bands stay visible
	// as the pulse reaches its peak.
	const float base = (ambientGain() + SPACE_SKY_LIGHT) * EARTH_BASE_DISPLAY_GAIN;
	const float pulse = s_earthEnergy * EARTH_PULSE_DISPLAY_GAIN;
	for (int row = 0; row < EARTH_ROWS; ++row)
	{
		const int top = row * SPACE_EARTH_PATCH;
		const int h = std::min(SPACE_EARTH_PATCH, SPACE_EARTH_HEIGHT - top);
		for (int column = 0; column < EARTH_COLUMNS; ++column)
		{
			const int left = column * SPACE_EARTH_PATCH;
			const int w = std::min(SPACE_EARTH_PATCH, SPACE_EARTH_WIDTH - left);
			if (x + left + w <= 0 || x + left >= VIEW_WIDTH)
				continue;
			const auto patch = subTexture(texture, left, top, w, h);
			C2D_ImageTint tint;
			C2D_SetImageTint(&tint, C2D_TopLeft, earthTint(column, row, base, pulse), 1.0f);
			C2D_SetImageTint(&tint, C2D_TopRight, earthTint(column + 1, row, base, pulse), 1.0f);
			C2D_SetImageTint(&tint, C2D_BotLeft, earthTint(column, row + 1, base, pulse), 1.0f);
			C2D_SetImageTint(&tint, C2D_BotRight, earthTint(column + 1, row + 1, base, pulse), 1.0f);
			C2D_DrawImageAt({ &texture, &patch }, VIEW_X + x + left, VIEW_Y + y + top, 0.0f, &tint);
		}
	}
}

}

bool load(C3D_Tex* textures)
{
	if (!textures)
		return false;
	s_sky = subTexture(textures[SPACE_SKY_TEXTURE], 0, 0, SPACE_SKY_WIDTH, SPACE_SKY_HEIGHT);
	s_earth = subTexture(textures[SPACE_EARTH_TEXTURE], 0, 0, SPACE_EARTH_WIDTH, SPACE_EARTH_HEIGHT);
	for (int i = 0; i < PROP_COUNT; ++i)
	{
		const auto& rect = spaceArtRects[i];
		s_props[i] = subTexture(textures[SPACE_PROPS_TEXTURE], rect.x, rect.y, rect.w, rect.h);
	}
	s_textures = textures;
	return true;
}

void exit()
{
	if (s_textures)
		ladderBind(nullptr, 0);
	s_textures = nullptr;
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int rect = spaceAnimSteps[spaceAnims[anim.id].start + anim.frame].rect;
	return s_textures && rect >= 0 ? C2D_Image{ &s_textures[SPACE_PROPS_TEXTURE], &s_props[rect] }
	                              : C2D_Image{};
}

void resetBackground()
{
	s_earthEnergy = SPACE_EARTH_INITIAL;
	s_earthBrightening = true;
	for (int i = 0; i < STAR_COUNT; ++i)
		s_stars[i] = { spaceStars[i].anim, 0, spaceStars[i].elapsed };
}

void advanceBackground(float dt)
{
	if (s_earthBrightening && s_earthEnergy > SPACE_EARTH_HIGH)
		s_earthBrightening = false;
	else if (!s_earthBrightening && s_earthEnergy < SPACE_EARTH_LOW)
		s_earthBrightening = true;
	s_earthEnergy += dt * (s_earthBrightening ? SPACE_EARTH_SPEED : -SPACE_EARTH_SPEED);
	for (auto& star : s_stars)
		animAdvance(star, spaceAnims, spaceAnimSteps);
}

void drawParallax()
{
	if (!s_textures)
		return;
	const float firstX = firstRepeat(SPACE_SKY_X, SPACE_SKY_WIDTH);
	const float firstY = firstRepeat(SPACE_SKY_Y, SPACE_SKY_HEIGHT);
	const C2D_Image sky = { &s_textures[SPACE_SKY_TEXTURE], &s_sky };
	const bool lit = gameState.lightsEnabled;
	C2D_ImageTint skyTint, starTint;
	if (lit)
	{
		const float ambient = ambientGain() * SKY_DISPLAY_GAIN;
		const float skyGain = (ambientGain() + SPACE_SKY_LIGHT) * SKY_DISPLAY_GAIN;
		C2D_PlainImageTint(&skyTint, scaledLightTint(skyGain, skyGain, skyGain), 1.0f);
		C2D_PlainImageTint(&starTint, scaledLightTint(ambient, ambient, ambient), 1.0f);
		lighting::beginWaterScaledTint();
		C2D_SetTintMode(C2D_TintMult);
	}
	for (float y = firstY; y < VIEW_HEIGHT; y += SPACE_SKY_HEIGHT)
		for (float x = firstX; x < VIEW_WIDTH; x += SPACE_SKY_WIDTH)
			C2D_DrawImageAt(sky, VIEW_X + x, VIEW_Y + y, 0.0f, lit ? &skyTint : nullptr);
	drawStars(lit ? &starTint : nullptr);
	drawEarth();
	if (lit)
	{
		lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

}
