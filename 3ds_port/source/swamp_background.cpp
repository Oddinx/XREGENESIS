#include "swamp_stage.h"

#include <math.h>

#include "game_state.h"
#include "game_view.h"
#include "lighting_data.h"
#include "stage_manager.h"
#include "swamp_art.h"

namespace swamp {
namespace {

C2D_Image s_strips[sizeof(swampParallaxStrips) / sizeof(swampParallaxStrips[0])];
Tex3DS_SubTexture s_stripRects[sizeof(s_strips) / sizeof(s_strips[0])];
C2D_Image s_sprites[sizeof(swampArtRects) / sizeof(swampArtRects[0])];
Tex3DS_SubTexture s_spriteRects[sizeof(s_sprites) / sizeof(s_sprites[0])];

Tex3DS_SubTexture rectOf(const C3D_Tex& texture, int x, int y, int w, int h)
{
	return { (u16)w, (u16)h, (float)x / texture.width, 1.0f - (float)y / texture.height,
	         (float)(x + w) / texture.width, 1.0f - (float)(y + h) / texture.height };
}

float firstRepeat(float origin, float size, float repeat)
{
	if (repeat <= 0.0f)
		return origin;
	return origin - (ceilf((origin + size) / repeat) - 1.0f) * repeat;
}

void drawStrip(int index, float x, float y, float bottomPadding, const C2D_ImageTint& tint)
{
	const SwampParallaxStrip& strip = swampParallaxStrips[index];
	const float dx = x + strip.dx;
	const float dy = y + strip.dy;
	if (dx >= VIEW_WIDTH || dx + strip.w <= 0.0f || dy >= VIEW_HEIGHT)
		return;

	const C2D_Image image = s_strips[index];
	const float bottom = dy + strip.h;
	if (bottom > 0.0f)
		C2D_DrawImageAt(image, VIEW_X + dx, VIEW_Y + dy, 0.0f, &tint);

	const float paddingTop = fmaxf(bottom, 0.0f);
	const float paddingEnd = fminf(bottom + bottomPadding, VIEW_HEIGHT);
	if (paddingEnd > paddingTop)
	{
		// Clamp the sky region to the last row of its own strip, inside the atlas.
		const Tex3DS_SubTexture edge = rectOf(*image.tex, strip.x, strip.y + strip.h - 1, strip.w, 1);
		C2D_DrawImageAt({ image.tex, &edge }, VIEW_X + dx, VIEW_Y + paddingTop,
		                0.0f, &tint, 1.0f, paddingEnd - paddingTop);
	}
}

void drawLayer(const SwampParallaxLayer& layer, bool foreground, u8 ambient)
{
	// Godot's foreground Parallax2D nodes have follow_viewport disabled.
	const float follow = foreground ? 1.0f : 0.0f;
	const float originX = layer.x - (layer.scrollX + follow) * gameview::camPixelX;
	const float originY = layer.y - (layer.scrollY + follow) * gameview::camPixelY;
	const float firstX = firstRepeat(originX, layer.width, layer.repeatX);
	const float height = layer.height + layer.bottomPadding;
	const float firstY = firstRepeat(originY, height, layer.repeatY);
	const float stepX = layer.repeatX > 0.0f ? layer.repeatX : VIEW_WIDTH + layer.width;
	const float stepY = layer.repeatY > 0.0f ? layer.repeatY : VIEW_HEIGHT + height;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(layer.r * ambient / 255, layer.g * ambient / 255,
	                                    layer.b * ambient / 255, 255), 1.0f);
	for (float y = firstY; y < VIEW_HEIGHT && y + height > 0.0f; y += stepY)
	{
		for (float x = firstX; x < VIEW_WIDTH && x + layer.width > 0.0f; x += stepX)
		{
			for (int i = layer.first; i < layer.first + layer.count; ++i)
			{
				const SwampParallaxStrip& strip = swampParallaxStrips[i];
				const float padding = strip.dy + strip.h == layer.height ? layer.bottomPadding : 0.0f;
				drawStrip(i, roundf(x), roundf(y), padding, tint);
			}
		}
	}
}

} // namespace

void setupDraw()
{
	C3D_Tex* const atlases[] = { stageManagerBgTexture(), stageManagerBgAnimTexture() };
	for (unsigned i = 0; i < sizeof(s_strips) / sizeof(s_strips[0]); ++i)
	{
		const SwampParallaxStrip& strip = swampParallaxStrips[i];
		C3D_Tex* texture = atlases[strip.atlas];
		s_stripRects[i] = rectOf(*texture, strip.x, strip.y, strip.w, strip.h);
		s_strips[i] = { texture, &s_stripRects[i] };
	}
	for (unsigned i = 0; i < sizeof(s_sprites) / sizeof(s_sprites[0]); ++i)
	{
		const SwampArtRect& sprite = swampArtRects[i];
		s_spriteRects[i] = rectOf(*atlases[0], sprite.x, sprite.y, sprite.w, sprite.h);
		s_sprites[i] = { atlases[0], &s_spriteRects[i] };
	}
}

u8 ambientBrightness()
{
	constexpr u8 brightness = static_cast<u8>(255.0f * (1.0f - lightdata::SWAMP_AMBIENT.energy) + 0.5f);
	return gameState.lightsEnabled ? brightness : 255;
}

void drawParallax(bool foreground)
{
	const u8 ambient = ambientBrightness();
	C2D_SetTintMode(C2D_TintMult);
	for (const SwampParallaxLayer& layer : swampParallaxLayers)
		if ((layer.z > 0) == foreground)
			drawLayer(layer, foreground, ambient);
	C2D_SetTintMode(C2D_TintSolid);
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int rect = swampAnimSteps[swampAnims[anim.id].start + anim.frame].rect;
	return rect >= 0 ? s_sprites[rect] : C2D_Image{};
}

} // namespace swamp
