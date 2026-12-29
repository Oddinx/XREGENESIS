/* Per-kind prop behavior: bridges, the lift, boss doors, destructibles and the intro wall,
 * plus the Buster hooks and the door control of X. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "boss_beeblader_data.h"
#include "box_hit.h"
#include "camera.h"
#include "fire_entities.h"
#include "intro_props.h"
#include "pickups.h"
#include "props.h"
#include "props_internal.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

namespace propsys {

bool s_motorLooping;
BossDoorCrossing s_doorCrossing;

namespace {

constexpr int DOOR_CLOSE_SFX_X = 8568; // Only the second door (DoorType.SECOND) plays the close sound.

} // namespace

bool bridgeSupport(const Prop& center, int direction)
{
	float edge = center.placement->x + 13.0f * direction;
	Bounds box = { fminf(edge, edge + 15.0f * direction), center.y - 19.0f,
	               fmaxf(edge, edge + 15.0f * direction), center.y - 18.0f };
	uint32_t mask = slotsAt((int)box.left) | slotsAt((int)box.right);
	while (mask)
	{
		const Prop& prop = s_props[popSlot(mask)];
		if (&prop == &center || !solid(prop) || !shortBridge(kind(prop)))
			continue;
		Bounds other = propBounds(prop);
		if (box.left < other.right && box.right > other.left &&
		    box.top < other.bottom && box.bottom > other.top)
			return true;
	}
	return false;
}

void updateBridge(Prop& prop, const Player& player, float dt)
{
	float x = prop.placement->x;
	if (prop.fallingTicks)
	{
		prop.vy += kind(prop) == PROP_BRIDGE_RIGHT ? 5.0f : 4.0f;
		prop.y += prop.vy * dt;
		if (prop.y - prop.placement->y > 1000.0f)
			prop.placement = nullptr;
		return;
	}
	if (prop.timer)
	{
		--prop.timer;
		if (prop.timer == 6)
			smoke(x - 9.0f, prop.y + 14.0f, 1);
		if (prop.timer == 0)
		{
			prop.fallingTicks = 1;
			prop.saved->removed = true;
			audioPlaySfx(SFX_ENEMY_EXPLOSION);
		}
		return;
	}
	bool unsupported = kind(prop) == PROP_BRIDGE_CENTER && prop.age > 180 &&
	                   !bridgeSupport(prop, -1) && !bridgeSupport(prop, 1);
	if (unsupported || (player.vy >= 0.0f && playerOnDeck(player, propBounds(prop), 5.0f)))
	{
		prop.timer = BRIDGE_BREAK_TICKS;
		smoke(x - 8.0f, prop.y + 5.0f, 0);
		smoke(x - 4.0f, prop.y + 26.0f, 1);
		debris(BRIDGE_DEBRIS, x - 6.0f, prop.y + 13.0f);
	}
}

float bridgeScatter(float radius)
{
	s_bridgeRandom = s_bridgeRandom * 1664525u + 1013904223u;
	return radius * (2.0f * (s_bridgeRandom >> 16) / 65535.0f - 1.0f);
}

void destroyLongBridge(Prop& prop)
{
	const float x = prop.placement->x;
	const float y = prop.y;
	for (int i = 0; i < 16; ++i)
	{
		const float dx = bridgeScatter(135.0f), dy = bridgeScatter(30.0f);
		vfxSpawnExplosion(x + dx, y + dy - 30.0f, i & 1);
	}
	for (int i = 0; i < 24; ++i)
	{
		const float dx = bridgeScatter(135.0f), dy = bridgeScatter(30.0f);
		vfxSpawnDebris(BRIDGE_DEBRIS[i % 3], x + dx, y + dy, i % 3 == 1 ? 1 : -1, DEBRIS_PROPS);
	}
	constexpr int offsets[] = { -110, 110, -60, 60 };
	for (int offset : offsets)
		vfxSpawnDebris(BEE_BIG_BRIDGE_DEBRIS, x + offset, y + (offset < 0 ? 5.0f : -5.0f),
		               offset < 0 ? -1 : 1, DEBRIS_BEE_BLADER);
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	prop.saved->removed = true;
	prop.placement = nullptr;
	s_beeBridgeFalling = false;
}

void updateLongBridge(Prop& prop, float dt)
{
	if (!prop.fallingTicks)
		return;
	const float x = prop.placement->x;
	prop.prevTopY = prop.currTopY;
	const float nextY = prop.y + prop.vy * dt;
	// BridgePartLong's downward ray hits the tile map 30 px below its origin.
	if (stageColumnSolid((int)x, (int)floorf(prop.y), (int)floorf(nextY + 30.0f) + 1))
	{
		destroyLongBridge(prop);
		return;
	}
	prop.y = nextY;
	prop.currTopY = propBounds(prop).top;
	prop.vy += LONG_BRIDGE_GRAVITY * dt;
	if (prop.fallingTicks++ % LONG_BRIDGE_SMOKE_TICKS == 0)
	{
		smoke(x + 135.0f, prop.y + bridgeScatter(25.0f), 0);
		smoke(x - 135.0f, prop.y + bridgeScatter(25.0f), 1);
	}
}

void updateLift(Prop& prop, const Player& player, bool up, bool down, float dt)
{
	const PropPlacement& placement = *prop.placement;
	Bounds box = propBounds(prop);
	prop.prevTopY = box.top;
	if (!prop.moving && playerOnDeck(player, box, 2.0f) &&
	    ((up && !prop.saved->upper) || (down && prop.saved->upper)))
	{
		prop.moving = true;
		prop.saved->upper = up && !prop.saved->upper;
		prop.saved->hintSeen = true;
		prop.liftStart = prop.y;
		play(prop, PROP_LIFT_MOVING);
		audioPlaySfx(SFX_MOTOR_START);
		s_motorLooping = false;
	}
	if (prop.moving)
	{
		float target = (float)(placement.y - (prop.saved->upper ? placement.travel : 0));
		float remaining = fabsf(target - prop.y);
		float gain = fminf(fabsf(prop.y - prop.liftStart) / 48.0f, 1.0f);
		float brake = fminf(remaining / 48.0f, 1.0f);
		float factor = fminf(0.25f + 0.75f * powf(gain, 0.35f), 0.15f + 0.85f * brake * brake);
		prop.y += copysignf(fminf(remaining, 180.0f * factor * dt), target - prop.y);
		if (remaining >= 48.0f && !s_motorLooping && fabsf(prop.y - prop.liftStart) > 24.0f)
		{
			s_motorLooping = true;
			audioSetLoop(SFX_MOTOR_LOOP, true);
		}
		else if (remaining < 48.0f && s_motorLooping)
		{
			s_motorLooping = false;
			audioSetLoop(SFX_MOTOR_LOOP, false);
			audioPlaySfx(SFX_MOTOR_STOP);
		}
		if (fabsf(target - prop.y) < 0.001f)
		{
			prop.y = target;
			prop.moving = false;
			play(prop, PROP_LIFT_IDLE);
		}
		else if (prop.age % 24 == 0)
			smoke(placement.x + 20.0f, prop.y + 14.0f, 0);
	}
	prop.currTopY = propBounds(prop).top;
	advance(prop);
}

void updateDoor(Prop& prop, const Player& player)
{
	const Bounds box = propBounds(prop);
	const float x = prop.placement->x;
	// The Intro shutters share one crossing even as props stream in and out.
	constexpr int crossingId = 0;
	const BossDoorDef door = {
		crossingId, x, { x - DOOR_TRIGGER_X, box.top, x + DOOR_TRIGGER_X, box.bottom },
		prop.placement->x == DOOR_CLOSE_SFX_X,
	};
	s_doorCrossing.update(door, player, prop.doorOpen, prop.saved->doorPassed, prop.frame,
	                      [&prop](bool open) { play(prop, open ? PROP_DOOR_OPEN : PROP_DOOR_CLOSE); },
	                      [&prop] { advance(prop); });
}

void settle(Prop& prop, float dt)
{
	Bounds box = propBounds(prop);
	int x = prop.placement->x;
	int feet = (int)floorf(box.bottom);
	prop.vy = fminf(prop.vy + 700.0f * dt, 500.0f);
	int nextFeet = (int)floorf(box.bottom + prop.vy * dt);
	int floor = STAGE_NO_ROW;
	int columns[] = { x - 8, x, x + 8 };
	for (int column : columns)
	{
		int from = feet;
		while (from > feet - 12 && stageSolidPixel(column, from - 1))
			--from;
		if (stageColumnSolid(column, from, nextFeet + 1))
		{
			int row = stageColumnFloor(column, from);
			if (row < floor && !stageSolidPixel(column, row - 1))
				floor = row;
		}
	}
	if (floor != STAGE_NO_ROW)
	{
		prop.y += floor - box.bottom;
		prop.vy = 0.0f;
	}
	else
		prop.y += prop.vy * dt;
}

static void boxDebris(float x, float y, bool large)
{
	// _create_broken_parts in box.gd and large_box.gd uses these offsets and directions.
	constexpr int offsets[][2] = { {10, 5}, {5, -10}, {15, -15}, {10, 0}, {3, -20}, {14, -5} };
	constexpr int largeParts[] = { 0, 1, 2, 0, 4, 3 };
	for (int i = 0; i < 6; ++i)
	{
		const int sprite = large ? LARGE_BOX_DEBRIS[largeParts[i]] : BOX_DEBRIS[i];
		vfxSpawnDebris(sprite, x + offsets[i][0], y + offsets[i][1], i % 2 ? -1 : 1, DEBRIS_PROPS);
	}
}

void beginDestruction(Prop& prop)
{
	PropKind type = kind(prop);
	prop.saved->hp = 0;
	prop.saved->removed = true;
	if (type == PROP_LARGE_BOX)
		startBoxHitFlash(prop.flash);
	else
		prop.flash = type == PROP_CAR ? 18 : 6;
	float x = prop.placement->x;
	if (type == PROP_BOX)
		explosion(x - 15.0f, prop.y + 30.0f);
	else
		explosion(x - 5.0f, prop.y + 5.0f);
	if (type == PROP_CAR || type == PROP_LARGE_BOX)
	{
		prop.timer = type == PROP_CAR ? 36 : 12;
		if (type == PROP_LARGE_BOX)
			boxDebris(x - 5.0f, prop.y + 5.0f, true);
	}
	else
	{
		if (type == PROP_BOX)
		{
			boxDebris(x - 15.0f, prop.y + 30.0f, false);
			pickupsTryDrop(x, prop.y, true);
		}
		else
			debris(RACK_DEBRIS, x, prop.y);
		prop.placement = nullptr;
	}
}

void updateDestructible(Prop& prop, float dt)
{
	PropKind type = kind(prop);
	float x = prop.placement->x;
	if (prop.saved->removed)
	{
		if (--prop.timer == 0)
		{
			explosion(x - 15.0f, prop.y + 30.0f);
			if (type == PROP_CAR)
				debris(CAR_DEBRIS, x, prop.y + 10.0f);
			else
				boxDebris(x - 15.0f, prop.y + 30.0f, true);
			pickupsTryDrop(x, prop.y, true);
			prop.placement = nullptr;
		}
		else if (type == PROP_CAR && prop.timer % 12 == 0)
		{
			float side = prop.timer == 24 ? -1.0f : 1.0f;
			explosion(x + side * 12.0f, prop.y + 24.0f);
		}
		return;
	}

	if (type != PROP_SERVER_RACK)
		settle(prop, dt);
	if (type == PROP_LARGE_BOX || type == PROP_SERVER_RACK)
		advance(prop);
	if (type == PROP_CAR && prop.saved->hp < 6 && ++prop.timer >= 30)
	{
		prop.timer = 0;
		smoke(x - 10.0f, prop.y + 8.0f, 0);
		if (prop.saved->hp <= 2)
			smoke(x - 28.0f, prop.y + 22.0f, 1);
	}
}

bool withinIntroBreakRadius(float x, float y, float propX, float propY)
{
	float dx = x - propX;
	float dy = y - propY;
	return dx * dx + dy * dy < INTRO_BREAK_RADIUS * INTRO_BREAK_RADIUS;
}

void breakIntroWall(Prop& prop)
{
	explosion(prop.placement->x, prop.y);
	vfxSpawnExplosion(prop.placement->x - 5.0f, prop.y - 25.0f);
	vfxSpawnExplosion(prop.placement->x + 5.0f, prop.y + 25.0f);
	debris(WALL_DEBRIS, prop.placement->x, prop.y);
	prop.saved->removed = true;
	prop.placement = nullptr;
}

void updateLeftIntroWall(Prop& prop, const Player& player)
{
	if (prop.placement->reversed || player.hp <= 0 ||
	    !withinIntroBreakRadius(player.x, player.y, prop.placement->x, prop.y))
		return;
	float x = prop.placement->x;
	float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
	bool rayHits = player.x + halfW >= x && player.x - halfW <= x + 150.0f &&
	               player.y >= prop.y && player.y - PLAYER_HITBOX_HEIGHT <= prop.y;
	Bounds contact = propBounds(prop);
	// Cover the one-pixel gap left by the port's integer side collision.
	contact.left -= 1.0f;
	contact.right += 1.0f;
	if (rayHits || overlapsPlayer(player, contact))
		breakIntroWall(prop);
}

void breakStartingProps(const Player& player)
{
	// Godot measures from the player node, which is offset from the collision box.
	const float originX = player.x - PLAYER_GODOT_X_OFFSET;
	for (int i = 0; i < PROP_PLACEMENT_COUNT; ++i)
	{
		const PropPlacement& placement = propPlacements[i];
		PlacementState& state = s_state[i];
		bool wall = placement.kind == PROP_INTRO_WALL;
		bool crate = placement.kind == PROP_BOX || placement.kind == PROP_LARGE_BOX;
		if (state.removed || !(wall || crate) ||
		    !withinIntroBreakRadius(originX, player.y, placement.x, placement.y))
			continue;

		Prop offscreen{};
		offscreen.placement = &placement;
		offscreen.saved = &state;
		offscreen.y = placement.y;
		Prop* target = &offscreen;
		for (Prop& prop : s_props)
		{
			// The placement table has a copy in each translation unit. The live state is shared.
			if (prop.saved == &state && prop.placement)
			{
				target = &prop;
				break;
			}
		}
		if (wall)
			breakIntroWall(*target);
		else
			beginDestruction(*target);
	}
}

} // namespace propsys

using namespace propsys;

void propsTraceBuster(BusterSweep& sweep)
{
	uint32_t mask = slotsAcross(fminf(sweep.fromX, sweep.toX) - sweep.halfW,
	                            fmaxf(sweep.fromX, sweep.toX) + sweep.halfW);
	while (mask)
	{
		int i = popSlot(mask);
		const Prop& prop = s_props[i];
		float x = prop.placement->x;
		// X's shots pass through the boss doors.
		if (kind(prop) == PROP_DOOR)
			continue;
		bool armor = kind(prop) == PROP_INTRO_WALL;
		if (!armor && !prop.saved->hp)
			continue;
		Bounds box = propBounds(prop);
		switch (kind(prop))
		{
			case PROP_CAR:
			{
				float dy = fmaxf(0.0f, fabsf(sweep.y - (prop.y + 1.0f)) - sweep.halfH);
				if (dy >= 15.0f)
					continue;
				float halfW = 11.0f + sqrtf(225.0f - dy * dy);
				box = { x + 7.0f - halfW, prop.y - 14.0f, x + 7.0f + halfW, prop.y + 16.0f };
				break;
			}
			case PROP_BOX: box = { x - 15.5f, prop.y - 18.0f, x + 16.0f, prop.y + 15.5f }; break;
			case PROP_LARGE_BOX: box = { x - 23.0f, prop.y - 26.0f, x + 23.0f, prop.y + 23.0f }; break;
			case PROP_SERVER_RACK: box = { x - 11.75f, prop.y - 9.75f, x + 10.0f, prop.y + 16.0f }; break;
			default: break;
		}
		sweep.test(box.left, box.top, box.right, box.bottom, BUSTER_PROP, i, armor);
	}
}

int propsBusterHp(int index)
{
	return s_props[index].saved->hp;
}

void propsApplyBuster(int index, int damage, WeaponId weapon)
{
	/* Props take the damage of the shot whatever weapon fired it. */
	(void)weapon;
	Prop& prop = s_props[index];
	PlacementState& state = *prop.saved;
	if (damage < state.hp)
	{
		const PropKind type = kind(prop);
		if (type == PROP_BOX || type == PROP_LARGE_BOX)
			startBoxHitFlash(prop.flash);
		else
			prop.flash = type == PROP_CAR ? 18 : 6;
		state.hp -= damage;
		audioPlaySfx(SFX_ENEMY_HIT);
		return;
	}

	beginDestruction(prop);
	rebuildBuckets();
}

bool propsDoorActive(int* direction, bool* walking)
{
	return s_doorCrossing.active(direction, walking);
}

bool propsOverrideInput(PlayerInput& input)
{
	int direction;
	bool walking;
	if (!propsDoorActive(&direction, &walking))
		return false;
	input = {};
	input.left = direction < 0;
	input.right = direction > 0;
	return true;
}
