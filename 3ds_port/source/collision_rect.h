#pragma once

#include "player.h"

namespace collision {

struct Rect
{
	float left, top, right, bottom;
};

inline bool overlap(const Rect& a, const Rect& b)
{
	return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

inline Rect playerRect(const Player& player)
{
	const float half = PLAYER_HITBOX_WIDTH * 0.5f;
	return { player.x - half, player.y - PLAYER_HITBOX_HEIGHT, player.x + half, player.y };
}

} // namespace collision
