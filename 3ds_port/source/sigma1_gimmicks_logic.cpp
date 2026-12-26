#include "sigma1_gimmicks.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "box_hit.h"
#include "box_stack.h"
#include "camera.h"
#include "collision_rect.h"
#include "enemy_system.h"
#include "pickups.h"
#include "props.h"
#include "sigma1_enemies.h"
#include "sigma1_gimmicks_internal.h"
#include "sigma1_progression.h"
#include "stage.h"
#include "vfx.h"

namespace sigma1 { namespace gimmicks {

Box boxes[BOX_COUNT];
FallingBlock fallingBlocks[FALLING_BLOCK_COUNT];
Crusher crushers[CRUSHER_COUNT];
MovingWall movingWalls[MOVING_WALL_COUNT];
ThinPlatform thinPlatforms[THIN_PLATFORM_COUNT];
bool destroyablePlatformGone[DESTROYABLE_PLATFORM_COUNT];
ExplodingSpike explodingSpikes[EXPLODING_SPIKE_COUNT];
PipeSmoke pipeSmokes[PIPE_SMOKE_COUNT];
SearchLightState searchLights[SEARCH_LIGHT_COUNT];
VfxStream arenaSandStream;

namespace {

using collision::Rect;

constexpr float STEP = 1.0f / 60.0f;
constexpr float PI = 3.14159265f;
constexpr float SOLID_MARGIN = 80.0f;
constexpr float BOX_GRAVITY = 980.0f, BOX_MAX_FALL = 600.0f;
constexpr int SMALL_BOX_HP = 4, LARGE_BOX_HP = 8, LARGE_BOX_FUSE = 12;

constexpr float BLOCK_INITIAL_SPEED = 40.0f, BLOCK_RESET_SPEED = 100.0f;
constexpr float BLOCK_ACCEL = 140.0f, BLOCK_ONE_WAY_SPEED = 400.0f;
constexpr float BLOCK_RETIRE_Y = 700.0f, BLOCK_RESET_DIST = 450.0f;

constexpr float CRUSHER_SPEED = 220.0f, CRUSHER_DOWN_EASE = 0.08f, CRUSHER_UP_EASE = 0.70f;
constexpr float WALL_SPEED_PER_TICK = 0.35f; // moving_wall_vertical.gd: position.y += SPEED * direction
constexpr float WALL_RESET_DIST = 500.0f;

constexpr float THIN_TRAVEL = 90.0f, THIN_SPEED = 74.0f; // thin_platform_up.gd
constexpr float SPIKE_EXPLODE_DIST = 800.0f;
constexpr int SPIKE_DAMAGE_HP = 99;
constexpr float HAZARD_SOURCE_X = 99999.0f;

constexpr int SMOKE_MIN_TICKS = 60, SMOKE_MAX_TICKS = 240;
constexpr float SMOKE_RANGE = 600.0f;
constexpr float SEARCH_LIMIT_DEG = 60.0f;

static_assert(BOX_COUNT <= DESERT_SHOT_HIT_WORDS * 32, "Sigma 1 boxes fit in shot hit mask");

constexpr int SOLID_CAPACITY =
	BOX_COUNT + FALLING_BLOCK_COUNT + CRUSHER_COUNT + MOVING_WALL_COUNT +
	THIN_PLATFORM_COUNT + DESTROYABLE_PLATFORM_COUNT + 18;
constexpr int DECK_CAPACITY = FALLING_BLOCK_COUNT + MOVING_WALL_COUNT + THIN_PLATFORM_COUNT;

Rect s_solids[SOLID_CAPACITY];
StageDeck s_decks[DECK_CAPACITY];
int s_boxOrder[BOX_COUNT];
int s_solidCount, s_deckCount;
Rect s_vicinity;
unsigned s_random = 0x51A1C0DEu;
bool s_worldFrozen;
bool s_crushRequested;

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
	return {
		fminf(body.left - SOLID_MARGIN, cameraLeft() - ENEMY_DESPAWN_MARGIN),
		fminf(body.top - SOLID_MARGIN, cameraTop() - ENEMY_DESPAWN_MARGIN),
		fmaxf(body.right + SOLID_MARGIN, cameraRight() + ENEMY_DESPAWN_MARGIN),
		fmaxf(body.bottom + SOLID_MARGIN, cameraBottom() + ENEMY_DESPAWN_MARGIN),
	};
}

bool isLargeBox(int i) { return i >= SMALL_BOX_COUNT; }
const Rect& boxLocalBody(int i) { return isLargeBox(i) ? LARGE_BOX_BODY : BOX_BODY; }
Rect boxBody(int i) { return pixelRect(translated(boxLocalBody(i), boxes[i].pos.x, boxes[i].pos.y)); }
Rect wallBody(int i) { return pixelRect(translated(movingWallSpawns[i].solid, movingWallSpawns[i].pos.x, movingWalls[i].y)); }

bool rayTouchesRect(const Ray& ray, Point pos, const Rect& body)
{
	if (body.left >= body.right || body.top >= body.bottom || ray.delta.y == 0.0f)
		return false;
	const float y = pos.y + ray.origin.y;
	float t0 = (body.top - y) / ray.delta.y;
	float t1 = (body.bottom - y) / ray.delta.y;
	if (t0 > t1)
		std::swap(t0, t1);
	const float first = fmaxf(0.0f, t0);
	const float last = fminf(1.0f, t1);
	if (first > last)
		return false;
	const float x = pos.x + ray.origin.x;
	const float x0 = x + first * ray.delta.x;
	const float x1 = x + last * ray.delta.x;
	return fmaxf(x0, x1) >= body.left && fminf(x0, x1) <= body.right;
}

void spawnSandGrains(Point pos, int count, float span, float minVy, float maxVy, float life)
{
	const u32 sandColor = C2D_Color32(214, 184, 115, 205);
	for (int i = 0; i < count; ++i)
	{
		const float x = pos.x + (randUnit() - 0.5f) * span;
		const float vy = minVy + (maxVy - minVy) * randUnit();
		vfxSpawnParticle(x, pos.y, 0.0f, vy, 98.0f, life, sandColor, sandColor & 0x00ffffffu);
	}
}

void spawnExplosion(float x, float y, bool flip)
{
	if (!enemyNearView(x, y, 72.0f))
		return;
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnExplosion(x, y - 30.0f, flip);
}

void scatterBox(int i, float dx, float dy)
{
	const Point pos = boxes[i].pos;
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnExplosion(pos.x + dx, pos.y + dy - 30.0f, true);
	if (isLargeBox(i))
		enemySpawnDebrisParts(pos.x + dx, pos.y + dy, largeBoxParts, DEBRIS_SIGMA1_GIMMICKS);
	else
		enemySpawnDebrisParts(pos.x + dx, pos.y + dy, boxParts, DEBRIS_SIGMA1_GIMMICKS);
}

void finishBox(int i)
{
	scatterBox(i, -15.0f, 30.0f);
	pickupsTryDropPropHealth(boxes[i].pos.x, boxes[i].pos.y);
	boxes[i].gone = true;
	for (Box& other : boxes)
		other.settled = false;
}

void appendSolid(const Rect& rect, const Rect& vicinity)
{
	if (collision::overlap(rect, vicinity) && s_solidCount < SOLID_CAPACITY)
		s_solids[s_solidCount++] = rect;
}

void appendNonBoxSolids(const Rect& vicinity)
{
	for (int i = 0; i < FALLING_BLOCK_COUNT; ++i)
	{
		const FallingBlock& b = fallingBlocks[i];
		if (b.phase != FallPhase::Fallen && !b.oneWay)
			appendSolid(pixelRect(translated(FALLING_BLOCK_BODY, fallingBlockSpawns[i].x,
			                                 fallingBlockSpawns[i].y + b.offset)), vicinity);
	}
	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		const Point& sp = crusherSpawns[i];
		const float off = crushers[i].offset;
		appendSolid(pixelRect(translated(CRUSHER_BASE, sp.x, sp.y + off)), vicinity);
		const Rect shaft = pixelRect(translated(CRUSHER_SHAFT, sp.x, sp.y + off));
		propsSetExtraSolid(CRUSHER_SHAFT_SLOT + i, collision::overlap(shaft, vicinity),
		                   shaft.left, shaft.top, shaft.right, shaft.bottom, false);
	}
	for (int i = 0; i < MOVING_WALL_COUNT; ++i)
		appendSolid(wallBody(i), vicinity);
	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
		appendSolid(pixelRect(translated(THIN_PLATFORM_BODY, thinPlatformSpawns[i].pos.x, thinPlatforms[i].y)), vicinity);
	for (int i = 0; i < DESTROYABLE_PLATFORM_COUNT; ++i)
		if (!destroyablePlatformGone[i])
			appendSolid(pixelRect(translated(DESTROYABLE_PLATFORM_BODY, destroyablePlatformSpawns[i].x,
			                                 destroyablePlatformSpawns[i].y)), vicinity);
	sigma1::enemies::appendPlatformSolids(s_solids, s_solidCount, SOLID_CAPACITY, vicinity);
}

void bindAllSolids(const Rect& vicinity)
{
	s_solidCount = 0;
	appendNonBoxSolids(vicinity);
	for (int i = 0; i < BOX_COUNT; ++i)
		if (!boxes[i].gone)
			appendSolid(boxBody(i), vicinity);
	worldBindStageSolids(s_solids, s_solidCount);
}

int boxFloor(const Rect& prev, int solved)
{
	return boxStack::supportFloor(prev, s_boxOrder, solved, [](int idx) {
		return boxes[idx].gone ? Rect{} : boxBody(idx);
	});
}

void separateBoxes()
{
	boxStack::separateHorizontally(
		BOX_COUNT,
		[](int idx) { return boxes[idx].gone ? Rect{} : boxBody(idx); },
		[](int idx, float dx) { boxes[idx].pos.x += dx; boxes[idx].settled = false; });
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

void stepBoxes(Player* player, const Rect& vicinity)
{
	// Publish non-box solids while solving stacked boxes bottom to top.
	s_solidCount = 0;
	appendNonBoxSolids(vicinity);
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
		if (box.settled)
			continue;
		if (player && !collision::overlap(boxBody(i), vicinity))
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
		if (player)
			pushPlayerWithBox(*player, i, before, boxBody(i));
	}
}

void stepFallingBlocks(const Rect& triggerBody, Point playerOrigin, const Rect& vicinity)
{
	for (int i = 0; i < FALLING_BLOCK_COUNT; ++i)
	{
		FallingBlock& b = fallingBlocks[i];
		const Point& sp = fallingBlockSpawns[i];
		const float prevOff = b.offset;
		const Point pos = { sp.x, sp.y + b.offset };
		switch (b.phase)
		{
			case FallPhase::Ready:
				if (fabsf(sp.x - playerOrigin.x) < SOLID_MARGIN &&
				    (rayTouchesRect(fallingBlockRays[0], pos, triggerBody) ||
				     rayTouchesRect(fallingBlockRays[1], pos, triggerBody)))
				{
					b.phase = FallPhase::Warning;
					b.timer = FALLING_BLOCK_DELAY;
					audioPlaySfx(SFX_FALLING_BLOCK);
				}
				break;
			case FallPhase::Warning:
				if (--b.timer == 0)
					b.phase = FallPhase::Falling;
				break;
			case FallPhase::Falling:
				if (fabsf(pos.y - playerOrigin.y) >= BLOCK_RETIRE_Y)
					b.phase = FallPhase::Fallen;
				else
				{
					b.offset += b.speed * STEP;
					b.speed += BLOCK_ACCEL * STEP;
					b.oneWay = b.speed > BLOCK_ONE_WAY_SPEED;
				}
				break;
			case FallPhase::Fallen:
			{
				const float dx = sp.x - playerOrigin.x, dy = sp.y - playerOrigin.y;
				if (dx * dx + dy * dy > BLOCK_RESET_DIST * BLOCK_RESET_DIST)
					b = { 0.0f, BLOCK_RESET_SPEED, FallPhase::Ready, 0, false };
				break;
			}
		}
		if (b.phase != FallPhase::Fallen)
		{
			const Rect box = pixelRect(translated(FALLING_BLOCK_BODY, sp.x, sp.y + b.offset));
			if (collision::overlap(box, vicinity) && s_deckCount < DECK_CAPACITY)
				s_decks[s_deckCount++] = { box.left, box.right,
				                           ceilf(sp.y + prevOff + FALLING_BLOCK_BODY.top - 0.5f), box.top };
		}
	}
}

void activateCrushers()
{
	s_crushRequested = false;
	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		Crusher& c = crushers[i];
		if (c.phase != CrusherPhase::Idle)
			continue;
		c.phase = CrusherPhase::Warning;
		c.timer = CRUSHER_DELAY;
		spawnSandGrains({ crusherSpawns[i].x + 2.0f, crusherSpawns[i].y - 25.0f }, 4, 54.0f, -35.0f, -15.0f, 0.6f);
	}
	audioPlaySfx(SFX_DESERT_MECHANICAL);
	cameraShake(1.0f);
}

void stepCrushers(bool playerAlive)
{
	if (!playerAlive)
		return;
	if (s_crushRequested)
		activateCrushers();
	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		Crusher& c = crushers[i];
		c.previousOffset = c.offset;
		const Point& sp = crusherSpawns[i];
		switch (c.phase)
		{
			case CrusherPhase::Idle: break;
			case CrusherPhase::Warning:
				if (--c.timer == 0)
					c.phase = CrusherPhase::Descending;
				break;
			case CrusherPhase::Descending:
			{
				const int rx = int(floorf(sp.x + CRUSHER_FLOOR_RAY.origin.x));
				const float ry = sp.y + c.offset + CRUSHER_FLOOR_RAY.origin.y;
				if (stageColumnSolid(rx, int(floorf(ry)), int(ceilf(ry + CRUSHER_FLOOR_RAY.delta.y)) + 1))
				{
					c.phase = CrusherPhase::Holding;
					c.timer = CRUSHER_RETURN_DELAY;
					c.speed = 0.0f;
					audioPlaySfx(SFX_HEAVY_MACHINE);
					cameraShake(3.0f);
					spawnSandGrains({ sp.x, sp.y + c.offset - 4.0f }, 6, 54.0f, -75.0f, -20.0f, 0.6f);
				}
				else
				{
					c.speed += (CRUSHER_SPEED - c.speed) * CRUSHER_DOWN_EASE;
					c.offset += c.speed * STEP;
				}
				break;
			}
			case CrusherPhase::Holding:
				if (--c.timer == 0)
					c.phase = CrusherPhase::Returning;
				break;
			case CrusherPhase::Returning:
				c.speed += (-CRUSHER_SPEED - c.speed) * CRUSHER_UP_EASE;
				c.offset += c.speed * STEP;
				if (c.offset <= 0.0f)
					c = {};
				break;
		}
	}
}

bool movingWallBlocked(int index)
{
	const MovingWallSpawn& s = movingWallSpawns[index];
	const float x = s.pos.x + s.rayMiddle.origin.x;
	const float y0 = movingWalls[index].y + s.rayMiddle.origin.y;
	const float y1 = y0 + s.rayMiddle.delta.y;
	const float top = fminf(y0, y1), bottom = fmaxf(y0, y1);
	if (stageColumnSolid(int(floorf(x)), int(floorf(top)), int(ceilf(bottom)) + 1))
		return true;
	const Rect probe = { x - 0.5f, top, x + 0.5f, bottom };
	for (int j = 0; j < MOVING_WALL_COUNT; ++j)
		if (j != index && collision::overlap(probe, wallBody(j)))
			return true;
	return false;
}

void pushPlayerWithWall(Player& player, int index, const Rect& before, const Rect& after)
{
	if (player.hp <= 0 || after.top == before.top)
		return;
	const Rect body = collision::playerRect(player);
	if (!collision::overlap(body, after))
		return;
	const int dir = movingWallSpawns[index].direction;
	if (dir > 0 && before.bottom <= body.top + 1.0f)
	{
		const float feet = after.bottom + PLAYER_HITBOX_HEIGHT;
		const Rect travel = { body.left, after.bottom, body.right, feet };
		bool crushed = stageBoxSolid(travel.left, travel.top, travel.right, travel.bottom);
		for (int j = 0; j < MOVING_WALL_COUNT && !crushed; ++j)
			if (j != index)
				crushed = collision::overlap(travel, wallBody(j));
		if (crushed)
			playerKill(&player, movingWallSpawns[index].pos.x);
		else
		{
			player.y = feet;
			player.vy = fmaxf(player.vy, 0.0f);
		}
	}
	else if (dir < 0 && before.top >= body.bottom - 1.0f)
	{
		const float feet = after.top;
		const Rect travel = { body.left, feet - PLAYER_HITBOX_HEIGHT, body.right, feet };
		bool crushed = stageBoxSolid(travel.left, travel.top, travel.right, travel.bottom);
		for (int j = 0; j < MOVING_WALL_COUNT && !crushed; ++j)
			if (j != index)
				crushed = collision::overlap(travel, wallBody(j));
		if (crushed)
			playerKill(&player, movingWallSpawns[index].pos.x);
		else
			player.y = feet;
	}
}

void crushWithMovingWall(int index)
{
	const MovingWallSpawn& s = movingWallSpawns[index];
	const float y = movingWalls[index].y;
	// moving_wall_vertical.gd: Area2D (collision_mask = 72) kills any body with enemy_health.
	if (enemySystemSet())
	{
		const Rect killZone = translated(s.killArea, s.pos.x, y);
		for (Enemy& e : enemyPool)
		{
			if (!e.active || e.type == ENEMY_RIDE_ARMOR || e.type == ENEMY_EXPLODING_PLATFORM)
				continue;
			const EnemyHurtBox box = enemyHurtBox(e);
			const Rect rect = { box.x - box.halfW, box.y - box.halfH, box.x + box.halfW, box.y + box.halfH };
			if (collision::overlap(killZone, rect))
				enemyKill(e);
		}
	}
	// large_box.gd: touching a MovingWall triggers _enemy_dying().
	const Rect wall = wallBody(index);
	for (int b = SMALL_BOX_COUNT; b < BOX_COUNT; ++b)
	{
		if (boxes[b].hp <= 0)
			continue;
		if (collision::overlap(wall, translated(LARGE_BOX_HURT, boxes[b].pos.x, boxes[b].pos.y)))
			hit(b, boxes[b].hp, WEAPON_BUSTER);
	}
}

void stepMovingWalls(Player& player, const Rect& triggerBody, Point playerOrigin, const Rect& vicinity)
{
	for (int i = 0; i < MOVING_WALL_COUNT; ++i)
	{
		MovingWall& w = movingWalls[i];
		const MovingWallSpawn& s = movingWallSpawns[i];
		w.previousY = w.y;
		const float dx = s.pos.x - playerOrigin.x, dy = w.y - playerOrigin.y;
		if (dx * dx + dy * dy > WALL_RESET_DIST * WALL_RESET_DIST)
		{
			w.y = w.previousY = s.pos.y;
			w.moving = false;
			continue;
		}
		if (movingWallBlocked(i))
		{
			if (w.moving)
			{
				if (enemyNearView(s.pos.x, w.y, 260.0f))
					audioPlaySfx(SFX_HEAVY_MACHINE);
				w.moving = false;
			}
		}
		else if (rayTouchesRect(s.rayTop, { s.pos.x, w.y }, triggerBody) ||
		         rayTouchesRect(s.rayBottom, { s.pos.x, w.y }, triggerBody))
			w.moving = true;

		if (w.moving)
		{
			const Rect before = wallBody(i);
			w.y += WALL_SPEED_PER_TICK * s.direction;
			const Rect after = wallBody(i);
			pushPlayerWithWall(player, i, before, after);
			if (after.top != before.top &&
			    (collision::overlap(after, vicinity) || collision::overlap(before, vicinity)) &&
			    s_deckCount < DECK_CAPACITY)
				s_decks[s_deckCount++] = { after.left, after.right, before.top, after.top };
		}
		crushWithMovingWall(i);
	}
}

void stepThinPlatforms(const Rect& vicinity)
{
	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
	{
		ThinPlatform& p = thinPlatforms[i];
		const ThinPlatformSpawn& s = thinPlatformSpawns[i];
		p.previousY = p.y;
		if (fabsf(p.y - s.pos.y) >= THIN_TRAVEL)
		{
			p.direction = -p.direction;
			if (p.direction < 0)
				p.startElevating = true;
		}
		p.y += p.direction * THIN_SPEED * STEP;
		if (p.startElevating)
		{
			if (p.jet.id == THIN_JET_START && p.jet.frame == 3)
			{
				animPlay(p.jet, THIN_JET_ELEVATING);
				p.startElevating = false;
			}
			else
				animPlay(p.jet, THIN_JET_START);
		}
		else
			animPlay(p.jet, p.direction < 0 ? THIN_JET_ELEVATING : THIN_JET_IDLE);
		animAdvance(p.jet, anims, animSteps);

		const Rect before = pixelRect(translated(THIN_PLATFORM_BODY, s.pos.x, p.previousY));
		const Rect after = pixelRect(translated(THIN_PLATFORM_BODY, s.pos.x, p.y));
		if (after.top != before.top &&
		    (collision::overlap(after, vicinity) || collision::overlap(before, vicinity)) &&
		    s_deckCount < DECK_CAPACITY)
			s_decks[s_deckCount++] = { after.left, after.right, before.top, after.top };
	}
}

void stepExplodingSpikes()
{
	for (int i = 0; i < EXPLODING_SPIKE_COUNT; ++i)
	{
		ExplodingSpike& sp = explodingSpikes[i];
		if (sp.mode != SpikeMode::Fusing || --sp.timer > 0)
			continue;
		const Point& pos = explodingSpikeSpawns[i];
		spawnExplosion(pos.x + randRange(-4, 4), pos.y + randRange(10, 35), randRange(0, 1) != 0);
		vfxSpawnDebris(spikeDebris[0], pos.x, pos.y - 9.0f, 1, DEBRIS_SIGMA1_GIMMICKS);
		vfxSpawnDebris(spikeDebris[1], pos.x + 1.0f, pos.y - 12.0f, 1, DEBRIS_SIGMA1_GIMMICKS);
		vfxSpawnDebris(spikeDebris[1], pos.x - 2.0f, pos.y + 8.0f, -1, DEBRIS_SIGMA1_GIMMICKS);
		sp.mode = SpikeMode::Gone;
	}
}

void stepPipeSmoke(Point playerOrigin)
{
	for (int i = 0; i < PIPE_SMOKE_COUNT; ++i)
	{
		PipeSmoke& puff = pipeSmokes[i];
		if (puff.playing && animAdvance(puff.anim, anims, animSteps))
			puff.playing = false;
		if (--puff.untilPuff > 0)
			continue;
		puff.untilPuff = puff.waitTicks;
		puff.waitTicks = randRange(SMOKE_MIN_TICKS, SMOKE_MAX_TICKS);
		const Point& sp = pipeSmokeSpawns[i];
		const float dx = sp.x - playerOrigin.x, dy = sp.y - playerOrigin.y;
		if (dx * dx + dy * dy < SMOKE_RANGE * SMOKE_RANGE)
		{
			puff.anim = { PIPE_SMOKE_ANIM, 0, 0, false };
			puff.playing = true;
		}
	}
}

void stepSearchLights(int checkpoint)
{
	for (SearchLightState& sl : searchLights)
	{
		if (!sl.active)
			continue;
		if (checkpoint > 0)
		{
			sl.active = false;
			continue;
		}
		const float deg = sl.angle * (180.0f / PI);
		if (sl.dir == 1 && deg > SEARCH_LIMIT_DEG)
			sl.dir = -1;
		else if (sl.dir == -1 && deg < -SEARCH_LIMIT_DEG)
			sl.dir = 1;
		sl.angle += sl.dir * 0.2f * STEP * (((SEARCH_LIMIT_DEG + 1.0f) - fabsf(deg)) / 5.0f);
	}
}

} // namespace

void unbindCollision()
{
	worldBindStageSolids(nullptr, 0);
	worldBindStageDecks(nullptr, 0);
	for (int i = 0; i < CRUSHER_COUNT; ++i)
		propsSetExtraSolid(CRUSHER_SHAFT_SLOT + i, false, 0.0f, 0.0f, 0.0f, 0.0f);
}

void reset(const Player& player, int checkpoint)
{
	unbindCollision();
	s_random = 0x51A1C0DEu;
	s_worldFrozen = false;
	s_crushRequested = false;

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
	for (FallingBlock& b : fallingBlocks)
		b = { 0.0f, BLOCK_INITIAL_SPEED, FallPhase::Ready, 0, false };
	for (Crusher& c : crushers)
		c = {};
	for (int i = 0; i < MOVING_WALL_COUNT; ++i)
		movingWalls[i] = { movingWallSpawns[i].pos.y, movingWallSpawns[i].pos.y, false };
	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
	{
		const ThinPlatformSpawn& s = thinPlatformSpawns[i];
		thinPlatforms[i] = {
			s.pos.y, s.pos.y, s.direction, false,
			{ s.direction < 0 ? THIN_JET_ELEVATING : THIN_JET_IDLE, 0, 0, false },
		};
	}
	for (bool& gone : destroyablePlatformGone)
		gone = false;
	for (ExplodingSpike& sp : explodingSpikes)
		sp = { SpikeMode::Live, randRange(1, 60) };
	for (PipeSmoke& puff : pipeSmokes)
		puff = { PIPE_SMOKE_INITIAL_TICKS, PIPE_SMOKE_INITIAL_TICKS, { PIPE_SMOKE_ANIM, 0, 0, false }, false };
	for (SearchLightState& sl : searchLights)
		sl = { 0.0f, 1, checkpoint == 0 };
	arenaSandStream = { arenaSand.preprocess, arenaSand.preprocess };

	// Depenetrate side-by-side authored columns (RigidBody2D) and settle stacks before frame 0.
	separateBoxes();
	const Rect fullWorld = { -32768.0f, -32768.0f, 32768.0f, 32768.0f };
	for (int step = 0; step < 90; ++step)
		stepBoxes(nullptr, fullWorld);
	separateBoxes();
	for (int step = 0; step < 30; ++step)
		stepBoxes(nullptr, fullWorld);
	s_vicinity = vicinityOf(player);
	bindAllSolids(s_vicinity);
	resetArt();
}

void update(Player& player, bool worldFrozen, int checkpoint)
{
	s_worldFrozen = worldFrozen;
	if (!loaded())
		return;
	arenaSandStream.time += STEP;
	arenaSandStream.lastEmission = arenaSandStream.time;
	if (worldFrozen)
	{
		worldBindStageDecks(nullptr, 0);
		return;
	}
	const Rect body = collision::playerRect(player);
	const Rect triggerBody = player.hp > 0 ? body : Rect{};
	const Rect vicinity = vicinityOf(player);
	const Point playerOrigin = { player.x - SIGMA1_PLAYER_ORIGIN_X, player.y };

	s_deckCount = 0;
	stepFallingBlocks(triggerBody, playerOrigin, vicinity);
	stepCrushers(player.hp > 0);
	stepMovingWalls(player, triggerBody, playerOrigin, vicinity);
	stepThinPlatforms(vicinity);
	stepBoxes(&player, vicinity);
	stepExplodingSpikes();
	stepPipeSmoke(playerOrigin);
	stepSearchLights(checkpoint);

	s_vicinity = vicinityOf(player);
	bindAllSolids(s_vicinity);
	worldBindStageDecks(s_decks, s_deckCount);
	stepArt();
}

void damagePlayer(Player* player)
{
	if (!loaded() || s_worldFrozen || player->hp <= 0)
		return;
	const Rect body = collision::playerRect(*player);

	for (int i = 0; i < EXPLODING_SPIKE_COUNT; ++i)
	{
		if (explodingSpikes[i].mode != SpikeMode::Live)
			continue;
		const Rect rect = translated(EXPLODING_SPIKE_DAMAGE, explodingSpikeSpawns[i].x, explodingSpikeSpawns[i].y);
		if (collision::playerBodyOverlaps(*player, rect) && playerDamage(player, SPIKE_DAMAGE_HP, HAZARD_SOURCE_X))
			return;
	}

	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		const Crusher& c = crushers[i];
		if (c.offset <= c.previousOffset)
			continue;
		const Point& sp = crusherSpawns[i];
		const Rect base = pixelRect(translated(CRUSHER_BASE, sp.x, sp.y + c.offset));
		if (!collision::overlap(body, base) || body.top < base.top)
			continue;
		const float pushedFeet = base.bottom + PLAYER_HITBOX_HEIGHT;
		if (worldBoxSolid(body.left, base.bottom, body.right, pushedFeet))
			playerKill(player, sp.x);
		else
			player->y = pushedFeet;
		return;
	}
}

void startCrushers()
{
	s_crushRequested = loaded();
}

void destroyPlatform()
{
	if (!loaded())
		return;
	// destroyable_platform.gd: 5 explosions at (posX + 20, posY) + 6 broken parts.
	constexpr struct { float dx, dy; bool flip; } blasts[] = {
		{ 5.0f, 5.0f, true }, { 35.0f, 0.0f, false },
		{ -40.0f, -5.0f, true }, { -40.0f, 0.0f, false }, { -70.0f, 5.0f, true },
	};
	for (int i = 0; i < DESTROYABLE_PLATFORM_COUNT; ++i)
	{
		if (destroyablePlatformGone[i])
			continue;
		destroyablePlatformGone[i] = true;
		const Point& pos = destroyablePlatformSpawns[i];
		for (const auto& b : blasts)
			spawnExplosion(pos.x + b.dx, pos.y + b.dy, b.flip);
		enemySpawnDebrisParts(pos.x, pos.y, destroyablePlatformParts, DEBRIS_SIGMA1_GIMMICKS);
	}
	bindAllSolids(s_vicinity);
}

void explodeSpikes(const Player& player)
{
	if (!loaded())
		return;
	const Point origin = { player.x - SIGMA1_PLAYER_ORIGIN_X, player.y };
	for (int i = 0; i < EXPLODING_SPIKE_COUNT; ++i)
	{
		ExplodingSpike& sp = explodingSpikes[i];
		if (sp.mode != SpikeMode::Live)
			continue;
		const float dx = explodingSpikeSpawns[i].x - origin.x;
		const float dy = explodingSpikeSpawns[i].y - origin.y;
		if (dx * dx + dy * dy < SPIKE_EXPLODE_DIST * SPIKE_EXPLODE_DIST)
			sp.mode = SpikeMode::Fusing;
	}
}

void selfDestructPlatforms()
{
	if (!loaded())
		return;
	bool sounded = false;
	for (FallingBlock& b : fallingBlocks)
	{
		if (b.phase == FallPhase::Ready || b.phase == FallPhase::Warning)
		{
			b.phase = FallPhase::Falling;
			b.timer = 0;
			sounded = true;
		}
	}
	if (sounded)
		audioPlaySfx(SFX_FALLING_BLOCK);
}

void refreshSolids()
{
	if (loaded())
		bindAllSolids(s_vicinity);
}

void trace(BusterSweep& sweep)
{
	if (!loaded() || s_worldFrozen)
		return;
	for (int i = 0; i < BOX_COUNT; ++i)
	{
		if (boxes[i].hp <= 0 || (sweep.desertHits && (sweep.desertHits[i / 32] & (1u << (i % 32)))))
			continue;
		const Rect hurt = translated(isLargeBox(i) ? LARGE_BOX_HURT : BOX_HURT, boxes[i].pos.x, boxes[i].pos.y);
		sweep.test(hurt.left, hurt.top, hurt.right, hurt.bottom, BUSTER_SIGMA1_GIMMICK, i, false);
	}
}

int hp(int index)
{
	return index >= 0 && index < BOX_COUNT ? boxes[index].hp : 0;
}

bool hit(int index, int damage, WeaponId)
{
	if (s_worldFrozen || index < 0 || index >= BOX_COUNT || damage <= 0 || boxes[index].hp <= 0)
		return false;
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
		bindAllSolids(s_vicinity);
	}
	return false;
}

} } // namespace sigma1::gimmicks
