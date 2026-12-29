#include "zero_fx.h"

#include <cassert>
#include <cmath>

#include "enemy_common.h"
#include "tex_loader.h"
#include "vfx.h"

namespace zeroFx {
namespace {

struct FxRect { int x, y, w, h; };
struct FxStep { int rect, ticks, x2, y2; };
struct FxClip { int start, count, loop; };
#include "zero_fx_data.h"

constexpr int TICKS_PER_SECOND = 60000;
C3D_Tex s_tex;
Tex3DS_SubTexture s_rects[sizeof(zeroFxRects) / sizeof(*zeroFxRects)];
C2D_Image s_hudSlices[sizeof(zeroHudSlices) / sizeof(*zeroHudSlices)];

C2D_Image image(int rect) { return { &s_tex, &s_rects[rect] }; }

constexpr bool validSize(int size)
{
	return size > 0 && size <= 1024 && (size & (size - 1)) == 0;
}
static_assert(validSize(ZERO_FX_WIDTH) && validSize(ZERO_FX_HEIGHT), "Zero FX atlas size");

int clipIndex(int anim) { return -32 - anim; }

void drawCel(const FxStep& cel, float x, float y, bool flip, float angle, const C2D_ImageTint& tint)
{
	const auto& sub = s_rects[cel.rect];
	const float side = flip ? -1.0f : 1.0f;
	const float w = sub.width, h = sub.height;
	const C2D_DrawParams params = {
		{ std::round(x + side * cel.x2 * 0.5f - w * 0.5f) + w * 0.5f,
		  std::round(y + cel.y2 * 0.5f - h * 0.5f) + h * 0.5f, side * w, h },
		// Match the shared projectile pass so the transparent quad cannot
		// mask the foreground layers drawn afterwards.
		{ w * 0.5f, h * 0.5f }, 0.0f, angle
	};
	C2D_DrawImage({ &s_tex, &sub }, &params, &tint);
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/zero_fx.t3x", s_tex, TextureMemory::Ram))
		return false;
	const bool valid = s_tex.width == ZERO_FX_WIDTH && s_tex.height == ZERO_FX_HEIGHT &&
	                   s_tex.fmt == GPU_RGBA5551 && s_tex.maxLevel == 0;
	assert(valid);
	if (!valid)
	{
		unload();
		return false;
	}
	for (unsigned i = 0; i < sizeof(s_rects) / sizeof(*s_rects); ++i)
	{
		const auto& r = zeroFxRects[i];
		assert(r.x >= 0 && r.y >= 0 && r.w > 0 && r.h > 0 &&
		       r.x + r.w < ZERO_FX_WIDTH && r.y + r.h < ZERO_FX_HEIGHT);
		s_rects[i] = { u16(r.w), u16(r.h),
		              float(r.x) / ZERO_FX_WIDTH, 1.0f - float(r.y) / ZERO_FX_HEIGHT,
		              float(r.x + r.w) / ZERO_FX_WIDTH, 1.0f - float(r.y + r.h) / ZERO_FX_HEIGHT };
	}
	for (unsigned i = 0; i < sizeof(s_hudSlices) / sizeof(*s_hudSlices); ++i)
		s_hudSlices[i] = image(zeroHudSlices[i]);
	return true;
}

void unload()
{
	if (s_tex.data)
		C3D_TexDelete(&s_tex);
	s_tex = {};
}

const SaberBox& saberBox(int index) { return zeroSaberBoxes[index]; }

float duration(int anim)
{
	const auto& clip = zeroFxClips[clipIndex(anim)];
	int ticks = 0;
	for (int i = 0; i < clip.count; ++i)
	{
		const auto& cel = zeroFxSteps[clip.start + i];
		if (cel.rect < 0)
			break;
		ticks += cel.ticks;
	}
	return float(ticks) / TICKS_PER_SECOND;
}

void advance(int anim, int& frame, float& timer, float dt)
{
	SpriteAnim state = { clipIndex(anim), frame, int(std::round(timer * TICKS_PER_SECOND)), false };
	if (animAdvance(state, zeroFxClips, zeroFxSteps, int(std::round(dt * TICKS_PER_SECOND))))
		state.ticks = 0;
	frame = state.frame;
	timer = float(state.ticks) / TICKS_PER_SECOND;
}

void draw(int anim, int frame, float x, float y, bool flip, float alpha, float angle)
{
	const auto& clip = zeroFxClips[clipIndex(anim)];
	if (!s_tex.data || frame < 0 || frame >= clip.count)
		return;
	const auto& cel = zeroFxSteps[clip.start + frame];
	if (cel.rect < 0)
		return;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	if (anim == animation(Fx::Wave))
	{
		// The authored landing wave is two stationary, mirrored AnimatedSprite2Ds.
		drawCel(cel, x - 23.0f, y - 13.0f, false, 0.0f, tint);
		drawCel(cel, x + 22.0f, y - 13.0f, true, 0.0f, tint);
	}
	else if (anim == animation(Fx::LandParticle))
	{
		// The Godot landing sparks turn from pale dust to gold and orange as they fade.
		const u32 color = alpha > 0.78f ? C2D_Color32(184, 180, 173, 255)
		                : alpha > 0.62f ? C2D_Color32(178, 157, 42, 255)
		                                : C2D_Color32(224, 71, 0, 255);
		C2D_SetTintMode(C2D_TintMult);
		C2D_PlainImageTint(&tint, (color & 0xFFFFFFu) | (u32(alpha * 255.0f) << 24), 1.0f);
		drawCel(cel, x, y, flip, angle, tint);
		C2D_SetTintMode(C2D_TintSolid);
	}
	else
		drawCel(cel, x, y, flip, angle, tint);
}

void hit(float x, float y, bool flip, unsigned variant)
{
	const int flash = animation(variant % 4 == 0 ? Fx::Hit : Fx::HitAlt);
	vfxSpawn(flash, x, y, 0.0f, 0.0f, flip, duration(flash));
	for (int i = 0; i < 4; ++i)
		vfxSpawn(animation(Fx::Spark), x, y, (i * 46.0f - 70.0f), -65.0f - (i % 2) * 50.0f,
		         flip, 0.23f, true, 350.0f);
}

void saberLand(float x, float y, int facing)
{
	static const int smoke = vfxFindAnim("wallSmoke");
	// WallSmoke adds (18, -18) to the spawn, plus 5 px on an unflipped sprite.
	const float smokeX = x + (facing > 0 ? 4.0f : -1.0f);
	vfxSpawn(smoke, smokeX + facing * 8.0f, y - 10.0f, 0.0f, 0.0f, facing < 0, 0.462f, false);
	vfxSpawn(smoke, smokeX - facing * 10.0f, y - 10.0f, 0.0f, 0.0f, facing < 0, 0.462f, false);

	const int particle = animation(Fx::LandParticle);
	for (int i = 0; i < 10; ++i)
	{
		const float dx = i * (28.0f / 9.0f) - 14.0f;
		const float speed = 121.39f + ((i * 7) % 10) * (167.62f / 9.0f);
		vfxSpawn(particle, x + dx, y + 1.0f, dx * speed / 80.0f, -1.2f * speed,
		         i % 2, 1.0f / 1.2f, true, 450.0f * 1.2f * 1.2f);
	}
}

void shotParticle(float x, float y, unsigned phase)
{
	// ZeroParticles emits a 1 x 10 px box with zero gravity and no velocity.
	const float spread = float(int((phase * 7) % 19) - 9);
	vfxSpawn(animation(Fx::Grain), x, y + 1.0f + spread, 0.0f, 0.0f, 0, 0.24f, true);
}

const C2D_Image* hudSlices() { return s_hudSlices; }
C2D_Image lifeDigit(int lives) { return image(zeroLifeDigits[lives]); }

void drawLifePickup(float x, float feet, unsigned ticks)
{
	if (!s_tex.data)
		return;
	constexpr unsigned count = sizeof(zeroLifePickupFrames) / sizeof(*zeroLifePickupFrames);
	const C2D_Image sprite = image(zeroLifePickupFrames[(ticks / ZERO_LIFE_PICKUP_TICKS) % count]);
	// extra_life.gd positions the animation 9 px above the pickup root.
	C2D_DrawImageAt(sprite, std::round(x - sprite.subtex->width * 0.5f),
	                std::round(feet - 9.0f - sprite.subtex->height * 0.5f), 0.0f);
}

void drawTeleportBeam(float x, float y)
{
	if (s_tex.data)
		C2D_DrawImageAt(image(zeroTeleportBeam), std::round(x) - 4.0f, std::round(y) - 24.0f, 0.1f);
}

} // namespace zeroFx
