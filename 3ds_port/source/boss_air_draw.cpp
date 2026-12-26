#include "boss_air.h"
#include "boss_air_internal.h"

#include <math.h>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "game_view.h"
#include "tex_loader.h"

namespace air::boss {
namespace {

constexpr int RECT_COUNT = sizeof(airBossRects) / sizeof(*airBossRects);
C3D_Tex texture;
Tex3DS_SubTexture rects[RECT_COUNT];

void drawBeam(float x, float y)
{
	if (boss.beam == Beam::None || boss.beamTicks < BEAM_VISIBLE_TICK)
		return;
	const bool horizontal = boss.beam == Beam::Flying;
	const AirBossBeam& beam = horizontal ? AB_FLY_BEAM : AB_LAND_BEAM;
	constexpr int KEYS[] = { BEAM_VISIBLE_TICK, 8, 12, BEAM_HIDDEN_TICK };
	const int tick = boss.beamTicks;
	const int key = tick < KEYS[1] ? 0 : tick < KEYS[2] ? 1 : 2;
	const float fade = (float)(tick - KEYS[key]) / (KEYS[key + 1] - KEYS[key]);
	const u8 alpha = (u8)roundf(beam.alpha[key] + (beam.alpha[key + 1] - beam.alpha[key]) * fade);
	const float t = (float)(tick - BEAM_VISIBLE_TICK) / (BEAM_HIDDEN_TICK - BEAM_VISIBLE_TICK);
	const float start = roundf((horizontal ? y : x) + beam.startPos + (beam.endPos - beam.startPos) * t);
	const float size = roundf(beam.startSize + (beam.endSize - beam.startSize) * t);
	const float lo = fmaxf(start, (float)(horizontal ? VIEW_Y : VIEW_X));
	const float hi = fminf(start + size, (float)(horizontal ? VIEW_BOTTOM : VIEW_RIGHT));
	if (hi <= lo)
		return;
	const u32 color = C2D_Color32(255, 255, 255, alpha);
	if (horizontal)
		C2D_DrawRectSolid(VIEW_X, lo, 0.01f, VIEW_WIDTH, hi - lo, color);
	else
		C2D_DrawRectSolid(lo, VIEW_Y, 0.01f, hi - lo, VIEW_HEIGHT, color);
}

} // namespace

bool load(TextureMemory memory)
{
	if (!texLoad("romfs:/boss_air.t3x", texture, memory))
		return false;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const AirBossRect& r = airBossRects[i];
		rects[i] = { (u16)r.w, (u16)r.h, (float)r.x / texture.width, 1.0f - (float)r.y / texture.height,
		             (float)(r.x + r.w) / texture.width, 1.0f - (float)(r.y + r.h) / texture.height };
	}
	return true;
}

void exit()
{
	if (texture.data)
	{
		clearShots();
		enemyShotsBindExtra(SHOT_AIR_SWORD, nullptr, 0);
		C3D_TexDelete(&texture);
	}
	texture = {};
	boss = {};
}

C2D_Image image(int rect)
{
	return texture.data ? C2D_Image{ &texture, &rects[rect] } : C2D_Image{};
}

void drawFrame(const SpriteAnim& anim, const AirBossPose& pose, float x, float y, bool flip,
               const C2D_ImageTint* tint, float depth)
{
	const AirBossStep& step = airBossSteps[airBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	C2D_Image sprite = image(step.rect);
	const float w = sprite.subtex->width * pose.scale;
	const float h = sprite.subtex->height * pose.scale;
	const bool mirrored = flip != pose.flip;
	const float halfW = w * 0.5f, halfH = h * 0.5f;
	const float left = roundf(x + pose.x + (pose.offsetX + step.centerX2 * (mirrored ? -0.5f : 0.5f)) *
	                          pose.scale - halfW);
	const float top = roundf(y + pose.y + (pose.offsetY + step.centerY2 * 0.5f) * pose.scale - halfH);
	if (left + w < 0.0f || left >= 400.0f || top + h < 0.0f || top >= 240.0f)
		return;
	Tex3DS_SubTexture mirroredRect;
	if (mirrored)
	{
		mirroredRect = *sprite.subtex;
		mirroredRect.left = sprite.subtex->right;
		mirroredRect.right = sprite.subtex->left;
		sprite.subtex = &mirroredRect;
	}
	C2D_DrawImageAt(sprite, left, top, depth, tint, pose.scale, pose.scale);
}

void draw(float ox, float oy)
{
	if (!texture.data || boss.phase < Phase::Arrival || boss.phase == Phase::Exit || bossDeathSpriteHidden())
		return;
	C2D_ImageTint tint;
	const C2D_ImageTint* use = nullptr;
	if (boss.phase == Phase::Dying)
		use = bossDeathSpriteTint(tint) ? &tint : nullptr;
	else if (boss.phase == Phase::Fight)
		use = bossHitTint(tint, boss.invuln, INVULN_TICKS, C2D_Color32(182, 170, 255, 255), boss.weakness);

	const float x = boss.x + ox, y = boss.y + oy;
	const bool right = boss.direction > 0;
	AirBossPose body = AB_BODY_POSE;
	body.x = right ? AB_FACING_RIGHT_X : AB_FACING_LEFT_X;
	drawFrame(boss.body, body, x, y, right != AB_BODY_POSE.flip, use);
	if (boss.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_SKYBLADE))
		drawFrame(boss.mouth, AB_MOUTH_POSE, x + body.x, y + body.y, false);
	drawBeam(x, y);
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (!texture.data)
		return;
	if (warningActive())
		bossHud::drawWarning(boss.ticks, viewX, viewY, viewWidth, viewHeight);
	if (boss.phase >= Phase::Intro && boss.phase < Phase::Exit)
		bossHud::drawBar(boss.phase == Phase::Intro ? boss.bar : boss.hp, viewX, viewY, viewWidth,
		                 image(AB_BAR_RECT), image(AB_PIP_RECT), image(AB_PIP2_RECT));
}

} // namespace air::boss
