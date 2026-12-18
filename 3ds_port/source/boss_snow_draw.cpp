#include "boss_snow.h"
#include "boss_snow_internal.h"

#include <math.h>

#include "boss_death.h"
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

void drawWarning(float x, float y, float width, float height)
{
	constexpr int KEYS[] = { 0, 12, 54, 94, 138, 180, 228 };
	constexpr float ALPHA[] = { 0.86f, 0.86f, 0.20f, 0.86f, 0.20f, 0.86f, 0.0f };
	constexpr float SHADOW_ALPHA[] = { 0.72f, 0.72f, 0.39f, 0.72f, 0.39f, 0.72f, 0.0f };
	constexpr int FRAME_KEYS[] = { 0, 2, 4, 6, 8, 10, 12, 197, 200, 202, 204, 206, 208 };
	if (tundrion.ticks >= KEYS[6])
		return;
	int key = 0;
	while (tundrion.ticks >= KEYS[key + 1])
		++key;
	const float t = (float)(tundrion.ticks - KEYS[key]) / (KEYS[key + 1] - KEYS[key]);
	const float alpha = ALPHA[key] + (ALPHA[key + 1] - ALPHA[key]) * t;
	const float shadowAlpha = SHADOW_ALPHA[key] + (SHADOW_ALPHA[key + 1] - SHADOW_ALPHA[key]) * t;
	int frame = 0;
	while (frame < 12 && tundrion.ticks >= FRAME_KEYS[frame + 1])
		++frame;
	const int shadow = tundrion.ticks >= 14 ? 6 : tundrion.ticks >= 4 ? (tundrion.ticks - 2) / 2 : 0;
	const float cx = x + width * 0.5f + 1.0f;
	const float cy = y + height * 0.5f - 5.0f;
	C2D_DrawRectSolid(x, y, 0.3f, width, height, C2D_Color32(140, 12, 12, (u8)(alpha * 49.0f)));
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, (u8)(shadowAlpha * 255.0f)), 1.0f);
	drawSprite({ SNB_WARNING, shadow, 0 }, cx + 1.0f, cy + 1.0f, false, &tint, 0.0f, 1.0f, 0.31f);
	C2D_AlphaImageTint(&tint, alpha);
	drawSprite({ SNB_WARNING, frame <= 6 ? frame : 12 - frame, 0 }, cx, cy, false, &tint, 0.0f, 1.0f, 0.32f);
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
		drawWarning(viewX, viewY, viewWidth, viewHeight);
	if (tundrion.phase < Phase::Intro || tundrion.phase == Phase::Exit || bossDeathFinished())
		return;
	const int shown = tundrion.phase == Phase::Intro ? tundrion.bar : tundrion.hp;
	const C2D_Image bar = bossImage(SNB_BAR_RECT);
	const float x = viewX + viewWidth - bar.subtex->width - 3.0f;
	const float y = viewY + 41.0f;
	C2D_DrawImageAt(bar, x, y, 0.2f);
	C2D_DrawRectSolid(x + 10.0f, y + 2.0f, 0.2f, 8.0f, 66.0f, C2D_Color32(24, 24, 24, 255));
	for (int i = 0; i < shown && i < 32; ++i)
		C2D_DrawImageAt(bossImage(SNB_PIP_RECT), x + 10.0f, y + 64.0f - 2.0f * i, 0.2f);
	for (int i = 32; i < shown; ++i)
		C2D_DrawImageAt(bossImage(SNB_PIP2_RECT), x + 10.0f, y + 64.0f - 2.0f * (i - 32), 0.2f);
}

} // namespace snow::boss
