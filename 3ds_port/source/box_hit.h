#pragma once

// The one-shot damageTimer on box.tscn and both large box scenes runs for 0.1 s.
inline void startBoxHitFlash(int& ticks)
{
	if (ticks == 0)
		ticks = 6;
}
