#include "sigma2_stage.h"

#include <cmath>

#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "sigma2_art.h"
#include "sigma2_internal.h"

namespace sigma2 {

void clearExtraSolids();

namespace {

using namespace gameview;

constexpr int ART_COUNT = sizeof(sigma2ArtRects) / sizeof(*sigma2ArtRects);

C3D_Tex* s_textures;
Tex3DS_SubTexture s_art[ART_COUNT];
SpriteAnim s_bgAnim;

float firstRepeat(float origin, float extent, float period)
{
	if (period <= 0.0f)
		return origin;
	const float first = origin - std::floor((origin + extent) / period) * period;
	return period == std::floor(period) ? std::floor(first + 0.5f) : first;
}

void drawLayer(const Sigma2ParallaxLayer& layer)
{
	const C2D_Image image = layer.rect >= 0 ? artImage(layer.rect) : animImage(s_bgAnim);
	if (!image.subtex)
		return;

	const float w = image.subtex->width;
	const float h = image.subtex->height;
	const float centerX = layer.offset[0] - layer.factor[0] * camPixelX;
	const float centerY = layer.offset[1] - layer.factor[1] * camPixelY;
	const float firstX = firstRepeat(centerX - w * 0.5f, w, layer.period[0]);
	const float firstY = firstRepeat(centerY - h * 0.5f, h, layer.period[1]);
	const float stepX = layer.period[0] > 0.0f ? layer.period[0] : VIEW_WIDTH + w;
	const float stepY = layer.period[1] > 0.0f ? layer.period[1] : VIEW_HEIGHT + h;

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

	for (float y = firstY; y < VIEW_HEIGHT; y += stepY)
	{
		const float drawY = std::round(y);
		if (drawY + h > 0.0f)
		{
			for (float x = firstX; x < VIEW_WIDTH; x += stepX)
			{
				const float drawX = std::round(x);
				if (drawX + w > 0.0f)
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
}

} // namespace

bool load(C3D_Tex* textures)
{
	if (!textures)
		return false;
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const auto& rect = sigma2ArtRects[i];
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
		? C2D_Image{ &s_textures[sigma2ArtRects[rectIndex].texture], &s_art[rectIndex] }
		: C2D_Image{};
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int rect = sigma2AnimSteps[sigma2Anims[anim.id].start + anim.frame].rect;
	return artImage(rect);
}

void resetBackground()
{
	s_bgAnim = { SIGMA2_BG_MAIN, 0, 0 };
}

void advanceBackground(float)
{
	animAdvance(s_bgAnim, sigma2Anims, sigma2AnimSteps);
}

void drawParallax()
{
	if (!s_textures)
		return;
	for (const auto& layer : sigma2ParallaxLayers)
		drawLayer(layer);
}

} // namespace sigma2
