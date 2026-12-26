#include "sigma4_stage.h"

#include <algorithm>
#include <cmath>

#include "enemy_common.h"
#include "game_view.h"
#include "lighting.h"
#include "sigma4_art.h"
#include "sigma4_internal.h"
#include "sigma4_weather.h"

namespace sigma4 {
namespace {

using namespace gameview;

constexpr int PARALLAX_COUNT = sizeof(sigma4Parallax) / sizeof(*sigma4Parallax);
constexpr int BG_COUNT = sizeof(sigma4BgRects) / sizeof(*sigma4BgRects);
constexpr int PROP_COUNT = sizeof(sigma4PropRects) / sizeof(*sigma4PropRects);
constexpr int BG_LIGHT_PATCH = 64;
constexpr int WALL_LIGHT_PATCH = 16;
C3D_Tex* s_textures;
Tex3DS_SubTexture s_bg[BG_COUNT], s_props[PROP_COUNT];
SpriteAnim s_animations[PARALLAX_COUNT];
float s_weatherTime;

template <size_t N>
void setRects(Tex3DS_SubTexture (&output)[N], const Sigma4Rect (&rects)[N], const C3D_Tex& tex)
{
	for (size_t i = 0; i < N; ++i)
	{
		const auto& r = rects[i];
		output[i] = { static_cast<u16>(r.w), static_cast<u16>(r.h),
		              float(r.x) / tex.width, 1.0f - float(r.y) / tex.height,
		              float(r.x + r.w) / tex.width, 1.0f - float(r.y + r.h) / tex.height };
	}
}

float firstRepeat(float origin, float extent, float period)
{
	return period > 0.0f ? origin - std::floor((origin + extent) / period) * period : origin;
}

u32 parallaxTint(const Sigma4Parallax& sprite, float left, float top, bool lit)
{
	const auto beam = lit && sprite.mask
	                ? lighting::waterBeamColor(left + camPixelX, top + camPixelY, sprite.mask)
	                : lighting::BeamColor{};
	const float gain = ambientGain();
	if (!lit)
		return C2D_Color32(sprite.rgba[0], sprite.rgba[1], sprite.rgba[2], sprite.rgba[3]);
	const u32 rgb = scaledTint((gain + beam.rgb[0]) * sprite.rgba[0] / 255.0f,
	                            (gain + beam.rgb[1]) * sprite.rgba[1] / 255.0f,
	                            (gain + beam.rgb[2]) * sprite.rgba[2] / 255.0f);
	return (rgb & 0xffffffu) | (u32(sprite.rgba[3]) << 24);
}

void drawParallaxPieces(const Sigma4Parallax& sprite, const Tex3DS_SubTexture& uv, float x, float y, bool lit)
{
	// The wall strips receive the small lamps and the moving sword and shot lights.
	const int patch = sprite.mask == 4 ? WALL_LIGHT_PATCH : BG_LIGHT_PATCH;
	const int dx = lit && sprite.mask ? patch : uv.width;
	const int dy = lit && sprite.mask ? patch : uv.height;
	const float du = (uv.right - uv.left) / uv.width, dv = (uv.top - uv.bottom) / uv.height;
	for (int top = 0; top < uv.height; top += dy)
	{
		const int bottom = std::min(top + dy, int(uv.height));
		if (y + bottom <= 0.0f || y + top >= VIEW_HEIGHT)
			continue;
		for (int left = 0; left < uv.width; left += dx)
		{
			const int right = std::min(left + dx, int(uv.width));
			if (x + right <= 0.0f || x + left >= VIEW_WIDTH)
				continue;
			const Tex3DS_SubTexture part = {
				static_cast<u16>(right - left), static_cast<u16>(bottom - top),
				uv.left + left * du, uv.top - top * dv, uv.left + right * du, uv.top - bottom * dv,
			};
			C2D_ImageTint tint;
			if (lit && sprite.mask)
			{
				C2D_SetImageTint(&tint, C2D_TopLeft, parallaxTint(sprite, x + left, y + top, true), 1.0f);
				C2D_SetImageTint(&tint, C2D_TopRight, parallaxTint(sprite, x + right, y + top, true), 1.0f);
				C2D_SetImageTint(&tint, C2D_BotLeft, parallaxTint(sprite, x + left, y + bottom, true), 1.0f);
				C2D_SetImageTint(&tint, C2D_BotRight, parallaxTint(sprite, x + right, y + bottom, true), 1.0f);
			}
			else
				C2D_PlainImageTint(&tint, parallaxTint(sprite, x, y, lit), 1.0f);
			C2D_DrawImageAt({ &s_textures[0], &part }, VIEW_X + x + left, VIEW_Y + y + top, 0.0f, &tint);
		}
	}
}

void drawParallaxRange(int lowZ, int highZ)
{
	const bool lit = gameState.lightsEnabled;
	if (lit)
		lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < PARALLAX_COUNT; ++i)
	{
		const auto& sprite = sigma4Parallax[i];
		if (sprite.z < lowZ || sprite.z > highZ)
			continue;
		const auto& anim = s_animations[i];
		const int rect = sprite.anim < 0 ? sprite.rect : sigma4BgSteps[sigma4BgClips[anim.id].start + anim.frame].rect;
		const auto& uv = s_bg[rect];
		const float x = sprite.offset[0] - sprite.factor[0] * camPixelX - uv.width * 0.5f;
		const float y = sprite.offset[1] - sprite.factor[1] * camPixelY - uv.height * 0.5f;
		const float stepX = sprite.period[0] > 0 ? sprite.period[0] : VIEW_WIDTH + uv.width;
		const float stepY = sprite.period[1] > 0 ? sprite.period[1] : VIEW_HEIGHT + uv.height;
		for (float py = firstRepeat(y, uv.height, sprite.period[1]); py < VIEW_HEIGHT; py += stepY)
		{
			for (float px = firstRepeat(x, uv.width, sprite.period[0]); px < VIEW_WIDTH; px += stepX)
			{
				drawParallaxPieces(sprite, uv, std::round(px), std::round(py), lit);
				if (sprite.period[0] <= 0)
					break;
			}
			if (sprite.period[1] <= 0)
				break;
		}
	}
	if (lit)
		lighting::endWaterScaledTint();
	else
		C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
}

float particleRandom(unsigned seed)
{
	seed = (seed ^ (seed >> 16)) * 0x45d9f3bu;
	seed = (seed ^ (seed >> 16)) * 0x45d9f3bu;
	return ((seed ^ (seed >> 16)) & 0xffffu) / 65535.0f;
}

void drawWeather(const Sigma4Weather& weather, bool glass)
{
	const float ox = VIEW_X - camPixelX, oy = VIEW_Y - camPixelY;
	const float cycles = s_weatherTime * weather.speedScale / weather.lifetime;
	for (int i = 0; i < weather.amount; ++i)
	{
		const float cycle = cycles + float(i) / weather.amount;
		const unsigned age = static_cast<unsigned>(cycle);
		const float progress = cycle - age, t = progress * weather.lifetime;
		const unsigned seed = (age * weather.amount + i) * 7u;
		const float speed = weather.speedMin + particleRandom(seed + 3) * (weather.speedMax - weather.speedMin);
		const float vx = speed * weather.dx + t * weather.gx, vy = speed * weather.dy + t * weather.gy;
		const float x = std::round(ox + weather.x + (2.0f * particleRandom(seed + 1) - 1.0f) * weather.rx
		                           + t * (speed * weather.dx + 0.5f * t * weather.gx));
		const float y = std::round(oy + weather.y + (2.0f * particleRandom(seed + 2) - 1.0f) * weather.ry
		                           + t * (speed * weather.dy + 0.5f * t * weather.gy));
		if (x < VIEW_X || x >= VIEW_RIGHT || y < VIEW_Y || y >= VIEW_BOTTOM)
			continue;
		const float size = weather.scaleMin + (1.0f - weather.scaleMin) * particleRandom(seed + 4);
		const float opacity = weather.alpha * (1.0f - progress);
		if (glass)
			drawRect(x, y, 1.0f, 1.0f, C2D_Color32(235, 255, 249, static_cast<u8>(255.0f * opacity)));
		else
		{
			// Approximate the textured streak at one pixel wide using the exported particle velocity.
			const float tail = 0.05f * size;
			const u8 alpha = static_cast<u8>(255.0f * opacity * (0.086f + 0.572f * particleRandom(seed + 5)));
			C2D_DrawLine(x - vx * tail, y - vy * tail, C2D_Color32(255, 255, 255, 0),
			             x, y, C2D_Color32(255, 255, 255, alpha), 1.0f, 0.0f);
		}
	}
}

} // namespace

bool load(C3D_Tex* textures)
{
	if (!textures)
		return false;
	s_textures = textures;
	setRects(s_bg, sigma4BgRects, textures[0]);
	setRects(s_props, sigma4PropRects, textures[1]);
	return true;
}

void exit()
{
	s_textures = nullptr;
}

void resetBackground()
{
	for (int i = 0; i < PARALLAX_COUNT; ++i)
	{
		const auto& sprite = sigma4Parallax[i];
		s_animations[i] = { sprite.anim, sprite.frame, sprite.ticks };
	}
	s_weatherTime = sigma4Rain.lifetime;
}

void updateBackground(float dt)
{
	for (auto& anim : s_animations)
		if (anim.id >= 0)
			animAdvance(anim, sigma4BgClips, sigma4BgSteps);
	s_weatherTime += dt;
}

void drawParallax()
{
	if (!s_textures)
		return;
	drawParallaxRange(-7, -5);
	const auto& box = sigma4ShaftCover;
	drawRect(VIEW_X - camPixelX + box[0], VIEW_Y - camPixelY + box[1], box[2] - box[0], box[3] - box[1], COLOUR_BLACK);
	drawParallaxRange(-3, -2);
	if (!finalArena())
		drawRain();
	drawParallaxRange(-1, -1);
}

void drawRain() { drawWeather(sigma4Rain, false); }
void drawRainOnGlass()
{
	if (!finalArena())
		drawWeather(sigma4GlassRain, true);
}

C2D_Image propImage(const SpriteAnim& anim)
{
	const int rect = sigma4PropSteps[sigma4PropClips[anim.id].start + anim.frame].rect;
	return s_textures && rect >= 0 ? C2D_Image{ &s_textures[1], &s_props[rect] } : C2D_Image{};
}

void drawProp(const SpriteAnim& anim, float x, float y, const C2D_ImageTint* tint, float angle)
{
	const C2D_Image image = propImage(anim);
	if (!image.subtex)
		return;
	const float halfW = image.subtex->width * 0.5f, halfH = image.subtex->height * 0.5f;
	if (x + halfW <= VIEW_X || x - halfW >= VIEW_RIGHT || y + halfH <= VIEW_Y || y - halfH >= VIEW_BOTTOM)
		return;
	if (angle == 0.0f)
		C2D_DrawImageAt(image, std::round(x - halfW), std::round(y - halfH), 0.0f, tint);
	else
		C2D_DrawImageAtRotated(image, std::round(x), std::round(y), 0.0f, angle, tint);
}

} // namespace sigma4
