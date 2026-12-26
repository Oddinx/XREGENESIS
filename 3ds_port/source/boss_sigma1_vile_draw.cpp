#include "boss_sigma1_vile_internal.h"

#include <algorithm>
#include <cmath>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "game_view.h"
#include "tex_loader.h"

namespace sigma1::vileBoss {

namespace {

constexpr int RECT_COUNT = sizeof(vileBossRects) / sizeof(*vileBossRects);
C3D_Tex s_texture;
Tex3DS_SubTexture s_rects[RECT_COUNT];

C2D_Image image(int rect)
{
	return s_texture.data && rect >= 0 && rect < RECT_COUNT
	           ? C2D_Image{ &s_texture, &s_rects[rect] }
	           : C2D_Image{};
}

void drawAnim(const SpriteAnim& anim, const VileBossPose& pose, float x, float y, bool flip,
              const C2D_ImageTint* tint = nullptr, float depth = 0.0f)
{
	const auto& step = vileBossSteps[vileBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	C2D_Image sprite = image(step.rect);
	const float width = sprite.subtex->width * pose.scale;
	const float height = sprite.subtex->height * pose.scale;
	const bool mirrored = pose.flip != flip;
	const float centerX = pose.offsetX + step.centerX2 * (mirrored ? -0.5f : 0.5f);
	const float centerY = pose.offsetY + step.centerY2 * 0.5f;
	const float left = std::round(x + centerX * pose.scale - width * 0.5f);
	const float top = std::round(y + centerY * pose.scale - height * 0.5f);
	if (left + width <= VIEW_X || left >= VIEW_RIGHT || top + height <= VIEW_Y || top >= VIEW_BOTTOM)
		return;
	Tex3DS_SubTexture flipped;
	if (mirrored)
	{
		flipped = *sprite.subtex;
		std::swap(flipped.left, flipped.right);
		sprite.subtex = &flipped;
	}
	C2D_DrawImageAt(sprite, left, top, depth, tint, pose.scale, pose.scale);
}

void drawRotated(const SpriteAnim& anim, const VileBossPose& pose, float x, float y, float angle)
{
	const auto& step = vileBossSteps[vileBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = image(step.rect);
	const float localX = (pose.offsetX + step.centerX2 * 0.5f) * pose.scale;
	const float localY = (pose.offsetY + step.centerY2 * 0.5f) * pose.scale;
	const float c = std::cos(angle), s = std::sin(angle);
	const float cx = std::round(x + localX * c - localY * s);
	const float cy = std::round(y + localX * s + localY * c);
	const float margin = std::max(sprite.subtex->width, sprite.subtex->height) * pose.scale;
	if (cx + margin <= VIEW_X || cx - margin >= VIEW_RIGHT ||
	    cy + margin <= VIEW_Y || cy - margin >= VIEW_BOTTOM)
		return;
	C2D_DrawImageAtRotated(sprite, cx, cy, 0.0f, angle, nullptr, pose.scale, pose.scale);
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/boss_vile_sigma1.t3x", s_texture, TextureMemory::Ram))
		return false;
	const float w = s_texture.width, h = s_texture.height;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const auto& r = vileBossRects[i];
		s_rects[i] = { (u16)r.w, (u16)r.h, r.x / w, 1.0f - r.y / h,
		               (r.x + r.w) / w, 1.0f - (r.y + r.h) / h };
	}
	return true;
}

void exit()
{
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture = {};
	}
	g_vile = {};
}

void draw(float ox, float oy)
{
	if (!s_texture.data)
		return;

	// Vile flee sprite (visible during PostFight dialog and Fleeing dash).
	if (g_vile.fleeVisible)
	{
		const VileBossPose pose = { 0.0f, 0.0f, VB_VILE_FLEE_POSE.offsetX, VB_VILE_FLEE_POSE.offsetY,
		                            VB_VILE_FLEE_POSE.scale, false };
		drawAnim(g_vile.flee, pose, g_vile.fleeX + ox, g_vile.fleeY + oy, g_vile.fleeFlip);
	}

	if (g_vile.phase < Phase::Arrival || g_vile.phase >= Phase::PostFight)
		return;

	for (const VentSmoke& v : g_vile.vents)
	{
		if (v.active)
			drawAnim(v.anim, VB_VENT_SMOKE_POSE, v.x + ox, v.y + oy, v.flip);
	}

	if (!g_vile.fleeVisible && !bossDeathSpriteHidden())
	{
		C2D_ImageTint tint;
		const C2D_ImageTint* flash = nullptr;
		if (g_vile.phase == Phase::Dying)
			flash = bossDeathSpriteTint(tint) ? &tint : nullptr;
		else if (g_vile.phase == Phase::Fight)
			flash = bossHitTint(tint, g_vile.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), g_vile.weakHit);

		// vile_ride_armour.gd: flip_h=true when direction==-1 (position.x=-12), false when +1 (+12).
		const bool flip = g_vile.direction < 0;
		const float spriteX = g_vile.x + (flip ? -12.0f : 12.0f) + ox;
		const float spriteY = g_vile.y + oy;
		const VileBossPose bodyPose = { 0.0f, 0.0f, VB_IDLE_POSE.offsetX, VB_IDLE_POSE.offsetY,
		                                VB_IDLE_POSE.scale, false };
		drawAnim(g_vile.body, bodyPose, spriteX, spriteY, flip, flash);

		if (g_vile.phase == Phase::Dying || g_vile.invuln > 0)
		{
			C2D_ImageTint sparkTint;
			C2D_AlphaImageTint(&sparkTint, 0.655f);
			drawAnim(g_vile.sparks, VB_SPARKS_POSE,
			         g_vile.x + VB_SPARKS_POSE.x + ox, g_vile.y + VB_SPARKS_POSE.y + oy, false, &sparkTint);
		}
	}

	for (const VileShot& s : g_vile.shots)
	{
		if (s.active)
			drawRotated(s.anim, VB_SHOT_POSE, s.x + ox, s.y + oy, s.angle);
	}
}

void drawHud(float x, float y, float width, float height)
{
	if (!s_texture.data)
		return;
	if (g_vile.phase == Phase::Warning)
		bossHud::drawWarning(g_vile.ticks, x, y, width, height);
	if (g_vile.phase >= Phase::Intro && g_vile.phase <= Phase::Dying && !bossDeathFinished())
		bossHud::drawBar(g_vile.phase == Phase::Intro ? g_vile.shownHp : g_vile.hp, x, y, width,
		                 image(VB_BAR_RECT), image(VB_PIP_RECT), image(VB_PIP2_RECT));
}

} // namespace sigma1::vileBoss
