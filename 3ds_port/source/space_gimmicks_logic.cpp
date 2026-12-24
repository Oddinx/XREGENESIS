#include "space_gimmicks.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "box_hit.h"
#include "camera.h"
#include "collision_rect.h"
#include "game_view.h"
#include "pickups.h"
#include "space_enemies.h"
#include "space_gimmicks_internal.h"
#include "stage.h"

namespace space { namespace gimmicks {

Elevator elevators[LIFT_COUNT];
Box boxes[BOX_COUNT];
int wallHp[WALL_COUNT];
bool brokenFloors[FLOOR_COUNT], brokenGlass[GLASS_COUNT];

namespace {

using collision::Rect;
constexpr float SOLID_MARGIN = 64.0f;
constexpr float BOX_UPDATE_MARGIN = 224.0f;
constexpr float CONVEYOR_SPEED = 183.0f * 0.5f; // player.gd _pushForce().
constexpr float BOX_GRAVITY = 980.0f, BOX_MAX_FALL = 600.0f;
constexpr int BOX_HP = 8, WALL_HP = 4, WALL_SNOW_DAMAGE = 4;
constexpr int BOX_FUSE_TICKS = 12; // LargeBox/ExplosionTimer1.
constexpr int SHOCK_DAMAGE = 3, GLASS_DAMAGE = 99; // damage.gd, normal difficulty.
constexpr float HAZARD_SOURCE_X = 99999.0f;

Rect s_solids[LIFT_COUNT + BOX_COUNT + WALL_COUNT + FLOOR_COUNT];
StageDeck s_decks[LIFT_COUNT];
int s_boxOrder[BOX_COUNT];
Rect s_vicinity;
bool s_worldFrozen;
unsigned s_smokeSeed = 0xe135def3u;

static_assert(BOX_COUNT + WALL_COUNT + FLOOR_COUNT <= DESERT_SHOT_HIT_WORDS * 32, "Space shot hit mask");

Rect moved(Rect rect, float dx, float dy)
{
	return { rect.left + dx, rect.top + dy, rect.right + dx, rect.bottom + dy };
}

Rect pixels(Rect rect)
{
	return { ceilf(rect.left - 0.5f), ceilf(rect.top - 0.5f),
	         ceilf(rect.right - 0.5f), ceilf(rect.bottom - 0.5f) };
}

Rect vicinity(const Player& player)
{
	const Rect body = collision::playerRect(player);
	return { body.left - SOLID_MARGIN, body.top - SOLID_MARGIN,
	         body.right + SOLID_MARGIN, body.bottom + SOLID_MARGIN };
}

Rect liftBody(int i)
{
	return pixels(moved(elevatorSpawns[i].solid, elevatorSpawns[i].pos.x, elevators[i].y));
}

Rect boxBody(int i)
{
	return pixels(moved(boxSpawns[i].solid, 0, boxes[i].y - boxSpawns[i].pos.y));
}

void bindSolids()
{
	int count = 0;
	const auto append = [&count](Rect rect) {
		if (collision::overlap(rect, s_vicinity))
			s_solids[count++] = rect;
	};
	for (int i = 0; i < LIFT_COUNT; ++i)
		append(liftBody(i));
	for (int i = 0; i < BOX_COUNT; ++i)
		if (!boxes[i].gone)
			append(boxBody(i));
	for (int i = 0; i < WALL_COUNT; ++i)
		if (wallHp[i] > 0)
			append(pixels(wallSpawns[i].solid));
	for (int i = 0; i < FLOOR_COUNT; ++i)
		if (!brokenFloors[i])
			append(pixels(floorSpawns[i].solid));
	worldBindStageSolids(s_solids, count);
}

void emitLiftSmoke(float x, float y)
{
	static const int smoke = vfxFindAnim("battonBoneSmoke");
	static const float length = vfxAnimLength(smoke);
	s_smokeSeed = s_smokeSeed * 1664525u + 1013904223u;
	const unsigned side = (s_smokeSeed >> 16) % 3;
	if (side != 0)
		vfxSpawn(smoke, x - 20.0f, y + 3.0f, 0, 0, false, length);
	if (side != 1)
		vfxSpawn(smoke, x + 20.0f, y + 3.0f, 0, 0, true, length);
}

bool stepLift(int i, const Player& player, int& deckCount)
{
	Elevator& lift = elevators[i];
	const ElevatorSpawn& spawn = elevatorSpawns[i];
	const Rect area = moved(spawn.trigger, spawn.pos.x, lift.y);
	const bool touching = player.hp > 0 && collision::playerBodyOverlaps(player, area);
	if (touching && !lift.touching && spawn.hint && !lift.hintShown)
	{
		animPlay(lift.hint, spawn.startStop == 0 ? HINT_UP : HINT_DOWN);
		lift.hint.ticks = 0;
		lift.hint.frame = 0;
		audioPlaySfx(SFX_SPACE_LIFT_HINT);
	}
	lift.touching = touching;
	if (lift.lockTicks > 0)
		--lift.lockTicks;
	if (!lift.moving)
		return false;

	const Rect before = liftBody(i);
	const float delta = spawn.stops[lift.stop] - lift.y;
	const float remaining = fabsf(delta);
	const float traveled = fabsf(lift.y - lift.startY);
	const float accel = spawn.acceleration > 0 ? fminf(traveled / spawn.acceleration, 1.0f) : 1.0f;
	const float brake = spawn.deceleration > 0 ? fminf(remaining / spawn.deceleration, 1.0f) : 1.0f;
	const float factor = fminf(0.25f + 0.75f * powf(accel, 0.35f), 0.15f + 0.85f * brake * brake);
	const float step = spawn.speed * factor * STEP_TIME;
	const bool audible = player.hp > 0 && fabsf(spawn.pos.x - player.x) < 192.0f && fabsf(lift.y - player.y) < 144.0f;
	if (lift.motorStart > 0)
		--lift.motorStart;
	if (brake < 1.0f && !lift.slowing)
	{
		lift.slowing = true;
		if (audible)
			audioPlaySfx(SFX_SPACE_LIFT_STOP);
	}
	if (remaining <= step)
	{
		lift.y = spawn.stops[lift.stop];
		lift.moving = false;
		animPlay(lift.anim, spawn.idle);
	}
	else
	{
		lift.y += copysignf(step, delta);
		if (--lift.smoke == 0)
		{
			lift.smoke = LIFT_SMOKE_TICKS;
			if (enemyNearView(spawn.pos.x, lift.y, 32.0f))
				emitLiftSmoke(spawn.pos.x, lift.y);
		}
	}
	const Rect after = liftBody(i);
	if (after.top != before.top && (collision::overlap(after, s_vicinity) || collision::overlap(before, s_vicinity)))
		s_decks[deckCount++] = { after.left, after.right, before.top, after.top };
	return audible && lift.moving && !lift.slowing && lift.motorStart == 0;
}

void pushOnConveyor(Player& player)
{
	if (!player.onGround || player.hp <= 0 || player.ladder || player.hurtTimer)
		return;
	const Rect body = collision::playerRect(player);
	for (const Conveyor& belt : conveyors)
	{
		if (!collision::overlap(body, belt.area))
			continue;
		const int dir = belt.direction;
		const float edge = dir > 0 ? body.right : body.left;
		const float target = edge + dir * CONVEYOR_SPEED * STEP_TIME;
		const int start = dir > 0 ? int(ceilf(edge)) : int(floorf(edge)) - 1;
		const int end = dir > 0 ? int(ceilf(target)) : int(floorf(target)) - 1;
		float stop = target;
		for (int column = start; column != end; column += dir)
			if (worldColumnSolid(column, int(floorf(body.top)), int(ceilf(body.bottom))))
			{
				stop = dir > 0 ? column : column + 1;
				break;
			}
		player.x += stop - edge;
		return;
	}
}

void explosion(Point pos, float dx, float dy, bool flip)
{
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnExplosion(pos.x + dx, pos.y + dy - 30.0f, flip);
}

void scatterBox(int i, float dx, float dy)
{
	const Point pos = { boxSpawns[i].pos.x, boxes[i].y };
	explosion(pos, dx, dy, true);
	enemySpawnDebrisParts(pos.x + dx, pos.y + dy, boxParts, DEBRIS_SPACE_GIMMICKS);
}

int boxFloor(const Rect& prev, int solved)
{
	int floor = STAGE_NO_ROW;
	for (int i = 0; i < solved; ++i)
	{
		const int support = s_boxOrder[i];
		if (boxes[support].gone)
			continue;
		const Rect below = boxBody(support);
		if (below.top > prev.top && below.bottom > prev.bottom && below.left < prev.right && below.right > prev.left)
			floor = std::min(floor, int(below.top));
	}
	for (int x = int(prev.left); x < int(prev.right); ++x)
		floor = std::min(floor, worldColumnFloor(x, int(prev.bottom)));
	return floor;
}

// Resolve a falling underside before it is published as a world solid. The
// player's ordinary movement cannot depenetrate a solid that moves into him.
void pushPlayerWithBox(Player& player, int index, const Rect& before, const Rect& after)
{
	const Rect body = collision::playerRect(player);
	if (player.hp <= 0 || before.bottom > body.top || after.bottom <= body.top ||
	    after.left >= body.right || after.right <= body.left)
		return;

	const float feet = after.bottom + PLAYER_HITBOX_HEIGHT;
	const Rect travel = { body.left, body.bottom, body.right, feet };
	bool blocked = worldBoxSolid(travel.left, travel.top, travel.right, travel.bottom);
	for (int i = 0; i < BOX_COUNT && !blocked; ++i)
		if (i != index && !boxes[i].gone)
			blocked = collision::overlap(travel, boxBody(i));

	if (blocked)
	{
		playerKill(&player, boxSpawns[index].pos.x);
		if (player.hp > 0) // Debug invulnerability leaves X in place.
		{
			Box& box = boxes[index];
			box.y -= after.bottom - floorf(body.top);
			box.speed = 0.0f;
			box.settled = false;
		}
		return;
	}
	player.y = feet;
	player.vy = fmaxf(player.vy, 0.0f);
	player.onGround = 0;
}

void stepBoxes(Player& player)
{
	// Exclude old box solids while resolving the stack bottom to top.
	int supportCount = 0;
	Rect supports[LIFT_COUNT + WALL_COUNT + FLOOR_COUNT];
	const auto appendSupport = [&](Rect rect) {
		if (collision::overlap(rect, s_vicinity))
			supports[supportCount++] = rect;
	};
	for (int i = 0; i < LIFT_COUNT; ++i)
		appendSupport(liftBody(i));
	for (int i = 0; i < WALL_COUNT; ++i)
		if (wallHp[i] > 0)
			appendSupport(pixels(wallSpawns[i].solid));
	for (int i = 0; i < FLOOR_COUNT; ++i)
		if (!brokenFloors[i])
			appendSupport(pixels(floorSpawns[i].solid));
	worldBindStageSolids(supports, supportCount);
	const bool onFoot = !enemies::rideBoarded();
	for (int order = 0; order < BOX_COUNT; ++order)
	{
		const int i = s_boxOrder[order];
		Box& box = boxes[i];
		if (box.gone)
			continue;
		if (box.flash > 0)
			--box.flash;
		if (box.fuse > 0 && --box.fuse == 0)
		{
			scatterBox(i, -15.0f, 30.0f);
			pickupsTryDropPropHealth(boxSpawns[i].pos.x, box.y);
			box.gone = true;
			for (Box& other : boxes)
				other.settled = false;
			continue;
		}
		if (box.settled || fabsf(boxSpawns[i].pos.x - player.x) > BOX_UPDATE_MARGIN ||
		    fabsf(box.y - player.y) > BOX_UPDATE_MARGIN)
			continue;
		const Rect before = boxBody(i);
		const int floor = boxFloor(before, order);
		const float feetOffset = boxSpawns[i].solid.bottom - boxSpawns[i].pos.y;
		box.speed = fminf(box.speed + BOX_GRAVITY * STEP_TIME, BOX_MAX_FALL);
		box.y += box.speed * STEP_TIME;
		if (floor != STAGE_NO_ROW && box.y + feetOffset >= floor)
		{
			box.y = floor - feetOffset;
			box.speed = 0;
			box.settled = true;
		}
		if (onFoot)
			pushPlayerWithBox(player, i, before, boxBody(i));
	}
	s_vicinity = vicinity(player);
	bindSolids();
}

} // namespace

void unbindCollision()
{
	worldBindStageSolids(nullptr, 0);
	worldBindStageDecks(nullptr, 0);
	audioSetLoop(SFX_MOTOR_LOOP, false);
}

void reset(const Player& player)
{
	unbindCollision();
	for (int i = 0; i < LIFT_COUNT; ++i)
	{
		const ElevatorSpawn& spawn = elevatorSpawns[i];
		Elevator& lift = elevators[i];
		lift = {};
		lift.stop = spawn.startStop;
		lift.y = spawn.stops[lift.stop];
		lift.anim = { spawn.idle, 0, 0, false };
		lift.hint = { spawn.startStop == 0 ? HINT_UP : HINT_DOWN, 0, 0, false };
	}
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		boxes[i] = { boxSpawns[i].pos.y, 0.0f, BOX_HP, 0, 0, false, false };
		s_boxOrder[i] = i;
	}
	std::sort(s_boxOrder, s_boxOrder + BOX_COUNT, [](int a, int b) {
		return boxSpawns[a].solid.bottom > boxSpawns[b].solid.bottom;
	});
	std::fill_n(wallHp, WALL_COUNT, WALL_HP);
	std::fill_n(brokenFloors, FLOOR_COUNT, false);
	std::fill_n(brokenGlass, GLASS_COUNT, false);
	s_worldFrozen = false;
	s_vicinity = vicinity(player);
	bindSolids();
	resetArt();
}

void readElevatorInput(const Player& player, const PlayerInput& input)
{
	const int step = input.upPressed ? 1 : input.downPressed ? -1 : 0;
	if (!step || player.hp <= 0)
		return;
	for (int i = 0; i < LIFT_COUNT; ++i)
	{
		Elevator& lift = elevators[i];
		const ElevatorSpawn& spawn = elevatorSpawns[i];
		const int target = lift.stop + step;
		if (lift.moving || target < 0 || target > spawn.lastStop ||
		    !collision::playerBodyOverlaps(player, moved(spawn.trigger, spawn.pos.x, lift.y)))
			continue;
		const SfxId startSound = spawn.motorStarts[std::min(lift.stop, target)];
		lift.stop = target;
		lift.startY = lift.y;
		lift.moving = lift.hintShown = true;
		lift.slowing = false;
		lift.smoke = LIFT_SMOKE_TICKS;
		lift.motorStart = MOTOR_START_TICKS;
		lift.lockTicks = spawn.lock ? LIFT_LOCK_TICKS : 0;
		animPlay(lift.anim, spawn.moving);
		audioPlaySfx(startSound);
		return;
	}
}

bool locksControls()
{
	for (const Elevator& lift : elevators)
		if (lift.lockTicks > 0)
			return true;
	return false;
}

void update(Player& player, bool worldFrozen, bool controlsLocked)
{
	s_worldFrozen = worldFrozen;
	if (worldFrozen)
	{
		worldBindStageDecks(nullptr, 0);
		audioSetLoop(SFX_MOTOR_LOOP, false);
		return;
	}
	s_vicinity = vicinity(player);
	int deckCount = 0;
	bool motor = false;
	for (int i = 0; i < LIFT_COUNT; ++i)
		motor |= stepLift(i, player, deckCount);
	audioSetLoop(SFX_MOTOR_LOOP, motor);
	stepBoxes(player);
	worldBindStageDecks(s_decks, deckCount);
	if (!controlsLocked)
		pushOnConveyor(player);
	stepArt();
}

void damagePlayer(Player* player)
{
	if (s_worldFrozen || player->hp <= 0)
		return;
	for (int i = 0; i < GLASS_COUNT; ++i)
		if (!brokenGlass[i] && collision::playerBodyOverlaps(*player, glassSpawns[i].damage) &&
		    playerDamage(player, GLASS_DAMAGE, HAZARD_SOURCE_X))
			return;
	for (const ShockSpawn& shock : shockSpawns)
		if (collision::playerBodyOverlaps(*player, shock.damage) && playerDamage(player, SHOCK_DAMAGE, HAZARD_SOURCE_X))
			return;
}

void trace(BusterSweep& sweep)
{
	if (!loaded() || s_worldFrozen)
		return;
	const auto traceRect = [&sweep](const Rect& rect, int index, bool armored) {
		if (!sweep.desertHits || !(sweep.desertHits[index / 32] & (1u << (index % 32))))
			sweep.test(rect.left, rect.top, rect.right, rect.bottom, BUSTER_SPACE_GIMMICK, index, armored);
	};
	for (int i = 0; i < BOX_COUNT; ++i)
		if (boxes[i].hp > 0)
			traceRect(moved(boxSpawns[i].area, 0, boxes[i].y - boxSpawns[i].pos.y), i, false);
	if (sweep.shotKind == SHOT_NONE && sweep.weapon == WEAPON_BUSTER)
		return; // The glove uses a BusterSweep for its melee hitbox.
	// breakable_space_wall.gd accepts StandardSnow, the normal Tundrion volley.
	for (int i = 0; i < WALL_COUNT; ++i)
		if (wallHp[i] > 0)
			traceRect(wallSpawns[i].area, BOX_COUNT + i, sweep.shotKind != SHOT_SNOW);
	for (int i = 0; i < FLOOR_COUNT; ++i)
		if (!brokenFloors[i])
			traceRect(floorSpawns[i].area, BOX_COUNT + WALL_COUNT + i, true);
}

int hp(int index)
{
	if (index < BOX_COUNT)
		return boxes[index].hp;
	return index < BOX_COUNT + WALL_COUNT ? wallHp[index - BOX_COUNT] : 0;
}

bool hit(int index, int damage, WeaponId weapon)
{
	if (s_worldFrozen || damage <= 0 || hp(index) <= 0)
		return false;
	if (index < BOX_COUNT)
	{
		Box& box = boxes[index];
		box.hp -= damage;
		startBoxHitFlash(box.flash);
		if (box.hp > 0)
			audioPlaySfx(SFX_ENEMY_HIT);
		else
		{
			scatterBox(index, -5.0f, 5.0f);
			box.fuse = BOX_FUSE_TICKS;
		}
	}
	else if (weapon == WEAPON_SNOW)
	{
		const int wall = index - BOX_COUNT;
		wallHp[wall] -= WALL_SNOW_DAMAGE;
		if (wallHp[wall] <= 0)
		{
			const Point pos = wallSpawns[wall].pos;
			explosion(pos, -5, 5, true);
			explosion(pos, -5, -25, false);
			explosion(pos, 5, 25, true);
			enemySpawnDebrisParts(pos.x, pos.y, wallParts, DEBRIS_SPACE_GIMMICKS);
			bindSolids();
		}
	}
	return false;
}

void breakKickableFloors(const Rect& attack)
{
	if (!loaded() || s_worldFrozen)
		return;
	bool changed = false;
	for (int i = 0; i < FLOOR_COUNT; ++i)
	{
		if (brokenFloors[i] || !collision::overlap(attack, floorSpawns[i].area))
			continue;
		brokenFloors[i] = changed = true;
		const Point pos = floorSpawns[i].pos;
		explosion(pos, 5, 3, true);
		explosion(pos, -25, -3, false);
		explosion(pos, 25, 0, true);
		enemySpawnDebrisParts(pos.x, pos.y, floorParts, DEBRIS_SPACE_GIMMICKS);
	}
	if (changed)
		bindSolids();
}

void shatterGlassSpikes(const Rect& armorBody)
{
	if (!loaded() || s_worldFrozen)
		return;
	for (int i = 0; i < GLASS_COUNT; ++i)
	{
		if (brokenGlass[i] || !collision::overlap(armorBody, glassSpawns[i].armor))
			continue;
		brokenGlass[i] = true;
		const Point pos = glassSpawns[i].pos;
		enemySpawnDebrisParts(pos.x, pos.y, glassParts, DEBRIS_SPACE_GIMMICKS);
		audioPlaySfx(SFX_ICE_BREAK);
		cameraShake(0.8f);
	}
}

} }
