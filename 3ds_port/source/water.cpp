#include "water.h"

#include <math.h>

namespace water {
namespace {

struct WaterState
{
	const Zone* zones;
	unsigned zoneCount;
	Contact contact;
	float previousVy;
	bool frozen;
};

WaterState s_water;

Contact findContact(const Player& player)
{
	Contact result = {};
	const collision::Rect body = collision::playerRect(player);
	for (unsigned i = 0; i < s_water.zoneCount; ++i)
	{
		const Zone& zone = s_water.zones[i];
		const collision::Rect& surface = zone.surface;
		const collision::Rect& basin = zone.basin;
		if (!result.surface && collision::overlap(body, surface))
			result.surface = &zone;

		// Submerge after the head clears the band. On ascent, stay submerged
		// until the feet clear it, as in Godot's AboveLine and BelowLine signals.
		const bool belowSurface = s_water.contact.submerged == &zone
		                          ? body.bottom > surface.top : body.top >= basin.top;
		if (belowSurface && body.top < basin.bottom && body.right > basin.left && body.left < basin.right)
		{
			// Keep the current zone while it still overlaps to avoid a false re-entry.
			if (!result.submerged || s_water.contact.submerged == &zone)
				result.submerged = &zone;
		}
	}
	return result;
}

} // namespace

void reset(const Zone* zones, unsigned count, const Player& player)
{
	clear();
	s_water.zones = zones;
	s_water.zoneCount = count;
	s_water.contact = findContact(player);
	s_water.previousVy = player.vy;
}

void clear()
{
	s_water = {};
}

void beginFrame(const Player& player, bool worldFrozen)
{
	s_water.frozen = worldFrozen;
	s_water.previousVy = player.vy;
}

void adjustFall(Player& player, float dt, bool wasOnGround)
{
	const Zone* zone = s_water.contact.submerged;
	if (!zone || s_water.frozen || player.ladder || wasOnGround || player.dashing || player.wallJumpWait)
		return;

	if (player.wallSliding)
		player.vy = fminf(player.vy, PLAYER_WALLDRAG_SPEED * zone->fallScale);
	else if (player.vy == fminf(s_water.previousVy + PLAYER_GRAVITY * dt, PLAYER_MAX_FALL_SPEED))
	{
		// Replace the gravity step if a jump or jump release did not set a new velocity.
		player.vy = fminf(s_water.previousVy + PLAYER_GRAVITY * dt * zone->fallScale,
		                  PLAYER_MAX_FALL_SPEED * zone->fallScale);
	}
}

void update(Player& player)
{
	if (s_water.frozen)
		return;

	const Zone* previous = s_water.contact.submerged;
	s_water.contact = player.hp > 0 ? findContact(player) : Contact{};
	const Zone* current = s_water.contact.submerged;
	if (current && current != previous)
		player.vy = fminf(player.vy, PLAYER_MAX_FALL_SPEED * current->fallScale);
}

Contact contact()
{
	return s_water.contact;
}

bool suppressesSmoke()
{
	return s_water.contact.submerged || s_water.contact.surface;
}

bool containsPoint(float x, float y)
{
	for (unsigned i = 0; i < s_water.zoneCount; ++i)
	{
		const auto& basin = s_water.zones[i].basin;
		if (x >= basin.left && x < basin.right && y >= basin.top && y < basin.bottom)
			return true;
	}
	return false;
}

bool surfaceRayHits(float x, float fromY, float toY)
{
	for (unsigned i = 0; i < s_water.zoneCount; ++i)
	{
		const auto& band = s_water.zones[i].surface;
		if (x >= band.left && x <= band.right &&
		    ((fromY < band.top && toY >= band.top) || (fromY > band.bottom && toY <= band.bottom)))
			return true;
	}
	return false;
}

} // namespace water
