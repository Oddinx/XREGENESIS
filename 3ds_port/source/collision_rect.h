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
	return { player.x - half, player.y - playerBodyHeight(player), player.x + half, player.y };
}

inline bool playerBodyOverlaps(const Player& player, const Rect& area)
{
	// Godot disables the upper rectangle during a dash and keeps the leg polygon.
	constexpr float LEG_HEIGHT = 16.0f;
	const float bodyHeight = player.dashing && !player.dashJump ? LEG_HEIGHT : playerBodyHeight(player);
	if (area.top >= player.y || area.bottom <= player.y - bodyHeight)
		return false;

	// The leg polygon widens toward the top, so use the highest point inside the area.
	const float height = player.y - area.top;
	float half = PLAYER_HITBOX_WIDTH * 0.5f;
	if (height < 1.0f)
		half = 4.0f * height;
	else if (height < 3.0f)
		half = 4.0f + (height - 1.0f);
	else if (height < 5.0f)
		half = 6.0f + (height - 3.0f) * 0.5f;
	return player.x - half < area.right && player.x + half > area.left;
}

} // namespace collision
