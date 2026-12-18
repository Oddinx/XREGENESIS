#pragma once

#include <stddef.h>

#include "collision_rect.h"

struct Ladder
{
	float x, y; // Scene origin. Ladder art can live in the tilemap.
	collision::Rect climb, top, above, enemyTop;
};

enum LadderPose { LADDER_CLIMB, LADDER_START, LADDER_TOP_DOWN, LADDER_TOP_UP };

void ladderBind(const Ladder* ladders, size_t count, bool grabWhileHeld = false);
bool ladderUpdate(Player& player, const PlayerInput& input, float dt);
int ladderSupportRow(const Player& player, int best);
int ladderEnemySupportRow(float left, float right, int from, int to, int best);
