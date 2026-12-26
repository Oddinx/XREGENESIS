#pragma once

#include "collision_rect.h"

namespace water {

struct Zone
{
	collision::Rect surface; // World-space band that the player overlaps while wading.
	collision::Rect basin;   // Submerged bounds, which can differ from the splash sensor.
	float fallScale;         // Scales gravity, terminal fall speed and wall-slide speed.

	constexpr Zone(collision::Rect surface, collision::Rect basin, float fallScale)
		: surface(surface), basin(basin), fallScale(fallScale) {}

	constexpr Zone(collision::Rect surface, float bottom, float fallScale)
		: Zone(surface, { surface.left, surface.bottom, surface.right, bottom }, fallScale) {}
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
bool containsPoint(float x, float y);
// Godot's vertical rays detect entry into the WaterLine area, ignoring origins inside it.
bool surfaceRayHits(float x, float fromY, float toY);

} // namespace water
