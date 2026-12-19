#pragma once

#include <citro2d.h>

// BossBase hit visuals. Pass the boss's remaining and initial invulnerability ticks.
// Call for a living boss in combat. The returned tint uses the caller's storage.
const C2D_ImageTint* bossHitTint(C2D_ImageTint& tint, int remainingTicks, int durationTicks,
                                u32 flashColor, bool weakness = false, float flashStrength = 0.60f);
