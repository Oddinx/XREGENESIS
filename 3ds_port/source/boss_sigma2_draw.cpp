#include "boss_sigma2_internal.h"

#include <algorithm>
#include <cmath>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "game_view.h"
#include "tex_loader.h"

namespace sigma2::boss {
namespace {

constexpr int RECT_COUNT = sizeof(sigma2BossRects) / sizeof(*sigma2BossRects);
C3D_Tex s_texture;
Tex3DS_SubTexture s_rects[RECT_COUNT];

void drawAnim(const SpriteAnim& anim, const Sigma2BossPose& pose, float x, float y, bool flipH,
              const C2D_ImageTint* tint = nullptr, float depth = 0.0f)
{
	const auto& step = sigma2BossSteps[sigma2BossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = image(step.rect);
	const float width = sprite.subtex->width * pose.scale;
	const float height = sprite.subtex->height * pose.scale;
	const bool mirrorX = pose.flip != flipH;
	const float centerX = pose.offsetX + step.centerX2 * (mirrorX ? -0.5f : 0.5f);
	const float centerY = pose.offsetY + step.centerY2 * 0.5f;
	const float left = std::round(x + centerX * pose.scale - width * 0.5f);
	const float top = std::round(y + centerY * pose.scale - height * 0.5f);
	if (left + width <= VIEW_X || left >= VIEW_RIGHT || top + height <= VIEW_Y || top >= VIEW_BOTTOM)
		return;
	C2D_DrawImageAt(sprite, left, top, depth, tint, mirrorX ? -pose.scale : pose.scale, pose.scale);
}

void drawCenteredRect(int rect, float x, float y, const C2D_ImageTint* tint = nullptr)
{
	const C2D_Image sprite = image(rect);
	if (!sprite.subtex)
		return;
	const float w = sprite.subtex->width;
	const float h = sprite.subtex->height;
	const float left = std::round(x - w * 0.5f);
	const float top = std::round(y - h * 0.5f);
	if (left + w <= VIEW_X || left >= VIEW_RIGHT || top + h <= VIEW_Y || top >= VIEW_BOTTOM)
		return;
	C2D_DrawImageAt(sprite, left, top, 0.0f, tint);
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/boss_sigma2.t3x", s_texture, TextureMemory::Ram))
		return false;
	const float w = s_texture.width, h = s_texture.height;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const auto& r = sigma2BossRects[i];
		s_rects[i] = {
			static_cast<u16>(r.w), static_cast<u16>(r.h),
			r.x / w, 1.0f - r.y / h,
			(r.x + r.w) / w, 1.0f - (r.y + r.h) / h
		};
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
	g_boss = {};
}

C2D_Image image(int rect)
{
	return s_texture.data && rect >= 0 && rect < RECT_COUNT
	           ? C2D_Image{ &s_texture, &s_rects[rect] }
	           : C2D_Image{};
}

void draw(float ox, float oy)
{
	if (!s_texture.data || g_boss.phase < Phase::Intro || g_boss.phase == Phase::Exit)
		return;

	// Draw active baby lasers first, then babies on top of laser origins.
	constexpr Sigma2BossPose vertLaserPose = { 0.0f, 0.0f, S2B_LASER_VERT_POSE.offsetX,
	                                           S2B_LASER_VERT_POSE.offsetY, S2B_LASER_VERT_POSE.scale, false };
	constexpr Sigma2BossPose horizLaserPose = { 0.0f, 0.0f, S2B_LASER_HORIZ_POSE.offsetX,
	                                            S2B_LASER_HORIZ_POSE.offsetY, S2B_LASER_HORIZ_POSE.scale, false };
	if (g_boss.vertLasersActive)
	{
		for (int i = 0; i < 5; ++i)
		{
			const Baby& b = g_boss.babies[i];
			if (!b.alive || !b.visible)
				continue;
			drawAnim(b.vertLaser, vertLaserPose, S2B_SPAWN_X + b.x + ox, S2B_SPAWN_Y + b.y + 102.0f + oy, false);
		}
	}
	if (g_boss.horizLaserState != HorizLaserState::Off)
	{
		for (int i = 5; i < 8; ++i)
		{
			const Baby& b = g_boss.babies[i];
			if (!b.alive || !b.visible)
				continue;
			drawAnim(b.horizLaser, horizLaserPose, S2B_SPAWN_X + b.x + 216.0f + ox, S2B_SPAWN_Y + b.y + oy, false);
		}
	}

	// Draw the 8 elemental babies.
	for (int i = 0; i < S2B_BABY_COUNT; ++i)
	{
		const Baby& b = g_boss.babies[i];
		if (!b.alive || !b.visible)
			continue;
		const int f = std::max(0, std::min(S2B_BABY_FRAME_COUNT - 1, b.frame));
		C2D_ImageTint tint;
		const bool flash = b.invuln > 0;
		if (flash)
			C2D_PlainImageTint(&tint, C2D_Color32(182, 170, 255, 255), 0.62f);
		drawCenteredRect(S2B_BABY_RECTS[i][f], S2B_SPAWN_X + b.x + ox, S2B_SPAWN_Y + b.y + oy,
		                 flash ? &tint : nullptr);
	}

	// Draw Sigma Boss 2 main phantom body.
	if (g_boss.bodyVisible && !bossDeathSpriteHidden())
	{
		C2D_ImageTint tint;
		const C2D_ImageTint* use = nullptr;
		if (g_boss.phase == Phase::Dying)
			use = bossDeathSpriteTint(tint) ? &tint : nullptr;
		else if (g_boss.phase == Phase::Fight)
			use = bossHitTint(tint, g_boss.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), g_boss.weakHit);

		constexpr Sigma2BossPose bodyPose = { 0.0f, 0.0f, S2B_IDLE_POSE.offsetX,
		                                      S2B_IDLE_POSE.offsetY, S2B_IDLE_POSE.scale, false };
		drawAnim(g_boss.body, bodyPose, S2B_SPAWN_X + g_boss.bodyX + ox, S2B_SPAWN_Y + g_boss.bodyY + oy,
		         g_boss.bodyFlip, use);
	}

	// Draw PhaseInOut FX flashes.
	constexpr Sigma2BossPose phasePose = { 0.0f, 0.0f, S2B_PHASE_FX_POSE.offsetX,
	                                       S2B_PHASE_FX_POSE.offsetY, S2B_PHASE_FX_POSE.scale, false };
	for (const PhaseFx& fx : g_boss.phaseFx)
	{
		if (!fx.active)
			continue;
		drawAnim(fx.anim, phasePose, fx.x + ox, fx.y + oy, false);
	}

	// Draw KillerShots.
	constexpr Sigma2BossPose shotPose = { 0.0f, 0.0f, S2B_KILLER_SHOT_POSE.offsetX,
	                                      S2B_KILLER_SHOT_POSE.offsetY, S2B_KILLER_SHOT_POSE.scale, false };
	for (const KillerShot& s : g_boss.shots)
	{
		if (!s.active)
			continue;
		drawAnim(s.anim, shotPose, s.x + ox, s.y + oy, false);
	}
}

void drawLights(float ox, float oy, C2D_Image radialLight)
{
	if (!s_texture.data || g_boss.phase < Phase::Intro || g_boss.phase == Phase::Exit)
		return;
	auto glow = [&](float wx, float wy, float rx, float ry, u32 color) {
		const float sx = wx + ox, sy = wy + oy;
		if (sx + rx < -8.0f || sx - rx > 408.0f || sy + ry < -8.0f || sy - ry > 248.0f)
			return;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, color, 1.0f);
		C2D_DrawImageAt(radialLight, sx - rx, sy - ry, 0.0f, &tint,
		                2.0f * rx / radialLight.subtex->width, 2.0f * ry / radialLight.subtex->height);
	};

	// SigmaBoss2 SelfLight (energy 0.15 + ambient) + ShotLight (energy 15.0, scale 0.3 for 0.06 s).
	if (g_boss.bodyVisible && !bossDeathSpriteHidden())
	{
		const float bx = S2B_SPAWN_X + g_boss.bodyX;
		const float by = S2B_SPAWN_Y + g_boss.bodyY;
		glow(bx + 1.0f, by + 5.0f, 30.0f, 30.0f, C2D_Color32(255, 220, 235, 38));
		if (g_boss.shotLightTimer > 0)
		{
			const float sx = bx + (g_boss.bodyFlip ? 10.0f : -10.0f);
			const float sy = by + 6.0f;
			glow(sx, sy, 22.0f, 22.0f, C2D_Color32(255, 120, 145, 160));
			glow(sx, sy, 12.0f, 12.0f, C2D_Color32(255, 245, 250, 210));
		}
	}

	// SigmaBoss2Baby WorldLight/SelfLight + active vertical/horizontal laser halos.
	for (int i = 0; i < S2B_BABY_COUNT; ++i)
	{
		const Baby& b = g_boss.babies[i];
		if (!b.alive || !b.visible)
			continue;
		const float bx = S2B_SPAWN_X + b.x;
		const float by = S2B_SPAWN_Y + b.y;
		glow(bx, by - 1.0f, 22.0f, 22.0f, C2D_Color32(255, 225, 230, 32));
		if (i < 5 && g_boss.vertLasersActive)
			glow(bx, by + 102.0f, 18.0f, 108.0f, C2D_Color32(255, 95, 125, 88));
		if (i >= 5 && g_boss.horizLaserState == HorizLaserState::Active)
			glow(bx + 216.0f, by + 1.0f, 224.0f, 18.0f, C2D_Color32(255, 95, 125, 88));
	}

	// killer_shot.tscn: WorldLight (255,137,143, scale 1.2 -> 38.4 px) + SelfLight (255,190,191).
	for (const KillerShot& s : g_boss.shots)
	{
		if (!s.active || s.hit)
			continue;
		glow(s.x, s.y, 38.0f, 38.0f, C2D_Color32(255, 137, 143, 105));
		glow(s.x, s.y, 16.0f, 16.0f, C2D_Color32(255, 200, 205, 85));
	}
}

void drawHud(float x, float y, float width, float height)
{
	if (!s_texture.data)
		return;
	if (g_boss.phase == Phase::Warning)
		bossHud::drawWarning(g_boss.ticks, x, y, width, height);
	if (g_boss.phase >= Phase::BarFill && g_boss.phase <= Phase::Dying)
		bossHud::drawBar(g_boss.phase == Phase::BarFill ? g_boss.shownHp : g_boss.hp, x, y, width,
		                 image(S2B_BAR_RECT), image(S2B_PIP_RECT), image(S2B_PIP2_RECT));
}

} // namespace sigma2::boss
