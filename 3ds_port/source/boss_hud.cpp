#include "boss_hud.h"

#include <math.h>

#include "audio.h"
#include "boss_warning_data.h"
#include "tex_loader.h"

namespace bossHud {
namespace {

constexpr int BAR_FILL_TICKS = 154; // One pip per 0.04 s.
constexpr int FIGHT_MUSIC_LEAD = 66;
constexpr int PIPS_PER_LAYER = 32;
constexpr int WARNING_FRAME_COUNT = sizeof(bossWarningFrames) / sizeof(*bossWarningFrames);
C3D_Tex s_warningTexture;
Tex3DS_SubTexture s_warningRects[WARNING_FRAME_COUNT];

template <size_t N>
size_t currentKey(const BossWarningKey (&keys)[N], int ticks)
{
	size_t key = 0;
	while (key + 1 < N && ticks >= keys[key + 1].tick)
		++key;
	return key;
}

template <size_t N>
float opacityAt(const BossWarningKey (&keys)[N], int ticks)
{
	const size_t index = currentKey(keys, ticks);
	const BossWarningKey& key = keys[index];
	if (ticks <= key.tick || index + 1 == N)
		return key.value / 255.0f;
	const BossWarningKey& next = keys[index + 1];
	const float t = (float)(ticks - key.tick) / (next.tick - key.tick);
	return (key.value + (next.value - key.value) * t) / 255.0f;
}

void drawWarningCel(int index, float centerX, float centerY, float depth, const C2D_ImageTint& tint)
{
	if (index == 0)
		return;
	const BossWarningFrame& frame = bossWarningFrames[index];
	// Snap the final top-left after applying the trim offset. The authored cels
	// are odd-sized, so rounding the center still leaves a half-pixel edge.
	const float left = roundf(centerX + (frame.centerX2 - frame.w) * 0.5f);
	const float top = roundf(centerY + (frame.centerY2 - frame.h) * 0.5f);
	C2D_DrawImageAt({ &s_warningTexture, &s_warningRects[index] }, left, top, depth, &tint);
}

} // namespace

bool loadWarning()
{
	if (!texLoad("romfs:/boss_warning.t3x", s_warningTexture, TextureMemory::Ram))
		return false;
	const float w = s_warningTexture.width, h = s_warningTexture.height;
	for (int i = 1; i < WARNING_FRAME_COUNT; ++i)
	{
		const BossWarningFrame& r = bossWarningFrames[i];
		s_warningRects[i] = { (u16)r.w, (u16)r.h, r.x / w, 1.0f - r.y / h,
		                      (r.x + r.w) / w, 1.0f - (r.y + r.h) / h };
	}
	return true;
}

void freeWarning()
{
	if (s_warningTexture.data)
	{
		C3D_TexDelete(&s_warningTexture);
		s_warningTexture = {};
	}
}

bool updateWarning(int ticks)
{
	for (int pulse : warningPulseTicks)
		if (ticks == pulse)
			audioPlaySfx(SFX_WARNING);
	return ticks >= WARNING_SPAWN_TICK;
}

bool updateBarFill(int ticks, int maxHp, int& shownHp)
{
	const int shown = ticks < BAR_FILL_TICKS ? ticks * maxHp / BAR_FILL_TICKS : maxHp;
	if (shown > shownHp)
		audioPlaySfx(SFX_BAR_TICK);
	shownHp = shown;
	if (ticks == BAR_FILL_TICKS)
		audioSetBgm(7); // BossBattleSong, shared by the Mavericks.
	return ticks >= BAR_FILL_TICKS + FIGHT_MUSIC_LEAD;
}

void drawWarning(int ticks, float x, float y, float width, float height)
{
	if (!s_warningTexture.data || ticks < 0 || ticks >= WARNING_END_TICK)
		return;
	const float alpha = opacityAt(warningFaceAlpha, ticks);
	C2D_DrawRectSolid(x, y, 0.3f, width, height, C2D_Color32(140, 12, 12, (u8)roundf(alpha * 49)));
	const float cx = x + width * 0.5f + WARNING_FACE_X;
	const float cy = y + height * 0.5f + WARNING_FACE_Y;
	C2D_SetTintMode(C2D_TintSolid);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32f(0.0f, 0.0f, 0.0f, opacityAt(warningShadowAlpha, ticks)), 1.0f);
	drawWarningCel(warningShadowFrames[currentKey(warningShadowFrames, ticks)].value,
	               cx + WARNING_SHADOW_X, cy + WARNING_SHADOW_Y, 0.31f, tint);
	C2D_AlphaImageTint(&tint, alpha);
	drawWarningCel(warningFaceFrames[currentKey(warningFaceFrames, ticks)].value, cx, cy, 0.32f, tint);
}

void drawBar(int shownHp, float viewX, float viewY, float viewWidth,
             C2D_Image bar, C2D_Image pip, C2D_Image pip2)
{
	drawBarAt(shownHp, viewX + viewWidth - bar.subtex->width - 3.0f, viewY + 41.0f, bar, pip, pip2);
}

void drawBarAt(int shownHp, float x, float y, C2D_Image bar, C2D_Image pip, C2D_Image pip2)
{
	C2D_DrawImageAt(bar, x, y, 0.2f);
	C2D_DrawRectSolid(x + 10.0f, y + 2.0f, 0.2f, 8.0f, 66.0f, C2D_Color32(24, 24, 24, 255));
	for (int i = 0; i < shownHp && i < PIPS_PER_LAYER; ++i)
		C2D_DrawImageAt(pip, x + 10.0f, y + 64.0f - 2.0f * i, 0.2f);
	for (int i = PIPS_PER_LAYER; i < shownHp; ++i)
		C2D_DrawImageAt(pip2, x + 10.0f, y + 64.0f - 2.0f * (i - PIPS_PER_LAYER), 0.2f);
}

} // namespace bossHud
