#include "boss_swamp.h"
#include "boss_swamp_internal.h"

#include <math.h>

#include "audio.h"

namespace swamp::boss {
namespace {

// Keyframes from swamp_boss_intro.tscn, in 60 Hz ticks.
constexpr int STARS = 86;
constexpr int MUSIC = 108;
constexpr int SILHOUETTE = 202;
constexpr int BANNER_BEGIN = 220;
constexpr int BANNER_OVERSHOOT = 248;
constexpr int BANNER_REST = 252;
constexpr int REVEAL = 364;
constexpr int NAME = 392;
constexpr int END = 540;
int titleTick;
SpriteAnim titlePose;

float ramp(int start, int end)
{
	return fminf(fmaxf((float)(titleTick - start) / (float)(end - start), 0.0f), 1.0f);
}

void art(int rect, float x, float y, float alpha = 1.0f)
{
	const C2D_Image image = bossImage(rect);
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, alpha);
	C2D_DrawImageAt(image, roundf(x - image.subtex->width * 0.5f),
	                roundf(y - image.subtex->height * 0.5f), 0.3f, &tint);
}

} // namespace

void startTitle()
{
	titleTick = 1;
	titlePose = { SB_TITLE_IDLE, 0, 0 };
	audioSetBgm(-1);
}

void clearTitle()
{
	titleTick = 0;
}

bool titleActive()
{
	return titleTick > 0;
}

void updateTitle(uint32_t down)
{
	++titleTick;
	if ((down & (KEY_A | KEY_B)) || titleTick >= END)
	{
		clearTitle();
		audioSetBgm(11);
		return;
	}
	switch (titleTick)
	{
		case MUSIC: audioSetBgm(9); break;
		case 162: case 170: case 190: case 200: audioPlaySfx(SFX_UPGRADE_BOLT); break;
		case BANNER_REST: audioPlaySfx(SFX_BIG_HIT); break;
		case REVEAL: animPlay(titlePose, SB_TITLE_REVEAL); break;
	}
	if (advance(titlePose))
		animPlay(titlePose, SB_TITLE_IDLE);
}

void drawTitle(float x, float y, float width, float height)
{
	const float cx = x + width * 0.5f;
	const float cy = y + height * 0.5f;
	C2D_DrawRectSolid(x, y, 0.3f, width, height, C2D_Color32(12, 8, 23, 255));
	if (titleTick >= STARS)
	{
		for (int i = 0; i < 32; ++i)
		{
			const float sx = x + (i * 137 + 3 * (titleTick - STARS)) % (int)width;
			const float sy = y + (i * 59) % (int)height;
			const u32 color = C2D_Color32(190, 162, 255, 52 + (i % 4) * 27);
			C2D_DrawLine(sx, sy, color, sx + 1.0f + (i % 3), sy, color, 1.0f, 0.3f);
		}
	}
	if (titleTick >= BANNER_BEGIN)
	{
		const float travel = ramp(BANNER_BEGIN, BANNER_OVERSHOOT);
		const float rest = ramp(BANNER_OVERSHOOT, BANNER_REST);
		art(SB_TITLE_BAR_RECT, cx, cy + 133.0f - 153.55f * travel + 20.55f * rest);
		art(SB_TITLE_TRIANGLE_RECT, cx, cy - 162.76f + 203.021f * travel - 29.211f * rest);
	}
	if (titleTick >= BANNER_REST)
		art(SB_TITLE_SIGMA_RECT, cx - 6.0f, cy - 28.0f, 0.784f * ramp(BANNER_REST, 268));
	if (titleTick >= SILHOUETTE)
	{
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, 255), 1.0f - ramp(270, 294));
		drawSprite(titlePose, cx - 3.0f, cy - 16.0f, false, &tint, 0.0f, 1.0f, 0.31f);
	}
	if (titleTick >= NAME)
		art(SB_TITLE_NAME_RECT, cx + 1.0f, cy + 78.0f, ramp(NAME, 412));
}

} // namespace swamp::boss
