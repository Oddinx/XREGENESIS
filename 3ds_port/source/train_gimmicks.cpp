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

C2D_Image image(int rect)
{
	if (!loaded() || rect < 0 || rect >= ART_COUNT)
		return {};
	return { &s_texture, &s_subtextures[rect] };
}

void drawCentered(int rect, float x, float y, float ox, float oy)
{
	const C2D_Image sprite = image(rect);
	if (!sprite.subtex)
		return;
	const float left = roundf(x + ox - sprite.subtex->width * 0.5f);
	const float top = roundf(y + oy - sprite.subtex->height * 0.5f);
	if (left < VIEW_RIGHT && left + sprite.subtex->width > VIEW_X && top < VIEW_BOTTOM && top + sprite.subtex->height > VIEW_Y)
		C2D_DrawImageAt(sprite, left, top, 0.0f);
}

void drawPlatformPart(int rect, const Platform& platform, Point offset, float ox, float oy)
{
	drawCentered(rect, platform.pos.x + offset.x, platform.pos.y + offset.y, ox, oy);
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

C2D_Image debrisImage(int rect)
{
	constexpr int LIT_DEBRIS_COUNT = sizeof(litDebrisRects) / sizeof(litDebrisRects[0]);
	if (gameState.lightsEnabled && rect >= 0 && rect < LIT_DEBRIS_COUNT && litDebrisRects[rect] >= 0)
		rect = litDebrisRects[rect];
	return image(rect);
}

// Cannister backgrounds (z=-1) sit behind X.
void drawBack(float ox, float oy)
{
	if (!loaded())
		return;
	const int rect = gameState.lightsEnabled ? CANNISTER_BG_LIT_RECT : CANNISTER_BG_RECT;
	for (int i = 0; i < CANNISTERS; ++i)
		if (!cannisters[i].gone)
			drawCentered(rect, cannisterSpawns[i].x, cannisterSpawns[i].y, ox, oy);
}

void draw(float ox, float oy)
{
	if (!loaded())
		return;
	const bool lit = gameState.lightsEnabled;
	const int frontRects[] = { lit ? PLATFORM_FRONT_LIT_RECT : PLATFORM_FRONT_RECT,
	                           lit ? PLATFORM_FRONT_LIT_HIT_RECT : PLATFORM_FRONT_HIT_RECT };
	const int backRects[] = { lit ? PLATFORM_BACK_LIT_RECT : PLATFORM_BACK_RECT,
	                          lit ? PLATFORM_BACK_LIT_HIT_RECT : PLATFORM_BACK_HIT_RECT };
	const int* const fans = lit ? fanLitFrames : fanFrames;
	const int* const leftLamps = lit ? leftLightLitFrames : lightFrames;
	const int* const rightLamps = lit ? rightLightLitFrames : lightFrames;
	for (int i = 0; i < PLATFORMS; ++i)
	{
		const Platform& p = platforms[i];
		if (p.gone)
			continue;
		drawPlatformPart(backRects[p.dying], p, platformBack, ox, oy);
		drawPlatformPart(fans[static_cast<int>(p.fanPhase) % 3], p, platformFan, ox, oy);
		drawPlatformPart(frontRects[p.dying], p, platformFront, ox, oy);
		const int phase = (tick / 5 + i) % 4;
		drawPlatformPart(leftLamps[LARGE_SEQUENCE[phase]], p, platformLeftLamp, ox, oy);
		drawPlatformPart(rightLamps[LARGE_SEQUENCE[(phase + 2) % 4]], p, platformRightLamp, ox, oy);
	}
	const int cannisterRects[] = { lit ? CANNISTER_LIT_RECT : CANNISTER_RECT,
	                                lit ? CANNISTER_LIT_HIT_RECT : CANNISTER_HIT_RECT };
	for (int i = 0; i < CANNISTERS; ++i)
	{
		const Cannister& c = cannisters[i];
		if (!c.gone && !c.hidden)
			drawCentered(cannisterRects[c.flash > 0], cannisterSpawns[i].x, cannisterSpawns[i].y, ox, oy);
	}
	const int smallRects[] = { lit ? BOX_LIT_RECT : BOX_RECT, lit ? BOX_LIT_HIT_RECT : BOX_HIT_RECT };
	const int largeFrame = LARGE_SEQUENCE[(tick / 7) % 4];
	const int largeRects[] = { (lit ? largeLitFrames : largeFrames)[largeFrame],
	                           (lit ? largeLitHitFrames : largeHitFrames)[largeFrame] };
	const int carRects[] = { lit ? CAR_LIT_RECT : CAR_RECT,
	                         lit ? CAR_LIT_HIT_RECT : CAR_HIT_RECT };
	for (int i = 0; i < BODIES; ++i)
	{
		const Body& b = bodies[i];
		if (b.gone)
			continue;
		const int kind = kindOf(i);
		const bool flashing = b.flash > 0;
		const int rect = kind == BOX ? smallRects[flashing] :
		                 kind == LARGE ? largeRects[flashing] : carRects[flashing || b.dying];
		const float dy = kind == LARGE ? 0.25f : 0.0f;
		drawCentered(rect, b.pos.x, b.pos.y + dy, ox, oy);
	}
}

void drawFront(float, float) {}

} } // namespace train::gimmicks
