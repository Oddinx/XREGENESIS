#include "boss_snow.h"
#include "boss_snow_internal.h"

#include <math.h>

#include "boss_death.h"
#include "boss_hit_fx.h"
#include "boss_hud.h"
#include "tex_loader.h"

namespace snow::boss {
namespace {

constexpr int RECT_COUNT = sizeof(snowBossRects) / sizeof(snowBossRects[0]);
C3D_Tex texture;
Tex3DS_SubTexture rects[RECT_COUNT];

void drawCentered(C2D_Image image, float x, float y, bool mirror, const C2D_ImageTint* tint,
                  float angle, float scale, float depth)
{
	const float w = image.subtex->width * scale, h = image.subtex->height * scale;
	const C2D_DrawParams params = { { x, y, mirror ? -w : w, h }, { w * 0.5f, h * 0.5f }, depth, angle };
	C2D_DrawImage(image, &params, tint);
}

} // namespace

C2D_Image bossImage(int rect)
{
	return { &texture, &rects[rect] };
}

C2D_Image image(int rect)
{
	return bossImage(rect);
}

bool load(TextureMemory memory)
{
	if (!texLoad("romfs:/boss_snow.t3x", texture, memory))
		return false;
	for (int i = 0; i < RECT_COUNT; ++i)
	{
		const SnowBossRect& r = snowBossRects[i];
		rects[i] = { (u16)r.w, (u16)r.h, (float)r.x / texture.width, 1.0f - (float)r.y / texture.height,
		             (float)(r.x + r.w) / texture.width, 1.0f - (float)(r.y + r.h) / texture.height };
	}
	return true;
}

void exit()
{
	clearShots(false);
	enemyShotsBindExtra(SHOT_SNOW_BLAST, nullptr, 0);
	resetWalls();
	tundrion = {};
	if (texture.data)
		C3D_TexDelete(&texture);
	texture = {};
}

void drawRect(int rect, float x, float y, float angle)
{
	const C2D_Image sprite = bossImage(rect);
	const float left = roundf(x), top = roundf(y);
	if (left + 40.0f < 0.0f || left - 40.0f > 400.0f || top + 200.0f < 0.0f || top - 200.0f > 240.0f)
		return;
	drawCentered(sprite, left, top, false, nullptr, angle, 1.0f, 0.0f);
}

void drawSprite(const SpriteAnim& anim, float x, float y, bool mirror,
                const C2D_ImageTint* tint, float angle, float scale, float depth)
{
	const SnowBossStep& step = snowBossSteps[snowBossAnims[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = bossImage(step.rect);
	const float sign = mirror ? -1.0f : 1.0f;
	const float w = sprite.subtex->width * scale;
	const float h = sprite.subtex->height * scale;
	const float dx = step.centerX2 * sign * scale * 0.5f;
	const float dy = step.centerY2 * scale * 0.5f;
	const float c = angle != 0.0f ? cosf(angle) : 1.0f;
	const float s = angle != 0.0f ? sinf(angle) : 0.0f;
	const float left = roundf(x + dx * c - dy * s);
	const float top = roundf(y + dx * s + dy * c);
	if (left + w < 0.0f || left - w > 400.0f || top + h < 0.0f || top - h > 240.0f)
		return;
	drawCentered(sprite, left, top, mirror, tint, angle, scale, depth);
}

void draw(float ox, float oy)
{
	drawWalls(ox, oy);
	if (tundrion.phase < Phase::Appear || tundrion.phase == Phase::Exit || bossDeathSpriteHidden())
		return;
	C2D_ImageTint tint;
	const C2D_ImageTint* use = nullptr;
	if (tundrion.phase == Phase::Dying)
		use = bossDeathSpriteTint(tint) ? &tint : nullptr;
	else if (tundrion.phase == Phase::Fight && tundrion.hp > 0)
		use = bossHitTint(tint, tundrion.invuln, INVULN_TICKS, C2D_Color32(163, 184, 255, 255), tundrion.weakness);
	const float x = tundrion.x + ox, y = tundrion.y + oy - 58.0f;
	if (!tundrion.hidden)
		drawSprite(tundrion.body, x, y, tundrion.direction > 0, use);
	if (tundrion.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_TUNDRION))
		drawSprite(tundrion.mouth, x - 13.0f, y + 16.0f);
	if (tundrion.flashActive)
	{
		C2D_PlainImageTint(&tint, C2D_Color32(180, 220, 255, 169), 0.5f);
		drawSprite(tundrion.flash, tundrion.flashX + ox, tundrion.flashY + oy, false, &tint, 0.0f, 0.495f);
	}
}

void drawLights(float ox, float oy, C2D_Image radialLight)
{
	if (tundrion.phase < Phase::Appear || tundrion.phase == Phase::Exit)
		return;
	auto glow = [&](float wx, float wy, float r, u32 color) {
		const float sx = wx + ox, sy = wy + oy;
		if (sx + r < -8.0f || sx - r > 408.0f || sy + r < -8.0f || sy - r > 248.0f)
			return;
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, color, 1.0f);
		C2D_DrawImageAt(radialLight, sx - r, sy - r, 0.0f, &tint,
		                2.0f * r / radialLight.subtex->width, 2.0f * r / radialLight.subtex->height);
	};
	// snow_boss.tscn + snow_boss.gd (_glow_light_on_frame_changed): GlowLight & GlowLight2 (111,233,233).
	if (!tundrion.hidden && !bossDeathSpriteHidden())
	{
		const float d = (float)(-tundrion.direction);
		const int f = tundrion.body.frame;
		bool on = false;
		float x1 = -37.0f, y1 = -26.0f, x2 = 12.0f, y2 = -71.0f;
		switch (tundrion.body.id)
		{
			case SNB_IDLE:
			case SNB_INTRO:
				on = true;
				break;
			case SNB_DYING:
			case SNB_DYING_SABER:
				on = f <= 2;
				break;
			case SNB_STRAIGHT_SHOT:
				on = true;
				if (f >= 2 && f <= 4) { x1 = -55.0f; y1 = -53.0f; x2 = -8.0f; y2 = -71.0f; }
				break;
			case SNB_UP_SHOT:
				on = true;
				if (f >= 2 && f <= 4) { x1 = -51.0f; y1 = -61.0f; x2 = -9.0f; y2 = -72.0f; }
				break;
			case SNB_VERTICAL_SHOT:
				on = true;
				if (f == 1 || f == 5) { x1 = -45.0f; y1 = -54.0f; x2 = 14.0f; y2 = -72.0f; }
				else if (f >= 2 && f <= 4) { x1 = -12.0f; y1 = -101.0f; x2 = 34.0f; y2 = -61.0f; }
				break;
			case SNB_TURN_FROM_SNOW:
				if (f == 10) { on = true; x1 = 20.0f; y1 = -34.0f; x2 = 14.0f; y2 = -72.0f; }
				else if (f == 11) { on = true; }
				break;
			case SNB_TURN_TO_SNOW:
				if (f == 1) { on = true; x1 = 20.0f; y1 = -34.0f; x2 = 14.0f; y2 = -72.0f; }
				else if (f == 0) { on = true; }
				break;
			default:
				break;
		}
		if (on)
		{
			const u32 cyan = C2D_Color32(111, 233, 233, 72);
			glow(tundrion.x + x1 * d, tundrion.y + y1, 32.0f, cyan);
			glow(tundrion.x + x2 * d, tundrion.y + y2, 32.0f, cyan);
		}
	}
	// snow_boss_shot*.tscn WorldLight / SelfLight cyan halos.
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& s = enemyShotAt(i);
		if (!s.active)
			continue;
		if (s.kind == SHOT_SNOW_BLAST)
			glow(s.x, s.y, 48.0f, C2D_Color32(87, 254, 255, 68));
		else if (s.kind == SHOT_SNOW_BOUNCE)
			glow(s.x, s.y, 28.0f, C2D_Color32(144, 219, 250, 62));
		else if (s.kind == SHOT_SNOW_RAIN)
			glow(s.x, s.y, 46.0f, C2D_Color32(140, 211, 255, 60));
	}
}

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (tundrion.phase == Phase::Warning)
		bossHud::drawWarning(tundrion.ticks, viewX, viewY, viewWidth, viewHeight);
	if (tundrion.phase < Phase::Intro || tundrion.phase == Phase::Exit || bossDeathFinished())
		return;
	const int shown = tundrion.phase == Phase::Intro ? tundrion.bar : tundrion.hp;
	bossHud::drawBar(shown, viewX, viewY, viewWidth,
	                 bossImage(SNB_BAR_RECT), bossImage(SNB_PIP_RECT), bossImage(SNB_PIP2_RECT));
}

} // namespace snow::boss
