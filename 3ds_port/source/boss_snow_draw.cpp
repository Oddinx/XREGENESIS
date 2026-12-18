#include "boss_snow.h"
#include "boss_snow_internal.h"

#include <math.h>

#include "boss_death.h"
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

bossHud::WarningFrame warningFrame(int frame)
{
	const SnowBossStep& step = snowBossSteps[snowBossAnims[SNB_WARNING].start + frame];
	if (step.rect < 0)
		return {};
	return { bossImage(step.rect), step.centerX2, step.centerY2 };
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

bool load()
{
	if (!texLoad("romfs:/boss_snow.t3x", texture, TextureMemory::Vram))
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
	if (tundrion.phase == Phase::Dying && bossDeathSpriteTint(tint))
		use = &tint;
	else if (tundrion.invuln > 0 && (tundrion.weakness ? (tundrion.invuln / 5) % 2 == 0 : tundrion.invuln > 48))
	{
		C2D_PlainImageTint(&tint, C2D_Color32(163, 184, 255, 255), 0.60f);
		use = &tint;
	}
	else if (tundrion.invuln > 0 && (tundrion.invuln / 3) % 2 == 0)
	{
		C2D_AlphaImageTint(&tint, 0.55f);
		use = &tint;
	}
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

void drawHud(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (tundrion.phase == Phase::Warning)
		bossHud::drawWarning(tundrion.ticks, viewX, viewY, viewWidth, viewHeight, warningFrame);
	if (tundrion.phase < Phase::Intro || tundrion.phase == Phase::Exit || bossDeathFinished())
		return;
	const int shown = tundrion.phase == Phase::Intro ? tundrion.bar : tundrion.hp;
	bossHud::drawBar(shown, viewX, viewY, viewWidth,
	                 bossImage(SNB_BAR_RECT), bossImage(SNB_PIP_RECT), bossImage(SNB_PIP2_RECT));
}

} // namespace snow::boss
