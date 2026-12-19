#pragma once

#include "collision_rect.h"

namespace water {

struct Zone
{
	collision::Rect surface; // World-space band that the player overlaps while wading.
	float bottom;             // World-space Y of the lower boundary.
	float fallScale;          // Scales gravity, terminal fall speed and wall-slide speed.
};

struct Contact
{
	const Zone* surface;
	const Zone* submerged;
};

// Zones are borrowed and must remain valid until clear() or the next reset().
void reset(const Zone* zones, unsigned count, const Player& player);
void clear();
void beginFrame(const Player& player, bool worldFrozen);
void adjustFall(Player& player, float dt, bool wasOnGround);
void update(Player& player);
Contact contact();
bool suppressesSmoke();

} // namespace water
