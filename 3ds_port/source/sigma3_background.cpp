#include "sigma3_stage.h"

#include <cmath>

#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "sigma3_art.h"
#include "sigma3_internal.h"
#include "sigma3_progression.h"

namespace sigma3 {

void clearExtraSolids();

namespace {

using namespace gameview;

constexpr int ART_COUNT = sizeof(sigma3ArtRects) / sizeof(*sigma3ArtRects);
constexpr int FLAG_COUNT = sizeof(sigma3Flags) / sizeof(*sigma3Flags);
constexpr float STORM_BG_X_THRESHOLD = 3135.0f;

C3D_Tex* s_textures;
Tex3DS_SubTexture s_art[ART_COUNT];
SpriteAnim s_starsAnim;
SpriteAnim s_flagAnims[FLAG_COUNT];
bool s_stormRegion;

float firstRepeat(float origin, float extent, float period)
{
	if (period <= 0.0f)
		return origin;
	const float first = origin - std::floor((origin + extent) / period) * period;
	return period == std::floor(period) ? std::floor(first + 0.5f) : first;
}

void drawLayer(const Sigma3ParallaxLayer& layer)
{
	const C2D_Image image = layer.rect >= 0 ? artImage(layer.rect) : animImage(s_starsAnim);
	if (!image.subtex)
		return;

	const float w = image.subtex->width;
	const float h = image.subtex->height;
	const float totalH = layer.regionHeight > 0 ? float(layer.regionHeight) : h;
	const float centerX = layer.offset[0] - layer.factor[0] * camPixelX;
	const float centerY = layer.offset[1] - layer.factor[1] * camPixelY;
	const float firstX = firstRepeat(centerX - w * 0.5f, w, layer.period[0]);
	const float firstY = firstRepeat(centerY - totalH * 0.5f, totalH, layer.period[1]);
	const float stepX = layer.period[0] > 0.0f ? layer.period[0] : VIEW_WIDTH + w;
	const float stepY = layer.period[1] > 0.0f ? layer.period[1] : VIEW_HEIGHT + totalH;

	const float ambient = gameState.lightsEnabled ? ambientGain() * sigmaLighting::DISPLAY_GAIN : 1.0f;
	const u8 tintR = static_cast<u8>(std::round(layer.rgb[0] * ambient));
	const u8 tintG = static_cast<u8>(std::round(layer.rgb[1] * ambient));
	const u8 tintB = static_cast<u8>(std::round(layer.rgb[2] * ambient));
	const bool tinted = tintR != 255 || tintG != 255 || tintB != 255;

	C2D_ImageTint tint;
	if (tinted)
	{
		C2D_SetTintMode(C2D_TintMult);
		C2D_PlainImageTint(&tint, C2D_Color32(tintR, tintG, tintB, 255), 1.0f);
	}

	const bool hasFill = totalH > h && layer.fillRgba[3] > 0;
	const u32 fillColor = hasFill
		? C2D_Color32(static_cast<u8>(std::round(layer.fillRgba[0] * tintR / 255.0f)),
		              static_cast<u8>(std::round(layer.fillRgba[1] * tintG / 255.0f)),
		              static_cast<u8>(std::round(layer.fillRgba[2] * tintB / 255.0f)),
		              layer.fillRgba[3])
		: 0;

	for (float y = firstY; y < VIEW_HEIGHT; y += stepY)
	{
		const float drawY = std::round(y);
		if (drawY + totalH > 0.0f)
		{
			for (float x = firstX; x < VIEW_WIDTH; x += stepX)
			{
				const float drawX = std::round(x);
				if (drawX + w > 0.0f && drawY + h > 0.0f && drawY < VIEW_HEIGHT)
					C2D_DrawImageAt(image, VIEW_X + drawX, VIEW_Y + drawY, 0.0f, tinted ? &tint : nullptr);
				if (layer.period[0] <= 0.0f)
					break;
			}
		}
		if (layer.period[1] <= 0.0f)
			break;
	}

	if (tinted)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}

	if (hasFill)
	{
		for (float y = firstY; y < VIEW_HEIGHT; y += stepY)
		{
			const float fillTop = std::round(y + h);
			const float fillHeight = totalH - h;
			if (fillTop < VIEW_HEIGHT && fillTop + fillHeight > 0.0f)
				drawRect(VIEW_X, VIEW_Y + fillTop, VIEW_WIDTH, fillHeight, fillColor);
			if (layer.period[1] <= 0.0f)
				break;
		}
	}
}

} // namespace

bool load(C3D_Tex* textures)
{
	if (!textures)
		return false;
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const auto& rect = sigma3ArtRects[i];
		const C3D_Tex& tex = textures[rect.texture];
		s_art[i] = {
			static_cast<u16>(rect.w), static_cast<u16>(rect.h),
			float(rect.x) / tex.width, 1.0f - float(rect.y) / tex.height,
			float(rect.x + rect.w) / tex.width, 1.0f - float(rect.y + rect.h) / tex.height
		};
	}
	s_textures = textures;
	return true;
}

void exit()
{
	if (s_textures)
		clearExtraSolids();
	s_textures = nullptr;
}

C2D_Image artImage(int rectIndex)
{
	return s_textures && rectIndex >= 0 && rectIndex < ART_COUNT
		? C2D_Image{ &s_textures[sigma3ArtRects[rectIndex].texture], &s_art[rectIndex] }
		: C2D_Image{};
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int rect = sigma3AnimSteps[sigma3Anims[anim.id].start + anim.frame].rect;
	return artImage(rect);
}

void updateBackgroundVisibility(const Player& player)
{
	const float originX = player.x - SIGMA3_PLAYER_ORIGIN_X;
	s_stormRegion = originX >= STORM_BG_X_THRESHOLD;
}

void resetBackground(const Player& player)
{
	s_starsAnim = { SIGMA3_BG_STARS, 0, 0 };
	for (int i = 0; i < FLAG_COUNT; ++i)
	{
		const auto& flag = sigma3Flags[i];
		s_flagAnims[i] = { flag.anim, flag.frame, flag.elapsed };
	}
	updateBackgroundVisibility(player);
}

void advanceBackground(float)
{
	animAdvance(s_starsAnim, sigma3Anims, sigma3AnimSteps);
}

void updateBridgeFlags()
{
	for (auto& anim : s_flagAnims)
		animAdvance(anim, sigma3FlagAnims, sigma3FlagSteps, SIGMA3_FLAG_FRAME_TICKS);
}

void drawBridgeFlags(int zIndex)
{
	const float ambient = gameState.lightsEnabled ? ambientGain() * sigmaLighting::DISPLAY_GAIN : 1.0f;
	const u8 shade = static_cast<u8>(std::round(ambient * 255.0f));
	C2D_ImageTint tint;
	bool tinted = false;
	for (int i = 0; i < FLAG_COUNT; ++i)
	{
		const auto& flag = sigma3Flags[i];
		if (flag.z != zIndex)
			continue;
		const auto& anim = s_flagAnims[i];
		const C2D_Image image = artImage(sigma3FlagSteps[sigma3FlagAnims[anim.id].start + anim.frame].rect);
		if (!image.subtex)
			continue;
		const float w = image.subtex->width, h = image.subtex->height;
		const float x = std::floor(flag.x + flag.offsetX - (flag.centered ? w * 0.5f : 0.0f) + 0.5f) - camPixelX;
		const float y = std::floor(flag.y + flag.offsetY - (flag.centered ? h * 0.5f : 0.0f) + 0.5f) - camPixelY;
		if (x + w <= 0 || x >= VIEW_WIDTH || y + h <= 0 || y >= VIEW_HEIGHT)
			continue;
		if (!tinted && shade != 255)
		{
			C2D_SetTintMode(C2D_TintMult);
			C2D_PlainImageTint(&tint, C2D_Color32(shade, shade, shade, 255), 1.0f);
			tinted = true;
		}
		C2D_DrawImageAt(image, VIEW_X + x + (flag.flipH ? w : 0.0f), VIEW_Y + y, 0.0f,
		                tinted ? &tint : nullptr, flag.flipH ? -1.0f : 1.0f);
	}
	if (tinted)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

int starsLightningFrame()
{
	return s_starsAnim.frame;
}

void drawParallax()
{
	if (!s_textures)
		return;
	const int activeGroup = s_stormRegion ? 1 : 0;
	for (const auto& layer : sigma3ParallaxLayers)
		if (layer.group == activeGroup)
			drawLayer(layer);
}

} // namespace sigma3
