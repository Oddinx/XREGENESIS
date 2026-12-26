#include "boss_sigma1_internal.h"

#include <algorithm>
#include <cmath>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "game_view.h"
#include "tex_loader.h"

namespace sigma1::boss {
namespace {

constexpr int RECT_COUNT = sizeof(sigma1BossRects) / sizeof(*sigma1BossRects);
C3D_Tex s_texture;
Tex3DS_SubTexture s_rects[RECT_COUNT];

void drawAnim(const SpriteAnim& anim, const Sigma1BossPose& pose, float x, float y, bool flipH,
              bool flipV = false, const C2D_ImageTint* tint = nullptr, float depth = 0.0f)
{
	const auto& step = sigma1BossSteps[sigma1BossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	C2D_Image sprite = image(step.rect);
	const float width = sprite.subtex->width * pose.scale;
	const float height = sprite.subtex->height * pose.scale;
	const bool mirrorX = pose.flip != flipH;
	const float centerX = pose.offsetX + step.centerX2 * (mirrorX ? -0.5f : 0.5f);
	const float centerY = pose.offsetY + step.centerY2 * (flipV ? -0.5f : 0.5f);
	const float left = std::round(x + centerX * pose.scale - width * 0.5f);
	const float top = std::round(y + centerY * pose.scale - height * 0.5f);
	if (left + width <= VIEW_X || left >= VIEW_RIGHT || top + height <= VIEW_Y || top >= VIEW_BOTTOM)
		return;
	// Use negative scale rather than swapping subtexture top/bottom, which Citro2D treats as a 90-degree rotated atlas entry.
	C2D_DrawImageAt(sprite, left, top, depth, tint,
	                mirrorX ? -pose.scale : pose.scale,
	                flipV ? -pose.scale : pose.scale);
}

void drawPiston(int index, float ox, float oy)
{
	const C2D_Image piston = image(S1B_PISTON_RECT);
	if (!piston.tex)
		return;
	const bool isTop = index >= 6;
	const int col = index % 6;
	const float cx = std::round(S1B_SPAWN_X + S1B_PISTON_X[col] + ox);
	const float cy = std::round(S1B_SPAWN_Y + g_boss.pistonY[index] + oy);
	const float w = piston.subtex->width;
	const float h = piston.subtex->height;
	const float left = std::round(cx - w * 0.5f);
	const float top = std::round(cy - h * 0.5f);

	if (left + w > VIEW_X && left < VIEW_RIGHT && top + h > VIEW_Y && top < VIEW_BOTTOM)
		C2D_DrawImageAt(piston, left, top, 0.0f, nullptr, isTop ? -1.0f : 1.0f, isTop ? -1.0f : 1.0f);

	// PistonBottom1 extends downward (region_rect height 223 in sigma_boss1.tscn): repeat lower stem.
	if (index == 0)
	{
		const auto& r = sigma1BossRects[S1B_PISTON_RECT];
		const float tw = s_texture.width, th = s_texture.height;
		const int stemH = 76;
		const int stemY = r.y + r.h - stemH;
		Tex3DS_SubTexture stemSub = {
			(u16)r.w, (u16)stemH,
			r.x / tw, 1.0f - stemY / th,
			(r.x + r.w) / tw, 1.0f - (stemY + stemH) / th
		};
		const float extTop = top + h;
		if (left + w > VIEW_X && left < VIEW_RIGHT && extTop + stemH > VIEW_Y && extTop < VIEW_BOTTOM)
			C2D_DrawImageAt({ &s_texture, &stemSub }, left, extTop, 0.0f);
	}

	// Piston warning light.
	const Sigma1BossPose lightPose = { 0.0f, 0.0f, S1B_LIGHT_IDLE_POSE.offsetX,
	                                   S1B_LIGHT_IDLE_POSE.offsetY, S1B_LIGHT_IDLE_POSE.scale, false };
	drawAnim(g_boss.lights[index], lightPose, cx, cy + (isTop ? 51.0f : -51.0f), isTop, isTop);

	// PistonBottom6 mounted guns.
	if (index == 5)
	{
		const SpriteAnim gunAnim = { S1B_GUN_SHOOT, std::min(9, std::max(0, g_boss.gunFrame)), 0 };
		const Sigma1BossPose gunPose = { 0.0f, 0.0f, S1B_GUN_SHOOT_POSE.offsetX,
		                                 S1B_GUN_SHOOT_POSE.offsetY, S1B_GUN_SHOOT_POSE.scale, false };
		drawAnim(gunAnim, gunPose, cx - 16.0f, cy - 57.0f, false);
		drawAnim(gunAnim, gunPose, cx + 15.0f, cy - 57.0f, true);
	}
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/boss_sigma1.t3x", s_texture, TextureMemory::Ram))
		return false;
	const float w = s_texture.width, h = s_texture.height;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const auto& r = sigma1BossRects[i];
		s_rects[i] = { (u16)r.w, (u16)r.h, r.x / w, 1.0f - r.y / h,
		               (r.x + r.w) / w, 1.0f - (r.y + r.h) / h };
	}
	return true;
}

void exit()
{
	worldBindBossSolids(nullptr, 0);
	worldBindBossDecks(nullptr, 0);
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
	if (!s_texture.data || g_boss.phase < Phase::Intro)
		return;

	for (int i = 0; i < PISTON_COUNT; ++i)
		drawPiston(i, ox, oy);

	for (const Baby& b : g_boss.babies)
	{
		if (!b.active)
			continue;
		C2D_ImageTint tint;
		const bool flash = b.invuln > 0 && (b.invuln % 2 == 0);
		if (flash)
			C2D_PlainImageTint(&tint, C2D_Color32(182, 170, 255, 255), 0.65f);
		const Sigma1BossPose babyPose = { 0.0f, 0.0f, S1B_BABY_MOVING_POSE.offsetX,
		                                  S1B_BABY_MOVING_POSE.offsetY, S1B_BABY_MOVING_POSE.scale, false };
		drawAnim(b.anim, babyPose, b.x + ox, b.y + oy, false, false, flash ? &tint : nullptr);
	}

	if (g_boss.phase != Phase::Exit && !bossDeathSpriteHidden())
	{
		const float ex = S1B_SPAWN_X + g_boss.eyeX + ox;
		const float ey = S1B_SPAWN_Y + g_boss.eyeY + oy;
		if (g_boss.jetVisible)
		{
			const auto& eyeStep = sigma1BossSteps[sigma1BossAnims[g_boss.eye.id].start + g_boss.eye.frame];
			const float eyeHalfH = eyeStep.rect >= 0 ? image(eyeStep.rect).subtex->height * 0.5f : 36.0f;
			const Sigma1BossPose jetPose = { 0.0f, 0.0f, S1B_JET_UP_POSE.offsetX,
			                                 S1B_JET_UP_POSE.offsetY, S1B_JET_UP_POSE.scale, false };
			drawAnim(g_boss.jet, jetPose, ex + (g_boss.eyeFlip ? -2.0f : 2.0f),
			         ey + eyeHalfH + 8.0f, g_boss.eyeFlip);
		}
		C2D_ImageTint tint;
		const C2D_ImageTint* flash = nullptr;
		if (g_boss.phase == Phase::Dying)
			flash = bossDeathSpriteTint(tint) ? &tint : nullptr;
		else if (g_boss.phase == Phase::Fight)
			flash = bossHitTint(tint, g_boss.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), g_boss.weakHit);

		const Sigma1BossPose eyePose = { 0.0f, 0.0f, S1B_EYE_IDLE_POSE.offsetX,
		                                 S1B_EYE_IDLE_POSE.offsetY, S1B_EYE_IDLE_POSE.scale, false };
		drawAnim(g_boss.eye, eyePose, ex, ey, g_boss.eyeFlip, false, flash);
	}

	for (const BossShot& s : g_boss.shots)
	{
		if (!s.active)
			continue;
		const Sigma1BossPose shotPose = s.kind == BossShotKind::Killer
		                                    ? Sigma1BossPose{ 0.0f, 0.0f, S1B_KILLER_SHOT_POSE.offsetX,
		                                                      S1B_KILLER_SHOT_POSE.offsetY,
		                                                      S1B_KILLER_SHOT_POSE.scale, false }
		                                    : Sigma1BossPose{ 0.0f, 0.0f, S1B_AIMED_SHOT_POSE.offsetX,
		                                                      S1B_AIMED_SHOT_POSE.offsetY,
		                                                      S1B_AIMED_SHOT_POSE.scale, false };
		drawAnim(s.anim, shotPose, s.x + ox, s.y + oy, false);
	}

	// PistonIntro full-screen white flash (sigma_boss1.tscn ColorRect modulate 1 -> 0 over 0.3 s).
	if (g_boss.phase == Phase::Intro && g_boss.pistonAnim == S1B_PISTON_INTRO && g_boss.pistonTime < 0.3f)
	{
		const u8 alpha = static_cast<u8>(std::round((1.0f - g_boss.pistonTime / 0.3f) * 255.0f));
		if (alpha > 0)
			C2D_DrawRectSolid(VIEW_X, VIEW_Y, 0.2f, VIEW_WIDTH, VIEW_HEIGHT, C2D_Color32(255, 255, 255, alpha));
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
		                 image(S1B_BAR_RECT), image(S1B_PIP_RECT), image(S1B_PIP2_RECT));
}

} // namespace sigma1::boss
