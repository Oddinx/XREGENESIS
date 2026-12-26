#include "sigma2_gimmicks.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "box_hit.h"
#include "box_stack.h"
#include "camera.h"
#include "collision_rect.h"
#include "pickups.h"
#include "props.h"
#include "sigma2_gimmicks_internal.h"
#include "sigma2_progression.h"
#include "sigma2_stage.h"
#include "stage.h"
#include "vfx.h"

namespace sigma2 { namespace gimmicks {

Box boxes[BOX_COUNT];
int wallHp[WALL_COUNT];
bool brokenFloors[FLOOR_COUNT];
Elevator elevators[ELEVATOR_COUNT];
LavaEmitter lavaEmitters[LAVA_COUNT];
LavaSpark lavaSparks[MAX_LAVA_SPARKS];

namespace {

using collision::Rect;

constexpr float STEP = 1.0f / 60.0f;
constexpr float SOLID_MARGIN = 80.0f;
constexpr float BOX_UPDATE_MARGIN = 224.0f;
constexpr float CONVEYOR_SPEED = 183.0f * 0.5f; // player.gd _pushForce().
constexpr float BOX_GRAVITY = 980.0f, BOX_MAX_FALL = 600.0f;
constexpr int SMALL_BOX_HP = 4, LARGE_BOX_HP = 8, LARGE_BOX_FUSE = 12;
constexpr int WALL_HP = 4, STANDARD_SPACE_DAMAGE = 6;
constexpr float SPARK_UP_SPEED = -170.0f, SPARK_GRAVITY = 700.0f, SPARK_MAX_FALL = 500.0f;
constexpr int SPARK_MIN_TICKS = 18, SPARK_MAX_TICKS = 150; // lava.gd: randf_range(0.3, 2.5)

constexpr int TARGET_COUNT = BOX_COUNT + WALL_COUNT + FLOOR_COUNT;
static_assert(TARGET_COUNT <= DESERT_SHOT_HIT_WORDS * 32, "Sigma 2 targets fit in shot hit mask");

constexpr int SOLID_CAPACITY = ELEVATOR_COUNT + BOX_COUNT + WALL_COUNT + FLOOR_COUNT;

Rect s_solids[SOLID_CAPACITY];
StageDeck s_decks[ELEVATOR_COUNT];
int s_boxOrder[BOX_COUNT];
int s_solidCount, s_deckCount;
Rect s_vicinity;
bool s_worldFrozen;
unsigned s_random = 0x51A2C0DEu;

unsigned nextRand()
{
	s_random = s_random * 1664525u + 1013904223u;
	return s_random >> 16;
}

float randUnit()
{
	return float(nextRand()) / 65536.0f;
}

int randRange(int low, int high)
{
	return low + int(nextRand() % unsigned(high - low + 1));
}

Rect translated(const Rect& rect, float dx, float dy)
{
	return { rect.left + dx, rect.top + dy, rect.right + dx, rect.bottom + dy };
}

Rect pixelRect(const Rect& rect)
{
	return { ceilf(rect.left - 0.5f), ceilf(rect.top - 0.5f),
	         ceilf(rect.right - 0.5f), ceilf(rect.bottom - 0.5f) };
}

Rect vicinityOf(const Player& player)
{
	const Rect body = collision::playerRect(player);
	return { body.left - SOLID_MARGIN, body.top - SOLID_MARGIN,
	         body.right + SOLID_MARGIN, body.bottom + SOLID_MARGIN };
}

bool isLargeBox(int i) { return i >= SMALL_BOX_COUNT; }
const Rect& boxLocalBody(int i) { return isLargeBox(i) ? LARGE_BOX_BODY : BOX_BODY; }
Rect boxBody(int i) { return pixelRect(translated(boxLocalBody(i), boxes[i].pos.x, boxes[i].pos.y)); }
Rect elevatorBody(int i) { return pixelRect(translated(elevatorSpawns[i].solid, elevatorSpawns[i].pos.x, elevators[i].y)); }
Rect wallBody(int i) { return pixelRect(translated(WALL_BODY, wallSpawns[i].x, wallSpawns[i].y)); }

void appendSolid(const Rect& rect, const Rect& vicinity)
{
	if (collision::overlap(rect, vicinity) && s_solidCount < SOLID_CAPACITY)
		s_solids[s_solidCount++] = rect;
}

void appendNonBoxSolids(const Rect& vicinity)
{
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
		appendSolid(elevatorBody(i), vicinity);
	for (int i = 0; i < WALL_COUNT; ++i)
		if (wallHp[i] > 0)
			appendSolid(wallBody(i), vicinity);
	for (int i = 0; i < FLOOR_COUNT; ++i)
		if (!brokenFloors[i])
			appendSolid(pixelRect(floorSpawns[i].solid), vicinity);
}

void bindSolids()
{
	s_solidCount = 0;
	appendNonBoxSolids(s_vicinity);
	for (int i = 0; i < BOX_COUNT; ++i)
		if (!boxes[i].gone)
			appendSolid(boxBody(i), s_vicinity);
	worldBindStageSolids(s_solids, s_solidCount);
}

void spawnExplosion(float x, float y, bool flip)
{
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnLitEnemyExplosion(x, y, flip);
}

void scatterBox(int i, float dx, float dy)
{
	const Point pos = boxes[i].pos;
	spawnExplosion(pos.x + dx, pos.y + dy, true);
	if (isLargeBox(i))
		enemySpawnDebrisParts(pos.x + dx, pos.y + dy, largeBoxParts, DEBRIS_SIGMA2_GIMMICKS);
	else
		enemySpawnDebrisParts(pos.x + dx, pos.y + dy, boxParts, DEBRIS_SIGMA2_GIMMICKS);
}

void finishBox(int i)
{
	scatterBox(i, -15.0f, 30.0f);
	pickupsTryDropPropHealth(boxes[i].pos.x, boxes[i].pos.y);
	boxes[i].gone = true;
	for (Box& other : boxes)
		other.settled = false;
}

int boxFloor(const Rect& prev, int solved)
{
	return boxStack::supportFloor(prev, s_boxOrder, solved, [](int idx) {
		return boxes[idx].gone ? Rect{} : boxBody(idx);
	});
}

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
		playerKill(&player, boxes[index].pos.x);
		if (player.hp > 0)
		{
			boxes[index].pos.y -= after.bottom - floorf(body.top);
			boxes[index].speed = 0.0f;
			boxes[index].settled = false;
		}
		return;
	}
	player.y = feet;
	player.vy = fmaxf(player.vy, 0.0f);
	player.onGround = 0;
}

void stepBoxes(Player& player)
{
	s_solidCount = 0;
	appendNonBoxSolids(s_vicinity);
	worldBindStageSolids(s_solids, s_solidCount);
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
			finishBox(i);
			continue;
		}
		if (box.settled || fabsf(box.pos.x - player.x) > BOX_UPDATE_MARGIN ||
		    fabsf(box.pos.y - player.y) > BOX_UPDATE_MARGIN)
			continue;
		const Rect before = boxBody(i);
		const int floor = boxFloor(before, order);
		const float bottomOff = boxLocalBody(i).bottom;
		box.speed = fminf(box.speed + BOX_GRAVITY * STEP, BOX_MAX_FALL);
		box.pos.y += box.speed * STEP;
		if (floor != STAGE_NO_ROW && box.pos.y + bottomOff >= floor)
		{
			box.pos.y = floor - bottomOff;
			box.speed = 0.0f;
			box.settled = true;
		}
		pushPlayerWithBox(player, i, before, boxBody(i));
	}
}

void emitElevatorSmoke(float x, float y)
{
	static const int smoke = vfxFindAnim("battonBoneSmoke");
	static const float length = vfxAnimLength(smoke);
	if (smoke < 0)
		return;
	// elevator_large2.gd _create_smoke(): three random pairs at y + 17.
	const int pick = randRange(0, 2);
	if (pick == 0)
	{
		vfxSpawn(smoke, x + 28.0f, y + 17.0f, 0.0f, 0.0f, false, length);
		vfxSpawn(smoke, x - 201.0f, y + 17.0f, 0.0f, 0.0f, true, length);
	}
	else if (pick == 1)
	{
		vfxSpawn(smoke, x - 28.0f, y + 17.0f, 0.0f, 0.0f, true, length);
		vfxSpawn(smoke, x + 201.0f, y + 17.0f, 0.0f, 0.0f, false, length);
	}
	else
	{
		vfxSpawn(smoke, x - 28.0f, y + 17.0f, 0.0f, 0.0f, true, length);
		vfxSpawn(smoke, x + 28.0f, y + 17.0f, 0.0f, 0.0f, false, length);
	}
}

void syncElevatorCameraZone()
{
	// sigma2_level.gd: camera_zone_node_15.limit_rect.size.y = round(elevator_large_2.position.y + 234)
	const float sizeY = roundf(elevators[0].y + elevatorSpawns[0].cameraOffset);
	const float bottom = sigma2CameraZones[SIGMA2_ZONE_ELEVATOR].limits.top + sizeY;
	sigma2::setCameraZoneLimitBottom(SIGMA2_ZONE_ELEVATOR, bottom);
}

void stepElevators(const Player& player)
{
	bool motorLoop = false;
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
	{
		Elevator& elev = elevators[i];
		const ElevatorSpawn& spawn = elevatorSpawns[i];
		if (!elev.moving && !elev.complete && player.hp > 0)
		{
			const Rect trigger = translated(spawn.trigger, spawn.pos.x, elev.y);
			if (collision::playerBodyOverlaps(player, trigger))
			{
				elev.moving = true;
				elev.motorTimer = spawn.motorLoopTicks;
				elev.smokeTimer = spawn.smokeTicks;
				animPlay(elev.anim, ELEVATOR_MOVING);
				audioPlaySfx(SFX_MOTOR_START);
			}
		}
		if (!elev.moving)
			continue;

		const int rx = int(floorf(spawn.pos.x + spawn.stopRay.origin.x));
		const float ry0 = elev.y + spawn.stopRay.origin.y;
		const float ry1 = ry0 + spawn.stopRay.delta.y;
		if (stageColumnSolid(rx, int(floorf(fminf(ry0, ry1))), int(ceilf(fmaxf(ry0, ry1))) + 1))
		{
			elev.moving = false;
			elev.complete = true;
			elev.motorLooping = false;
			audioSetLoop(SFX_MOTOR_LOOP, false);
			audioPlaySfx(SFX_MOTOR_STOP);
			continue;
		}

		const Rect before = elevatorBody(i);
		elev.y -= spawn.speed * STEP;
		const Rect after = elevatorBody(i);
		if (after.top != before.top &&
		    (collision::overlap(after, s_vicinity) || collision::overlap(before, s_vicinity)) &&
		    s_deckCount < ELEVATOR_COUNT)
			s_decks[s_deckCount++] = { after.left, after.right, before.top, after.top };

		if (elev.motorTimer > 0 && --elev.motorTimer == 0)
			elev.motorLooping = true;
		if (--elev.smokeTimer <= 0)
		{
			elev.smokeTimer = spawn.smokeTicks;
			if (enemyNearView(spawn.pos.x, elev.y, 220.0f))
				emitElevatorSmoke(spawn.pos.x, elev.y);
		}
		motorLoop |= elev.motorLooping && enemyNearView(spawn.pos.x, elev.y, 260.0f);
	}
	audioSetLoop(SFX_MOTOR_LOOP, motorLoop);
	syncElevatorCameraZone();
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
		const float target = edge + dir * CONVEYOR_SPEED * STEP;
		const int start = dir > 0 ? int(ceilf(edge)) : int(floorf(edge)) - 1;
		const int end = dir > 0 ? int(ceilf(target)) : int(floorf(target)) - 1;
		float stop = target;
		for (int column = start; column != end; column += dir)
		{
			if (worldColumnSolid(column, int(floorf(body.top)), int(ceilf(body.bottom))))
			{
				stop = float(dir > 0 ? column : column + 1);
				break;
			}
		}
		player.x += stop - edge;
		return;
	}
}

float randomLavaSparkOffset(int width)
{
	// lava.gd _random_spark_x_offset(): multiples of +/-64 px within width * 32 / 2.
	const float halfWidth = float(width) * 16.0f;
	const int steps = int(halfWidth / 64.0f);
	if (steps <= 0)
		return 0.0f;
	const int pick = randRange(0, steps * 2);
	if (pick == 0)
		return 0.0f;
	const int step = (pick + 1) / 2;
	return (pick & 1) ? float(step * 64) : float(-step * 64);
}

void spawnLavaSpark(float x, float y)
{
	for (LavaSpark& s : lavaSparks)
	{
		if (s.active)
			continue;
		s = {
			x, y, 0.0f, 0.0f, (randUnit() * 2.0f - 1.0f) * 85.0f,
			LAVA_SPARK_UP_TICKS, LAVA_SPARK_LIFE_TICKS,
			{ LAVA_SPARK_ANIM, 0, 0, false }, true,
		};
		return;
	}
}

void stepLava()
{
	for (int i = 0; i < LAVA_COUNT; ++i)
	{
		const LavaSpawn& s = lavaSpawns[i];
		if (!enemyNearView(s.pos.x, s.pos.y, 128.0f))
			continue;
		LavaEmitter& em = lavaEmitters[i];
		if (--em.glowTimer <= 0)
		{
			em.glowTimer = LAVA_GLOW_TICKS;
			em.glowHigh = !em.glowHigh;
		}
		const float target = em.glowHigh ? LAVA_LIGHT_HIGH : LAVA_LIGHT_LOW;
		em.energy += (target - em.energy) * 0.01f;
		if (--em.sparkTimer <= 0)
		{
			em.sparkTimer = randRange(SPARK_MIN_TICKS, SPARK_MAX_TICKS);
			spawnLavaSpark(s.pos.x + randomLavaSparkOffset(s.width), s.pos.y);
		}
	}

	const u32 emberHot = C2D_Color32(255, 224, 140, 220);
	const u32 emberCool = C2D_Color32(255, 110, 40, 0);
	for (LavaSpark& s : lavaSparks)
	{
		if (!s.active)
			continue;
		if (--s.lifeTicks <= 0)
		{
			s.active = false;
			continue;
		}
		if (s.vy < SPARK_MAX_FALL)
			s.vy = fminf(s.vy + SPARK_GRAVITY * STEP, SPARK_MAX_FALL);
		if (s.upTicks > 0)
		{
			--s.upTicks;
			s.vy += (SPARK_UP_SPEED - s.vy) * 0.8f;
			s.vx += (s.targetVx - s.vx) * 0.8f;
		}
		s.x += s.vx * STEP;
		s.y += s.vy * STEP;
		animAdvance(s.anim, anims, animSteps);
		if ((s.lifeTicks % 8) == 0 && enemyNearView(s.x, s.y, 24.0f))
		{
			const float pvx = (randUnit() * 2.0f - 1.0f) * 35.0f;
			const float pvy = -20.0f - randUnit() * 50.0f;
			vfxSpawnParticle(s.x, s.y, pvx, pvy, 98.0f, 0.35f, emberHot, emberCool);
		}
	}
}

void breakDesertWall(int wall)
{
	const Point pos = wallSpawns[wall];
	spawnExplosion(pos.x - 5.0f, pos.y + 5.0f, true);
	spawnExplosion(pos.x - 5.0f, pos.y - 25.0f, false);
	spawnExplosion(pos.x + 5.0f, pos.y + 25.0f, true);
	// breakable_desert_wall.gd create_broken_parts offsets & directions.
	constexpr Point OFFSETS[] = { { 0, 0 }, { 5, -40 }, { 0, 20 }, { -4, -6 },
	                              { 6, 25 }, { 0, -35 }, { 2, 5 }, { 5, -15 } };
	for (unsigned i = 0; i < sizeof(OFFSETS) / sizeof(*OFFSETS); ++i)
		vfxSpawnDebris(wallDebris[i < 2 ? i : 2], pos.x + OFFSETS[i].x, pos.y + OFFSETS[i].y,
		               i == 1 || i == 2 || i == 4 || i == 6 ? 1 : -1, DEBRIS_SIGMA2_GIMMICKS);
	pickupsTryDropExtraLife(pos.x, pos.y);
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
	s_random = 0x51A2C0DEu;
	s_worldFrozen = false;

	for (int i = 0; i < BOX_COUNT; ++i)
	{
		const bool large = isLargeBox(i);
		const Point spawn = large ? largeBoxSpawns[i - SMALL_BOX_COUNT] : boxSpawns[i];
		boxes[i] = { spawn, 0.0f, large ? LARGE_BOX_HP : SMALL_BOX_HP, 0, 0, false, false };
		s_boxOrder[i] = i;
	}
	std::sort(s_boxOrder, s_boxOrder + BOX_COUNT, [](int a, int b) {
		return boxes[a].pos.y + boxLocalBody(a).bottom > boxes[b].pos.y + boxLocalBody(b).bottom;
	});
	std::fill_n(wallHp, WALL_COUNT, WALL_HP);
	std::fill_n(brokenFloors, FLOOR_COUNT, false);

	for (int i = 0; i < ELEVATOR_COUNT; ++i)
		elevators[i] = { elevatorSpawns[i].pos.y, 0, 0, false, false, false,
		                 { ELEVATOR_IDLE, 0, 0, false } };

	for (int i = 0; i < LAVA_COUNT; ++i)
		lavaEmitters[i] = { LAVA_LIGHT_START, LAVA_GLOW_TICKS,
		                    (LAVA_SPARK_INIT_TICKS + (i * 17) % 60), true };
	for (LavaSpark& s : lavaSparks)
		s = {};

	syncElevatorCameraZone();
	s_vicinity = vicinityOf(player);
	bindSolids();
	resetArt();
}

void update(Player& player, bool worldFrozen, bool controlsLocked)
{
	s_worldFrozen = worldFrozen;
	if (!loaded())
		return;
	if (worldFrozen)
	{
		worldBindStageDecks(nullptr, 0);
		audioSetLoop(SFX_MOTOR_LOOP, false);
		return;
	}
	s_vicinity = vicinityOf(player);
	s_deckCount = 0;
	stepElevators(player);
	stepBoxes(player);
	s_vicinity = vicinityOf(player);
	bindSolids();
	worldBindStageDecks(s_decks, s_deckCount);
	if (!controlsLocked)
		pushOnConveyor(player);
	stepLava();
	stepArt();
}

void damagePlayer(Player*)
{
	// Lava and spike instant-death boxes live in sigma2SpikeRects (sigma2_stage.cpp).
}

void trace(BusterSweep& sweep)
{
	if (!loaded() || s_worldFrozen)
		return;
	const auto traceRect = [&sweep](const Rect& rect, int index, bool armored) {
		if (!sweep.desertHits || !(sweep.desertHits[index / 32] & (1u << (index % 32))))
			sweep.test(rect.left, rect.top, rect.right, rect.bottom, BUSTER_SIGMA2_GIMMICK, index, armored);
	};
	for (int i = 0; i < BOX_COUNT; ++i)
		if (boxes[i].hp > 0)
			traceRect(translated(isLargeBox(i) ? LARGE_BOX_HURT : BOX_HURT, boxes[i].pos.x, boxes[i].pos.y),
			          i, false);
	if (sweep.shotKind == SHOT_NONE && sweep.weapon == WEAPON_BUSTER)
		return; // Punch/kick melee sweep hits boxes only, not armored walls or floors.

	const float left = fminf(sweep.fromX, sweep.toX) - sweep.halfW - 16.0f;
	const float right = fmaxf(sweep.fromX, sweep.toX) + sweep.halfW + 16.0f;
	const bool spaceBreak = sweep.weapon == WEAPON_SPACE && sweep.shotKind != SHOT_SPACE_SHIELD;
	for (int i = 0; i < WALL_COUNT; ++i)
	{
		const Point& pos = wallSpawns[i];
		if (pos.x > right)
			break;
		if (pos.x < left || wallHp[i] <= 0)
			continue;
		traceRect(translated(WALL_HURT, pos.x, pos.y), BOX_COUNT + i, !spaceBreak);
	}
	for (int i = 0; i < FLOOR_COUNT; ++i)
		if (!brokenFloors[i])
			traceRect(floorSpawns[i].area, BOX_COUNT + WALL_COUNT + i, true);
}

int hp(int index)
{
	if (index < 0)
		return 0;
	if (index < BOX_COUNT)
		return boxes[index].hp;
	if (index < BOX_COUNT + WALL_COUNT)
		return wallHp[index - BOX_COUNT];
	return 0;
}

int shotDamage(int index, const PlayerShot& shot)
{
	if (index >= BOX_COUNT && index < BOX_COUNT + WALL_COUNT && shot.weapon == WEAPON_SPACE)
		return STANDARD_SPACE_DAMAGE;
	return shot.damage;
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
		else if (isLargeBox(index))
		{
			scatterBox(index, -5.0f, 5.0f);
			box.fuse = LARGE_BOX_FUSE;
		}
		else
		{
			finishBox(index);
			bindSolids();
		}
	}
	else if (index < BOX_COUNT + WALL_COUNT && weapon == WEAPON_SPACE)
	{
		const int wall = index - BOX_COUNT;
		wallHp[wall] -= damage;
		if (wallHp[wall] <= 0)
		{
			breakDesertWall(wall);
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
		spawnExplosion(pos.x + 5.0f, pos.y + 3.0f, true);
		spawnExplosion(pos.x - 25.0f, pos.y - 3.0f, false);
		spawnExplosion(pos.x + 25.0f, pos.y, true);
		enemySpawnDebrisParts(pos.x, pos.y, floorParts, DEBRIS_SIGMA2_GIMMICKS);
	}
	if (changed)
		bindSolids();
}

} } // namespace sigma2::gimmicks
