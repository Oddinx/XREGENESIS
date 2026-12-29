#include "sigma1_stage.h"

#include <cmath>

#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "ladder.h"
#include "sigma1_art.h"
#include "sigma1_gimmicks.h"
#include "sigma1_internal.h"
#include "sigma1_progression.h"

namespace sigma1 {

void clearExtraSolids();

namespace {

using namespace gameview;

constexpr int ART_COUNT = sizeof(sigma1ArtRects) / sizeof(*sigma1ArtRects);
constexpr float BOSS_ROOM_X_THRESHOLD = 2700.0f;
constexpr float LOWER_BG_Y_THRESHOLD = -1000.0f;

C3D_Tex* s_textures;
Tex3DS_SubTexture s_art[ART_COUNT];
SpriteAnim s_starsAnim;
SpriteAnim s_bossRoomAnim;
bool s_showBossRoom;
bool s_showLowerBg;

float firstRepeat(float origin, float extent, float period)
{
	if (period <= 0.0f)
		return origin;
	const float first = origin - std::floor((origin + extent) / period) * period;
	return period == std::floor(period) ? std::floor(first + 0.5f) : first;
}

void drawLayer(const Sigma1ParallaxLayer& layer)
{
	const C2D_Image image = layer.rect >= 0
	                      ? artImage(layer.rect)
	                      : animImage(layer.anim == SIGMA1_BG_STARS ? s_starsAnim : s_bossRoomAnim);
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

	const float ambient = ambientGain() * (gameState.lightsEnabled ? DISPLAY_GAIN : 1.0f);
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
		const auto& rect = sigma1ArtRects[i];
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
	{
		clearExtraSolids();
		ladderBind(nullptr, 0);
	}
	s_textures = nullptr;
}

C2D_Image artImage(int rectIndex)
{
	return s_textures && rectIndex >= 0 && rectIndex < ART_COUNT
		? C2D_Image{ &s_textures[sigma1ArtRects[rectIndex].texture], &s_art[rectIndex] }
		: C2D_Image{};
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int rect = sigma1AnimSteps[sigma1Anims[anim.id].start + anim.frame].rect;
	return artImage(rect);
}

void updateBackgroundVisibility(const Player& player)
{
	const float originX = player.x - SIGMA1_PLAYER_ORIGIN_X;
	s_showBossRoom = originX > BOSS_ROOM_X_THRESHOLD;
	s_showLowerBg = player.y > LOWER_BG_Y_THRESHOLD;
}

void resetBackground(const Player& player)
{
	s_starsAnim = { SIGMA1_BG_STARS, 0, 0 };
	s_bossRoomAnim = { SIGMA1_BG_BOSS_ROOM, 0, 0 };
	updateBackgroundVisibility(player);
}

void advanceBackground(float)
{
	animAdvance(s_starsAnim, sigma1Anims, sigma1AnimSteps);
	if (s_showBossRoom)
		animAdvance(s_bossRoomAnim, sigma1Anims, sigma1AnimSteps);
}

void drawParallax()
{
	if (!s_textures)
		return;
	const bool maskSearchLight = gameState.lightsEnabled && s_showLowerBg &&
	                             gimmicks::searchLightsActive() && gameview::spotlight.subtex;
	bool lowerMaskActive = false;
	bool haveSearchLights = false;
	float spotCenterX = 0.0f, spotCenterY = 0.0f, spotRepeatX = 0.0f;

	for (size_t i = 0; i < sizeof(sigma1ParallaxLayers) / sizeof(*sigma1ParallaxLayers); ++i)
	{
		const auto& layer = sigma1ParallaxLayers[i];
		if (layer.group == 1 && !s_showLowerBg)
			continue;
		if (layer.group == 2 && !s_showBossRoom)
			continue;
		if (layer.group == 1 && maskSearchLight && !lowerMaskActive)
		{
			// Tag opaque texels of Background4..0 (light_mask 2048) in the depth buffer
			// so SearchLight's PointLight2D cones never bleed onto the starry sky (light_mask 1).
			C2D_Flush();
			C3D_AlphaTest(true, GPU_GREATER, 0);
			C3D_DepthMap(true, 0.0f, gimmicks::SEARCH_LIGHT_DEPTH);
			C3D_DepthTest(true, GPU_ALWAYS, GPU_WRITE_ALL);
			lowerMaskActive = true;
		}
		else if (layer.group != 1)
		{
			if (lowerMaskActive)
			{
				C2D_Flush();
				C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
				C3D_DepthMap(true, -1.0f, 0.0f);
				C3D_AlphaTest(false, GPU_ALWAYS, 0);
				lowerMaskActive = false;
			}
			if (haveSearchLights)
			{
				gimmicks::drawSearchLightsFront(spotCenterX, spotCenterY, spotRepeatX);
				haveSearchLights = false;
			}
		}

		drawLayer(layer);
		if (i == 2) // Background3 (SpotLights) owns SearchLight2/3 (z = -4) and SearchLight (z = -3).
		{
			spotCenterX = layer.offset[0] - layer.factor[0] * camPixelX;
			spotCenterY = layer.offset[1] - layer.factor[1] * camPixelY;
			spotRepeatX = layer.period[0];
			haveSearchLights = true;
			if (gimmicks::searchLightsActive())
			{
				if (lowerMaskActive)
				{
					C2D_Flush();
					C3D_AlphaTest(false, GPU_ALWAYS, 0);
				}
				gimmicks::drawSearchLightsBack(spotCenterX, spotCenterY, spotRepeatX, lowerMaskActive);
				if (lowerMaskActive)
				{
					C3D_AlphaTest(true, GPU_GREATER, 0);
					C3D_DepthTest(true, GPU_ALWAYS, GPU_WRITE_ALL);
				}
			}
		}
	}

	if (lowerMaskActive)
	{
		C2D_Flush();
		C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
		C3D_DepthMap(true, -1.0f, 0.0f);
		C3D_AlphaTest(false, GPU_ALWAYS, 0);
	}
	if (haveSearchLights)
		gimmicks::drawSearchLightsFront(spotCenterX, spotCenterY, spotRepeatX);
}

} // namespace sigma1
