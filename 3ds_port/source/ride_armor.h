#pragma once

#include <citro2d.h>

#include "player.h"

namespace rideArmor {

constexpr int PUNCH_HIT_WORDS = 3;

struct StageHooks
{
	bool (*doorActive)(int* direction, bool* walking);
	void (*damage)(Player*);
	void (*punch)(float left, float top, float right, float bottom, uint32_t* hits, int damage);
	C2D_Image (*litFrame)(int step, bool flip);
};

void bindStage(const StageHooks* hooks);

}

namespace snow::enemies {

void rideReset();

}
