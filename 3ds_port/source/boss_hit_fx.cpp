#include "boss_hit_fx.h"

namespace {

constexpr float IFRAME_ALPHA = 0.55f;
constexpr int FLICKER_TICKS = 3;        // BossBase IFRAME_FLICKER_INTERVAL = 0.05 s.
constexpr int HIT_FLASH_TICKS = 12;     // modTimer = 0.2 s.
constexpr int WEAKNESS_FLASH_TICKS = 5; // weaknessHitTimer = 0.08 s, rounded to 60 Hz.

} // namespace

const C2D_ImageTint* bossHitTint(C2D_ImageTint& tint, int remainingTicks, int durationTicks,
                                u32 flashColor, bool weakness, float flashStrength)
{
	if (remainingTicks <= 0)
		return nullptr;

	const int elapsed = durationTicks - remainingTicks;
	const bool dim = (elapsed / FLICKER_TICKS) % 2 == 0;
	const bool flash = weakness ? (elapsed / WEAKNESS_FLASH_TICKS) % 2 == 0 : elapsed < HIT_FLASH_TICKS;
	const float opacity = dim ? IFRAME_ALPHA : 1.0f;
	if (flash)
	{
		const u32 color = (flashColor & 0x00FFFFFFu) | (u32(C2D_FloatToU8(opacity)) << 24);
		C2D_PlainImageTint(&tint, color, flashStrength);
	}
	else if (dim)
		C2D_AlphaImageTint(&tint, opacity);
	else
		return nullptr;
	return &tint;
}
