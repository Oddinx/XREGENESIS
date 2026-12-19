#include "boss_hud.h"

#include <math.h>

#include "audio.h"

namespace bossHud {
namespace {

constexpr int WARNING_TICKS = 236;
constexpr int FIRST_PULSE = 12;
constexpr int SECOND_PULSE = 94;
constexpr int THIRD_PULSE = 180;
constexpr int BAR_FILL_TICKS = 154; // One pip per 0.04 s.
constexpr int FIGHT_MUSIC_LEAD = 66;
constexpr int PIPS_PER_LAYER = 32;

void drawWarningFrame(const WarningFrame& frame, float x, float y, float depth,
                      const C2D_ImageTint& tint)
{
	if (!frame.image.subtex)
		return;
	const float w = frame.image.subtex->width;
	const float h = frame.image.subtex->height;
	x = roundf(x + frame.centerX2 * 0.5f);
	y = roundf(y + frame.centerY2 * 0.5f);
	if (x + w < 0.0f || x - w > 400.0f || y + h < 0.0f || y - h > 240.0f)
		return;
	const C2D_DrawParams params = { { x, y, w, h }, { w * 0.5f, h * 0.5f }, depth, 0.0f };
	C2D_DrawImage(frame.image, &params, &tint);
}

} // namespace

bool updateWarning(int ticks)
{
	if (ticks == FIRST_PULSE || ticks == SECOND_PULSE || ticks == THIRD_PULSE)
		audioPlaySfx(SFX_WARNING);
	return ticks >= WARNING_TICKS;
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

void drawWarning(int ticks, float x, float y, float width, float height, WarningFrameAt frameAt)
{
	constexpr int KEYS[] = { 0, FIRST_PULSE, 54, SECOND_PULSE, 138, THIRD_PULSE, 228 };
	constexpr float ALPHA[] = { 0.86f, 0.86f, 0.20f, 0.86f, 0.20f, 0.86f, 0.0f };
	constexpr float SHADOW_ALPHA[] = { 0.72f, 0.72f, 0.39f, 0.72f, 0.39f, 0.72f, 0.0f };
	constexpr int FRAME_KEYS[] = { 0, 2, 4, 6, 8, 10, 12, 197, 200, 202, 204, 206, 208 };
	if (ticks >= KEYS[6])
		return;
	int key = 0;
	while (ticks >= KEYS[key + 1])
		++key;
	const float t = (float)(ticks - KEYS[key]) / (KEYS[key + 1] - KEYS[key]);
	const float alpha = ALPHA[key] + (ALPHA[key + 1] - ALPHA[key]) * t;
	const float shadowAlpha = SHADOW_ALPHA[key] + (SHADOW_ALPHA[key + 1] - SHADOW_ALPHA[key]) * t;
	int frame = 0;
	while (frame < 12 && ticks >= FRAME_KEYS[frame + 1])
		++frame;
	const int shadow = ticks >= 14 ? 6 : ticks >= 4 ? (ticks - 2) / 2 : 0;
	const float cx = x + width * 0.5f + 1.0f;
	const float cy = y + height * 0.5f - 5.0f;
	C2D_DrawRectSolid(x, y, 0.3f, width, height, C2D_Color32(140, 12, 12, (u8)(alpha * 49.0f)));
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, (u8)(shadowAlpha * 255.0f)), 1.0f);
	drawWarningFrame(frameAt(shadow), cx + 1.0f, cy + 1.0f, 0.31f, tint);
	C2D_AlphaImageTint(&tint, alpha);
	drawWarningFrame(frameAt(frame <= 6 ? frame : 12 - frame), cx, cy, 0.32f, tint);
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
