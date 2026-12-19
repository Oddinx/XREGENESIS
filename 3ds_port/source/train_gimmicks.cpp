#include "train_gimmicks.h"

#include <math.h>

#include "game_state.h"
#include "game_view.h"
#include "props.h"
#include "tex_loader.h"
#include "train_gimmicks_internal.h"

namespace train { namespace gimmicks {
namespace {

constexpr int LARGE_SEQUENCE[4] = { 0, 1, 2, 1 };
constexpr int ART_COUNT = sizeof(artRects) / sizeof(*artRects);

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[ART_COUNT];

void drawCentered(int rect, float x, float y, float ox, float oy, const C2D_ImageTint* tint = nullptr)
{
	const C2D_Image sprite = image(rect);
	if (!sprite.subtex)
		return;
	const float left = roundf(x + ox - sprite.subtex->width * 0.5f);
	const float top = roundf(y + oy - sprite.subtex->height * 0.5f);
	if (left < VIEW_RIGHT && left + sprite.subtex->width > VIEW_X && top < VIEW_BOTTOM && top + sprite.subtex->height > VIEW_Y)
		C2D_DrawImageAt(sprite, left, top, 0.0f, tint);
}

void flashTint(C2D_ImageTint& tint)
{
	C2D_PlainImageTint(&tint, C2D_Color32(120, 140, 255, 255), 0.7f);
}

void whiteTint(C2D_ImageTint& tint, u8 level)
{
	C2D_PlainImageTint(&tint, C2D_Color32(level, level, level, 255), 1.0f);
}

void dimTint(C2D_ImageTint& tint)
{
	C2D_PlainImageTint(&tint, C2D_Color32(128, 128, 128, 255), 0.0f);
	for (int i = 0; i < 4; ++i)
	{
		tint.corners[i].color = C2D_Color32(128, 128, 128, 255);
		tint.corners[i].blend = 0.0f;
	}
}

} // namespace

bool loaded()
{
	return s_texture.data != nullptr;
}

bool load()
{
	if (!texLoad("romfs:/train_gimmicks.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (int i = 0; i < ART_COUNT; ++i)
	{
		const ArtRect& r = artRects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
	}
	return true;
}

void exit()
{
	if (!loaded())
		return;
	worldBindStageSolids(nullptr, 0);
	C3D_TexDelete(&s_texture);
	s_texture = {};
}

C2D_Image image(int rect)
{
	if (!loaded() || rect < 0 || rect >= ART_COUNT)
		return {};
	return { &s_texture, &s_subtextures[rect] };
}

// Cannister backgrounds (z=-1) and platform back bins (z=1) sit behind X.
void drawBack(float ox, float oy)
{
	if (!loaded())
		return;
	for (int i = 0; i < CANNISTERS; ++i)
		if (!cannisters[i].gone)
			drawCentered(CANNISTER_BG_RECT, cannisterSpawns[i].x, cannisterSpawns[i].y, ox, oy);
}

void draw(float ox, float oy)
{
	if (!loaded())
		return;
	C2D_ImageTint flash, dim;
	flashTint(flash);
	dimTint(dim);
	for (int i = 0; i < PLATFORMS; ++i)
	{
		const Platform& p = platforms[i];
		if (p.gone)
			continue;
		C2D_ImageTint front, back;
		whiteTint(front, 255);
		whiteTint(back, 128);
		if (p.dying)
		{
			C2D_PlainImageTint(&front, C2D_Color32(255, 255, 255, 255), 1.0f);
			C2D_PlainImageTint(&back, C2D_Color32(255, 255, 255, 255), 0.6f);
		}
		drawCentered(PLATFORM_BACK_RECT, p.pos.x + 1, p.pos.y - 18, ox, oy, p.dying ? &back : &dim);
		drawCentered(fanFrames[(int)p.fanPhase % 3], p.pos.x, p.pos.y + 32, ox, oy);
		drawCentered(PLATFORM_FRONT_RECT, p.pos.x + 1, p.pos.y + 9, ox, oy, p.dying ? &front : nullptr);
		static const int SEQUENCE[4] = { 0, 1, 2, 1 };
		drawCentered(lightFrames[SEQUENCE[(tick / 5 + i) % 4]], p.pos.x - 30, p.pos.y + 5, ox, oy);
		drawCentered(lightFrames[SEQUENCE[(tick / 5 + i + 2) % 4]], p.pos.x + 30, p.pos.y + 4, ox, oy);
	}
	for (int i = 0; i < CANNISTERS; ++i)
	{
		const Cannister& c = cannisters[i];
		if (!c.gone && !c.hidden)
			drawCentered(CANNISTER_RECT, cannisterSpawns[i].x, cannisterSpawns[i].y, ox, oy, c.flash ? &flash : nullptr);
	}
	const bool lit = gameState.lightsEnabled;
	const int smallRects[] = { lit ? BOX_LIT_RECT : BOX_RECT, lit ? BOX_LIT_HIT_RECT : BOX_HIT_RECT };
	const int largeFrame = LARGE_SEQUENCE[(tick / 7) % 4];
	const int largeRects[] = { (lit ? largeLitFrames : largeFrames)[largeFrame],
	                           (lit ? largeLitHitFrames : largeHitFrames)[largeFrame] };
	for (int i = 0; i < BODIES; ++i)
	{
		const Body& b = bodies[i];
		if (b.gone)
			continue;
		const int kind = kindOf(i);
		const bool flashing = b.flash > 0;
		const int rect = kind == BOX ? smallRects[flashing] : kind == LARGE ? largeRects[flashing] : CAR_RECT;
		const float dy = kind == LARGE ? 0.25f : 0.0f;
		drawCentered(rect, b.pos.x, b.pos.y + dy, ox, oy, kind == CAR && (flashing || b.dying) ? &flash : nullptr);
	}
}

void drawFront(float, float) {}

} } // namespace train::gimmicks
