#include "boss_space.h"
#include "boss_space_internal.h"

#include <algorithm>
#include <cmath>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "game_view.h"
#include "tex_loader.h"

namespace space::boss {
namespace {

constexpr int RECT_COUNT = sizeof(spaceBossRects) / sizeof(*spaceBossRects);
C3D_Tex s_texture;
Tex3DS_SubTexture s_rects[RECT_COUNT];

void drawElectDrones(float ox, float oy)
{
	for (const ElectDrone& drone : boss.elect)
	{
		if (!drone.alive || drone.dying)
			continue;
		const float x = drone.x + ox, y = drone.y + oy;
		C2D_ImageTint flash;
		const C2D_ImageTint* tint = nullptr;
		if (drone.hitTicks)
		{
			C2D_PlainImageTint(&flash, C2D_Color32(182, 170, 255, 255), 0.6f);
			tint = &flash;
		}
		if (drone.beam.id != SB_BEAM_BLANK)
		{
			const float c = std::cos(drone.angle), s = std::sin(drone.angle);
			const float b1x = x - SB_BEAM_IDLE_POSE.y * s;
			const float b1y = y + SB_BEAM_IDLE_POSE.y * c;
			const float b2x = x - SB_BEAM2_POSE.y * s;
			const float b2y = y + SB_BEAM2_POSE.y * c;
			constexpr SpaceBossPose originPose = { 0, 0, 0, 0, 1, false };
			drawFrameRotated(drone.beam, originPose, b1x, b1y, drone.angle, false, tint);
			drawFrameRotated(drone.beam, originPose, b2x, b2y, drone.angle, true, tint);
		}
		drawFrameRotated(drone.body, SB_ELECT_IDLE_POSE, x, y, drone.angle, false, tint);
	}
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/boss_space.t3x", s_texture, TextureMemory::Ram))
		return false;
	const float w = s_texture.width, h = s_texture.height;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const auto& r = spaceBossRects[i];
		s_rects[i] = { (u16)r.w, (u16)r.h, r.x / w, 1.0f - r.y / h,
		               (r.x + r.w) / w, 1.0f - (r.y + r.h) / h };
	}
	return true;
}

void exit()
{
	if (s_texture.data)
	{
		clearShots();
		enemyShotsBindExtra(SHOT_SPACE_BOSS_LASER, nullptr, 0);
		C3D_TexDelete(&s_texture);
		s_texture = {};
	}
	boss = {};
}

C2D_Image image(int rect)
{
	return s_texture.data && rect >= 0 && rect < RECT_COUNT ? C2D_Image{ &s_texture, &s_rects[rect] } : C2D_Image{};
}

void drawFrame(const SpriteAnim& anim, const SpaceBossPose& pose, float x, float y, bool flip,
               const C2D_ImageTint* tint, float depth)
{
	const auto& step = spaceBossSteps[spaceBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	C2D_Image sprite = image(step.rect);
	const float width = sprite.subtex->width * pose.scale;
	const float height = sprite.subtex->height * pose.scale;
	const bool mirrored = pose.flip != flip;
	const float centerX = pose.offsetX + step.centerX2 * (mirrored ? -0.5f : 0.5f);
	const float centerY = pose.offsetY + step.centerY2 * 0.5f;
	const float left = std::round(x + pose.x + centerX * pose.scale - width * 0.5f);
	const float top = std::round(y + pose.y + centerY * pose.scale - height * 0.5f);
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

void drawFrameRotated(const SpriteAnim& anim, const SpaceBossPose& pose, float x, float y, float angle,
                      bool flipV, const C2D_ImageTint* tint, float depth)
{
	const auto& step = spaceBossSteps[spaceBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	C2D_Image sprite = image(step.rect);
	const float localX = (pose.offsetX + step.centerX2 * 0.5f) * pose.scale;
	const float localY = (pose.offsetY + step.centerY2 * (flipV ? -0.5f : 0.5f)) * pose.scale;
	const float c = std::cos(angle), s = std::sin(angle);
	const float cx = std::round(x + pose.x + localX * c - localY * s);
	const float cy = std::round(y + pose.y + localX * s + localY * c);
	const float margin = std::max(sprite.subtex->width, sprite.subtex->height) * pose.scale;
	if (cx + margin <= VIEW_X || cx - margin >= VIEW_RIGHT ||
	    cy + margin <= VIEW_Y || cy - margin >= VIEW_BOTTOM)
		return;
	Tex3DS_SubTexture flipped;
	if (flipV)
	{
		flipped = *sprite.subtex;
		std::swap(flipped.top, flipped.bottom);
		sprite.subtex = &flipped;
	}
	C2D_DrawImageAtRotated(sprite, cx, cy, depth, angle, tint, pose.scale, pose.scale);
}

void draw(float ox, float oy)
{
	if (!s_texture.data || boss.phase < Phase::Arrival || boss.phase == Phase::Exit)
		return;

	drawElectDrones(ox, oy);
	if (bossDeathSpriteHidden())
		return;

	C2D_ImageTint tint;
	const C2D_ImageTint* flash = nullptr;
	if (boss.phase == Phase::Dying)
		flash = bossDeathSpriteTint(tint) ? &tint : nullptr;
	else if (boss.phase == Phase::Fight)
		flash = bossHitTint(tint, boss.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), boss.weakHit);

	const float x = boss.x + ox, y = boss.y + oy;
	const bool flip = boss.direction > 0; // flip_h = true faces right (+1) in space_boss.gd.
	const bool talking = boss.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_STELLAR);
	const SpriteAnim body = talking ? SpriteAnim{ boss.body.id, 0, 0 } : boss.body;

	if (boss.protectedBody)
		drawFrame(boss.shieldBack, SB_SHIELD_BACK_POSE, x + SB_IDLE_POSE.x, y + SB_IDLE_POSE.y);

	drawFrame(body, SB_IDLE_POSE, x, y, flip, flash);

	if (talking)
		drawFrame(boss.mouth, SB_MOUTH_POSE, x + SB_IDLE_POSE.x, y + SB_IDLE_POSE.y);

	if (boss.protectedBody)
		drawFrame(boss.shieldFront, SB_SHIELD_FRONT_POSE, x + SB_IDLE_POSE.x, y + SB_IDLE_POSE.y);
}

void drawHud(float x, float y, float width, float height)
{
	if (!s_texture.data)
		return;
	if (boss.phase == Phase::Warning)
		bossHud::drawWarning(boss.ticks, x, y, width, height);
	if (boss.phase >= Phase::Intro && boss.phase < Phase::Exit)
		bossHud::drawBar(boss.phase == Phase::Intro ? boss.shownHp : boss.hp, x, y, width,
		                 image(SB_BAR_RECT), image(SB_PIP_RECT), image(SB_PIP2_RECT));
}

} // namespace space::boss
