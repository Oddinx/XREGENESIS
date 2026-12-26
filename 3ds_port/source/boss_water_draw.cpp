#include "boss_water.h"
#include "boss_water_internal.h"

#include <algorithm>
#include <cmath>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "game_view.h"
#include "tex_loader.h"

namespace water::boss {
namespace {

constexpr int RECT_COUNT = sizeof(waterBossRects) / sizeof(*waterBossRects);
C3D_Tex texture;
Tex3DS_SubTexture rects[RECT_COUNT];

void drawSlamParticles(float ox, float oy)
{
	if (!boss.slamParticleTicks)
		return;
	const float time = (boss.slamParticleTicks - 1) / 60.0f;
	const VfxStream stream = { time, WB_SLAM_EMISSION_SECONDS };
	constexpr WaterBossPose pose = { 0, 0, 0, 0, 1, false };
	u32 seed = boss.slamParticleSeed;
	for (const auto& emitter : boss.arena.slamEmitters)
	{
		++seed;
		for (int i = 0; i < emitter.amount; ++i)
		{
			VfxStreamParticle particle;
			if (!vfxSampleStream(stream, emitter.lifetime, emitter.amount, i, seed, particle))
				continue;
			const float x = emitter.x + emitter.halfW * particle.offsetX;
			const float y = emitter.y + emitter.halfH * particle.offsetY +
			                0.5f * emitter.gravity * particle.age * particle.age;
			drawFrame(boss.slamParticle, pose, x + ox, y + oy);
		}
	}
}

void drawSlamHazards(float ox, float oy)
{
	// ColorRect, ColorRect2 and ColorRect3 after _physics_process places them.
	constexpr collision::Rect flashes[] = {
		{ -291, -288, -112, 159 }, { 304, -288, 483, 158 }, { -15, 110, 213, 158 },
	};
	constexpr u32 color = C2D_Color32(229, 0, 107, 125);
	for (const auto& flash : flashes)
	{
		const float left = std::max<float>(VIEW_X, std::round(boss.arena.spawnX + flash.left + ox));
		const float right = std::min<float>(VIEW_RIGHT, std::round(boss.arena.spawnX + flash.right + ox));
		const float top = std::max<float>(VIEW_Y, std::round(boss.arena.spawnY + flash.top + oy));
		const float bottom = std::min<float>(VIEW_BOTTOM, std::round(boss.arena.spawnY + flash.bottom + oy));
		if (left < right && top < bottom)
			C2D_DrawRectSolid(left, top, 0.0f, right - left, bottom - top, color);
	}
}

} // namespace

bool load(TextureMemory memory)
{
	if (!texLoad("romfs:/boss_water.t3x", texture, memory))
		return false;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const auto& r = waterBossRects[i];
		const float w = texture.width, h = texture.height;
		rects[i] = { (u16)r.w, (u16)r.h, r.x / w, 1.0f - r.y / h,
		             (r.x + r.w) / w, 1.0f - (r.y + r.h) / h };
	}
	return true;
}

void exit()
{
	if (texture.data)
	{
		clearShots();
		enemyShotsBindExtra(SHOT_WATER_BOSS_ORB, nullptr, 0);
		C3D_TexDelete(&texture);
		texture = {};
	}
	boss = {};
}

C2D_Image image(int rect)
{
	return texture.data ? C2D_Image{ &texture, &rects[rect] } : C2D_Image{};
}

void drawFrame(const SpriteAnim& anim, const WaterBossPose& pose, float x, float y, bool flip,
               const C2D_ImageTint* tint, float depth)
{
	const auto& step = waterBossSteps[waterBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	C2D_Image sprite = image(step.rect);
	const float width = sprite.subtex->width * pose.scale, height = sprite.subtex->height * pose.scale;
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

void draw(float ox, float oy)
{
	if (!texture.data || boss.phase < Phase::Arrival || boss.phase == Phase::Exit)
		return;
	drawSlamParticles(ox, oy);
	if (bossDeathSpriteHidden())
		return;
	if (slamWallsActive())
		drawSlamHazards(ox, oy);

	C2D_ImageTint tint;
	const C2D_ImageTint* flash = nullptr;
	if (boss.phase == Phase::Dying)
		flash = bossDeathSpriteTint(tint) ? &tint : nullptr;
	else if (boss.phase == Phase::Fight)
		flash = bossHitTint(tint, boss.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), boss.weakHit);
	const float x = boss.x + ox, y = boss.y + oy;
	const bool flip = boss.direction < 0;
	const bool talking = boss.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_HYDRO);
	const SpriteAnim body = talking ? SpriteAnim{ boss.body.id, 0, 0 } : boss.body;
	drawFrame(body, WB_IDLE_POSE, x, y, flip, flash);
	if (talking)
		drawFrame(boss.mouth, WB_MOUTH_POSE, x + WB_IDLE_POSE.x, y + WB_IDLE_POSE.y);
	if (boss.action == Action::Slam)
	{
		WaterBossPose slam = WB_SLAM_FX_POSE;
		slam.x *= boss.direction;
		drawFrame(boss.slam, slam, x + WB_SLAM_POSE.x, y + WB_SLAM_POSE.y, false, flash);
	}
}

void drawHud(float x, float y, float width, float height)
{
	if (!texture.data)
		return;
	if (boss.phase == Phase::Warning)
		bossHud::drawWarning(boss.ticks, x, y, width, height);
	if (boss.phase >= Phase::Intro && boss.phase < Phase::Exit)
		bossHud::drawBar(boss.phase == Phase::Intro ? boss.shownHp : boss.hp, x, y, width,
		                 image(WB_BAR_RECT), image(WB_PIP_RECT), image(WB_PIP2_RECT));
}

} // namespace water::boss
