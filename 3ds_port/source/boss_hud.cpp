#include "boss_hud.h"

#include <math.h>

#include "audio.h"
#include "boss_warning_data.h"
#include "tex_loader.h"

namespace bossHud {
namespace {

constexpr int WARNING_TICKS = 236;
constexpr int FIRST_PULSE = 12;
constexpr int SECOND_PULSE = 94;
constexpr int THIRD_PULSE = 180;
constexpr int BAR_FILL_TICKS = 154; // One pip per 0.04 s.
constexpr int FIGHT_MUSIC_LEAD = 66;
constexpr int PIPS_PER_LAYER = 32;
constexpr int WARNING_FRAME_COUNT = sizeof(bossWarningFrames) / sizeof(*bossWarningFrames);
constexpr int LAST_WARNING_FRAME = WARNING_FRAME_COUNT - 1;
C3D_Tex s_warningTexture;
Tex3DS_SubTexture s_warningRects[WARNING_FRAME_COUNT];

int warningFrameIndex(int ticks)
{
	constexpr int FRAME_KEYS[] = { 0, 2, 4, 6, 8, 10, 12, 197, 200, 202, 204, 206, 208 };
	constexpr int LAST_KEY = sizeof(FRAME_KEYS) / sizeof(*FRAME_KEYS) - 1;
	static_assert(LAST_KEY == 2 * LAST_WARNING_FRAME, "Warning reveal and erase must match the atlas");
	int frame = 0;
	while (frame < LAST_KEY && ticks >= FRAME_KEYS[frame + 1])
		++frame;
	return frame <= LAST_WARNING_FRAME ? frame : LAST_KEY - frame;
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

void drawWarning(int ticks, float x, float y, float width, float height)
{
	// The face and the offset shadow have separate opacity tracks in warning_label.tscn.
	constexpr int KEYS[] = { 0, FIRST_PULSE, 54, SECOND_PULSE, 138, THIRD_PULSE, 228 };
	constexpr int FACE_ALPHA[] = { 220, 220, 50, 220, 50, 220, 0 };
	constexpr int SHADOW_ALPHA[] = { 183, 183, 100, 183, 100, 183, 0 };
	if (!s_warningTexture.data || ticks < 0 || ticks >= KEYS[6])
		return;
	int key = 0;
	while (ticks >= KEYS[key + 1])
		++key;
	const float t = (float)(ticks - KEYS[key]) / (KEYS[key + 1] - KEYS[key]);
	const auto opacity = [key, t](const int* values) {
		return (u8)roundf(values[key] + (values[key + 1] - values[key]) * t);
	};
	const u8 alpha = opacity(FACE_ALPHA);
	const int shadow = ticks >= 14 ? LAST_WARNING_FRAME : ticks >= 4 ? (ticks - 2) / 2 : 0;
	const float cx = x + width * 0.5f + 1.0f;
	const float cy = y + height * 0.5f - 5.0f;
	C2D_DrawRectSolid(x, y, 0.3f, width, height, C2D_Color32(140, 12, 12, alpha * 49 / 255));
	C2D_SetTintMode(C2D_TintSolid);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, opacity(SHADOW_ALPHA)), 1.0f);
	drawWarningCel(shadow, cx + 1.0f, cy + 1.0f, 0.31f, tint);
	C2D_PlainImageTint(&tint, C2D_Color32(255, 255, 255, alpha), 0.0f);
	drawWarningCel(warningFrameIndex(ticks), cx, cy, 0.32f, tint);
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
