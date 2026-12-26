#include "boss_vile_onfoot_internal.h"

#include <algorithm>
#include <cmath>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "sigma3_lights.h"

namespace sigma3::vileOnFoot {
namespace {

constexpr int RECT_COUNT = sizeof(vileOnFootRects) / sizeof(*vileOnFootRects);
C3D_Tex s_texture;
Tex3DS_SubTexture s_rects[RECT_COUNT];

constexpr VileOnFootPose ZERO_POSE = { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, false };

} // namespace

bool load(TextureMemory memory)
{
	if (!texLoad("romfs:/boss_vile_onfoot.t3x", s_texture, memory))
		return false;
	const float w = static_cast<float>(s_texture.width);
	const float h = static_cast<float>(s_texture.height);
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const VileOnFootRect& r = vileOnFootRects[i];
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
	g_vile = {};
}

C2D_Image image(int rect)
{
	return s_texture.data && rect >= 0 && rect < RECT_COUNT ? C2D_Image{ &s_texture, &s_rects[rect] } : C2D_Image{};
}

void drawClip(const SpriteAnim& anim, const VileOnFootPose& pose, float x, float y, bool flip,
              const C2D_ImageTint* tint, float angle)
{
	const VileOnFootAnim& clip = vileOnFootAnims[anim.id];
	const int frame = std::max(0, std::min(anim.frame, clip.count - 1));
	const int index = clip.start + frame;
	const VileOnFootStep& step = vileOnFootSteps[index];
	const C2D_Image sprite = image(gameState.lightsEnabled ? vileOnFootLitRects[index] : step.rect);
	if (!sprite.subtex)
		return;

	const float scale = pose.scale;
	const float w = sprite.subtex->width * scale;
	const float h = sprite.subtex->height * scale;
	const float dx = (pose.offsetX + step.centerX2 * (flip ? -0.5f : 0.5f)) * scale;
	const float dy = (pose.offsetY + step.centerY2 * 0.5f) * scale;
	const float cx = x + dx;
	const float cy = y + dy;
	if (cx + w < VIEW_X || cx - w > VIEW_RIGHT || cy + h < VIEW_Y || cy - h > VIEW_BOTTOM)
		return;

	if (angle != 0.0f)
	{
		const C2D_DrawParams params = {
			{ std::round(cx), std::round(cy), flip ? -w : w, h },
			{ w * 0.5f, h * 0.5f },
			0.0f, angle
		};
		C2D_DrawImage(sprite, &params, tint);
		return;
	}

	// Citro2D flips the UVs for a negative scale and keeps the same quad origin.
	C2D_DrawImageAt(sprite, std::round(cx - w * 0.5f), std::round(cy - h * 0.5f), 0.0f,
	                tint, flip ? -scale : scale, scale);
}

void drawShots(float ox, float oy)
{
	for (const FireTrail& tr : g_vile.fireTrails)
		if (tr.active)
			drawClip(tr.anim, ZERO_POSE, tr.x + ox, tr.y + oy, false);

	for (const FireShot& f : g_vile.fireShots)
	{
		if (!f.active)
			continue;
		if (f.ballVisible)
			drawClip(f.ballAnim, ZERO_POSE, f.spawnX + f.ballX + ox, f.spawnY + f.ballY + oy, false);
		if (f.wallVisible)
			drawClip(f.wallAnim, ZERO_POSE, f.spawnX + f.wallX + ox, f.spawnY + f.wallY + oy, f.wallFlip);
	}

	for (const LinearShot& s : g_vile.linearShots)
		if (s.active)
			drawClip(s.anim, ZERO_POSE, s.x + ox, s.y + oy, false, nullptr, s.angle);

	for (const AimedShot& s : g_vile.aimedShots)
		if (s.active)
			drawClip(s.anim, ZERO_POSE, s.x + ox, s.y + oy, true);
}

void drawFlashes(float ox, float oy)
{
	if (!s_texture.data || g_vile.phase < Phase::Fight)
		return;
	const bool lit = gameState.lightsEnabled;
	C2D_ImageTint tint;
	if (!lit)
	{
		// The lit frames already include the flash_color override from vile_boss.gd.
		C2D_PlainImageTint(&tint, C2D_Color32(224, 184, 255, 255), 1.0f);
		C2D_SetTintMode(C2D_TintMult);
	}
	for (const ShotFlash& fl : g_vile.flashes)
		if (fl.active)
			drawClip(fl.anim, VOF_SHOT_FLASH_POSE, fl.x + ox, fl.y + oy, false, lit ? nullptr : &tint);
	if (!lit)
		C2D_SetTintMode(C2D_TintSolid);
}

void draw(float offsetX, float offsetY)
{
	if (!s_texture.data || g_vile.phase < Phase::IntroJump || g_vile.phase == Phase::Exit)
		return;

	if (!bossDeathSpriteHidden())
	{
		C2D_ImageTint tint;
		const C2D_ImageTint* use = nullptr;
		if (g_vile.phase == Phase::Dying)
			use = bossDeathSpriteTint(tint) ? &tint : nullptr;
		else if (g_vile.phase == Phase::Fight)
			use = bossHitTint(tint, g_vile.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), g_vile.weakHit);

		const float sx = std::round(VOF_SPAWN_X + g_vile.spriteX) + offsetX;
		const float sy = std::round(VOF_SPAWN_Y + g_vile.spriteY) + offsetY;
		drawClip(g_vile.body, ZERO_POSE, sx, sy, g_vile.flip, use);
	}
}

void drawEffects(float offsetX, float offsetY)
{
	drawFlashes(offsetX, offsetY);
}

void submitLights()
{
	if (!lighting::waterLightsActive() || g_vile.phase < Phase::Fight || g_vile.phase == Phase::Exit)
		return;

	const auto submit = [](float x, float y, const VileWorldLight& light) {
		constexpr int size = SIGMA3_LIGHT_GRADIENT_SIZE;
		lighting::addWaterLight(x + light.x, y + light.y, light.rx, light.ry, 0.0f,
		                        light.rgb, light.mask, sigma3LightSamples[0], size, size);
	};
	for (const FireShot& f : g_vile.fireShots)
		if (f.active && f.wallVisible)
			submit(f.spawnX + f.wallX, f.spawnY + f.wallY, VOF_FIRE_WORLD_LIGHT);
	for (const AimedShot& s : g_vile.aimedShots)
		if (s.active)
			submit(s.x, s.y, VOF_AIMED_WORLD_LIGHT);
	for (const LinearShot& s : g_vile.linearShots)
		if (s.active)
			submit(s.x, s.y, VOF_LINEAR_WORLD_LIGHT);
	for (const ShotFlash& fl : g_vile.flashes)
		if (fl.active)
			submit(fl.x, fl.y, VOF_FLASH_WORLD_LIGHT);
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (!s_texture.data)
		return;
	if (g_vile.phase == Phase::Warning)
		bossHud::drawWarning(g_vile.ticks, viewX, viewY, viewWidth, viewHeight);
	if (g_vile.phase >= Phase::BarFill && g_vile.phase < Phase::Exit)
		bossHud::drawBar(g_vile.phase == Phase::BarFill ? g_vile.shownHp : g_vile.hp,
		                 viewX, viewY, viewWidth,
		                 image(VOF_BAR_RECT), image(VOF_PIP_RECT), image(VOF_PIP2_RECT));
}

} // namespace sigma3::vileOnFoot
