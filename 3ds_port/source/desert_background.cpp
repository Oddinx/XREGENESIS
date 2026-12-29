#include "desert_stage.h"

#include <math.h>

#include "desert_art.h"
#include "desert_progression.h"
#include "enemy_common.h"
#include "game_state.h"
#include "game_view.h"
#include "stage_manager.h"

namespace desert {
namespace {

constexpr int BG_COUNT = sizeof(desertBackgroundRects) / sizeof(desertBackgroundRects[0]);
constexpr int ART_COUNT = sizeof(desertArtRects) / sizeof(desertArtRects[0]);
Tex3DS_SubTexture s_bgRects[BG_COUNT], s_artRects[ART_COUNT];
Tex3DS_SubTexture s_topRows[BG_COUNT], s_bottomRows[BG_COUNT];
C3D_Tex* s_artTexture;
C3D_Tex* s_bgTexture;

Tex3DS_SubTexture subtexture(const C3D_Tex& tex, int x, int y, int w, int h)
{
	return { (u16)w, (u16)h, (float)x / tex.width, 1.0f - (float)y / tex.height,
	         (float)(x + w) / tex.width, 1.0f - (float)(y + h) / tex.height };
}

void drawEdge(int index, const Tex3DS_SubTexture* edge, float x, float first, float last)
{
	const float top = fmaxf(0.0f, first);
	const float bottom = fminf(VIEW_HEIGHT, last);
	if (bottom > top)
		C2D_DrawImageAt({ s_bgTexture, &edge[index] }, VIEW_X + x, VIEW_Y + top, 0.0f,
		                nullptr, 1.0f, bottom - top);
}

void drawLayer(const DesertParallaxLayer& layer, float yOffset)
{
	const int index = layer.rect;
	const Tex3DS_SubTexture& rect = s_bgRects[index];
	const float origin = roundf(layer.x - layer.scrollX * gameview::camPixelX);
	const float y = roundf(layer.y + yOffset - layer.scrollY * gameview::camPixelY);
	const float bottom = y + rect.height;
	if (y - layer.topPadding >= VIEW_HEIGHT || bottom + layer.bottomPadding <= 0.0f)
		return;

	const float first = origin - floorf(origin / layer.repeatX + 1.0f) * layer.repeatX;
	for (float x = first; x < VIEW_WIDTH; x += layer.repeatX)
	{
		if (x + rect.width <= 0.0f)
			continue;
		drawEdge(index, s_topRows, x, y - layer.topPadding, y);
		if (bottom > 0.0f && y < VIEW_HEIGHT)
		{
			C2D_ImageTint tint;
			const bool litForeground = layer.foreground && gameState.lightsEnabled;
			if (litForeground)
			{
				const float sampleX = (fmaxf(0.0f, x) + fminf(VIEW_WIDTH, x + rect.width)) * 0.5f;
				const float sampleY = (fmaxf(0.0f, y) + fminf(VIEW_HEIGHT, bottom)) * 0.5f;
				const u8 gain = sunlightBrightness(gameview::camPixelX + sampleX, gameview::camPixelY + sampleY, 2048);
				C2D_PlainImageTint(&tint, C2D_Color32(gain, gain, gain, 255), 1.0f);
			}
			C2D_DrawImageAt({ s_bgTexture, &rect }, VIEW_X + x, VIEW_Y + y, 0.0f, litForeground ? &tint : nullptr);
		}
		drawEdge(index, s_bottomRows, x, bottom, bottom + layer.bottomPadding);
	}
}

} // namespace

bool load()
{
	C3D_Tex* const art = stageManagerBgTexture();
	C3D_Tex* const bg = stageManagerBgAnimTexture();
	if (!art || !bg)
		return false;
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const DesertArtRect& r = desertArtRects[i];
		s_artRects[i] = subtexture(*art, r.x, r.y, r.w, r.h);
	}
	for (int i = 0; i < BG_COUNT; ++i)
	{
		const DesertArtRect& r = desertBackgroundRects[i];
		s_bgRects[i] = subtexture(*bg, r.x, r.y, r.w, r.h);
		s_topRows[i] = subtexture(*bg, r.x, r.y, r.w, 1);
		s_bottomRows[i] = subtexture(*bg, r.x, r.y + r.h - 1, r.w, 1);
	}
	s_artTexture = art;
	s_bgTexture = bg;
	return true;
}

void exit()
{
	if (s_bgTexture)
		ladderBind(nullptr, 0);
	s_artTexture = s_bgTexture = nullptr;
}

C2D_Image animImage(const SpriteAnim& anim)
{
	const int index = desertAnimSteps[desertAnims[anim.id].start + anim.frame].rect;
	if (anim.id == DESERT_MONITOR)
		return s_bgTexture && index >= 0 ? C2D_Image{ s_bgTexture, &s_bgRects[index] } : C2D_Image{};
	return artImage(index);
}

C2D_Image artImage(int rect)
{
	return s_artTexture && rect >= 0 ? C2D_Image{ s_artTexture, &s_artRects[rect] } : C2D_Image{};
}

void drawDustParticles(DustLayer depth)
{
	const float strength = dustStrength();
	if (!s_artTexture || strength <= 0.0f)
		return;
	const DesertDustMaterial& layer = desertDustMaterials[static_cast<int>(depth)];
	const Tex3DS_SubTexture* rect = layer.rect >= 0 ? &s_artRects[layer.rect] : nullptr;
	const float width = rect ? rect->width * layer.scale : 2.0f;
	const float height = rect ? rect->height * layer.scale : 1.0f;
	const float camX = gameview::camPixelX * layer.scrollX;
	const float camY = gameview::camPixelY * layer.scrollY;
	constexpr int RAMP_LAST = sizeof(desertDustRamp) / sizeof(desertDustRamp[0]) - 1;
	// Bounded sway for Godot's turbulence. The main motion comes from the
	// exported material and the shared particle integrator.
	constexpr float SWAY[] = { 0.0f, 0.707f, 1.0f, 0.707f, 0.0f, -0.707f, -1.0f, -0.707f };
	if (rect)
		C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* v = vfxAt(i);
		if (!v || v->anim != static_cast<int>(layer.style))
			continue;
		const float age = fminf(1.0f, fmaxf(0.0f, 1.0f - v->life / v->lifeTotal));
		const float phase = 16.0f * age + i * 3.0f;
		const int step = (int)phase;
		const float a = SWAY[step & 7], b = SWAY[(step + 1) & 7];
		const float sway = (a + (b - a) * (phase - step)) * layer.turbulenceScale * 0.2f;
		const float x = floorf(v->x - camX - width * 0.5f);
		const float y = floorf(v->y - camY + sway - height * 0.5f);
		if (x + width <= 0.0f || x >= VIEW_WIDTH || y + height <= 0.0f || y >= VIEW_HEIGHT)
			continue;
		const DesertDustColor& rgb = desertDustRamp[(int)(age * RAMP_LAST + 0.5f)];
		const u8 alpha = (u8)(rgb.a * layer.opacity * strength + 0.5f);
		if (alpha == 0)
			continue;
		const u32 color = C2D_Color32(rgb.r, rgb.g, rgb.b, alpha);
		if (rect)
		{
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, color, 1.0f);
			C2D_DrawImageAt({ s_artTexture, rect }, VIEW_X + x, VIEW_Y + y, 0.0f, &tint, layer.scale, layer.scale);
		}
		else
			gameview::drawRect(VIEW_X + x, VIEW_Y + y, width, height, color);
	}
	if (rect)
		C2D_SetTintMode(C2D_TintSolid);
}

void drawParallax(const Player& player, bool foreground)
{
	constexpr float ROCKS_HIDE_BEGIN_X = 1570.0f;
	constexpr float ROCKS_HIDE_END_X = 4110.0f;
	constexpr float ROCKS_HIDE_FINAL_X = 7020.0f;
	constexpr float ROCKS_OFFSET_CHANGE_X = 3400.0f;
	constexpr float ROCKS_OFFSET_DELTA_Y = 50.0f;
	const float x = player.x - DESERT_PLAYER_ORIGIN_X;
	if (!s_bgTexture || (foreground && ((x > ROCKS_HIDE_BEGIN_X && x < ROCKS_HIDE_END_X) || x > ROCKS_HIDE_FINAL_X)))
		return;
	const float yOffset = foreground && x > ROCKS_OFFSET_CHANGE_X ? ROCKS_OFFSET_DELTA_Y : 0.0f;
	if (foreground && gameState.lightsEnabled)
		C2D_SetTintMode(C2D_TintMult);
	for (const DesertParallaxLayer& layer : desertParallaxLayers)
		if (layer.foreground == foreground)
			drawLayer(layer, yOffset);
	if (foreground && gameState.lightsEnabled)
		C2D_SetTintMode(C2D_TintSolid);
}

} // namespace desert
