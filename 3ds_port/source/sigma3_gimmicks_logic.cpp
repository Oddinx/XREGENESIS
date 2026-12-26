#include "sigma3_gimmicks.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "box_hit.h"
#include "box_stack.h"
#include "camera.h"
#include "collision_rect.h"
#include "pickups.h"
#include "props.h"
#include "sigma3_gimmicks_internal.h"
#include "sigma3_progression.h"
#include "sigma3_stage.h"
#include "stage.h"
#include "vfx.h"

namespace sigma3 { namespace gimmicks {

FallPlatform fallPlatforms[FALL_PLATFORM_COUNT];
Elevator elevators[ELEVATOR_COUNT];
ThinPlatform thinPlatforms[THIN_PLATFORM_COUNT];
Box boxes[BOX_COUNT];
ExplodingSpike explodingSpikes[EXPLODING_SPIKE_COUNT];
PipeSmoke pipeSmokes[PIPE_SMOKE_COUNT];

namespace {

using collision::Rect;

constexpr float STEP = 1.0f / 60.0f;
constexpr float SOLID_MARGIN = 80.0f;
constexpr float FALL_ACCEL = 50.0f, FAN_BRAKE = 0.004f;
constexpr float FALL_HIDE_DISTANCE = 700.0f, FALL_RESET_DISTANCE = 450.0f;
constexpr float BOX_GRAVITY = 980.0f, BOX_MAX_FALL = 600.0f;
constexpr int SMALL_BOX_HP = 4, LARGE_BOX_HP = 8, LARGE_BOX_FUSE = 12;
constexpr float SPIKE_EXPLODE_DIST = 800.0f;
constexpr int SPIKE_DAMAGE_HP = 99;
constexpr float HAZARD_SOURCE_X = 99999.0f;
constexpr int SMOKE_MIN_TICKS = 60, SMOKE_MAX_TICKS = 240;
constexpr float SMOKE_RANGE = 600.0f;

static_assert(BOX_COUNT <= DESERT_SHOT_HIT_WORDS * 32, "Sigma 3 boxes fit in shot hit mask");

constexpr int SOLID_CAPACITY = FALL_PLATFORM_COUNT + ELEVATOR_COUNT + THIN_PLATFORM_COUNT + BOX_COUNT;
constexpr int DECK_CAPACITY = FALL_PLATFORM_COUNT + ELEVATOR_COUNT + THIN_PLATFORM_COUNT;

Rect s_solids[SOLID_CAPACITY];
StageDeck s_decks[DECK_CAPACITY];
int s_boxOrder[BOX_COUNT];
int s_solidCount, s_deckCount;
Rect s_vicinity;
unsigned s_random = 0x51A3C0DEu;
bool s_worldFrozen;
bool s_dropPending;

unsigned nextRand()
{
	s_random = s_random * 1664525u + 1013904223u;
	return s_random >> 16;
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

void appendSolid(const Rect& rect, const Rect& vicinity)
{
	if (collision::overlap(rect, vicinity) && s_solidCount < SOLID_CAPACITY)
		s_solids[s_solidCount++] = rect;
}

void appendNonBoxSolids(const Rect& vicinity)
{
	for (int i = 0; i < FALL_PLATFORM_COUNT; ++i)
		if (fallPlatforms[i].mode != FallMode::Fallen)
			appendSolid(pixelRect(translated(FALL_BODY, fallPlatformSpawns[i].x, fallPlatforms[i].y)), vicinity);
	for (int i = 0; i < ELEVATOR_COUNT; ++i)
		appendSolid(elevatorBody(i), vicinity);
	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
		appendSolid(pixelRect(translated(THIN_PLATFORM_BODY, thinPlatformSpawns[i].pos.x, thinPlatforms[i].y)),
		            vicinity);
}

void bindSolids(const Rect& vicinity)
{
	s_solidCount = 0;
	appendNonBoxSolids(vicinity);
	for (int i = 0; i < BOX_COUNT; ++i)
		if (!boxes[i].gone)
			appendSolid(boxBody(i), vicinity);
	worldBindStageSolids(s_solids, s_solidCount);
}

void spawnExplosion(float x, float y, bool flip)
{
	if (!enemyNearView(x, y, 72.0f))
		return;
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnLitEnemyExplosion(x, y, flip);
}

void scatterBox(int i, float dx, float dy)
{
	const Point pos = boxes[i].pos;
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnLitEnemyExplosion(pos.x + dx, pos.y + dy, true);
	if (isLargeBox(i))
		enemySpawnDebrisParts(pos.x + dx, pos.y + dy, largeBoxParts, DEBRIS_SIGMA3_GIMMICKS);
	else
		enemySpawnDebrisParts(pos.x + dx, pos.y + dy, boxParts, DEBRIS_SIGMA3_GIMMICKS);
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

void stepBoxes(Player* player, const Rect& vicinity)
{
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

void stepFallPlatforms(const Rect& playerBody, Point playerOrigin, const Rect& view,
                       const Rect& vicinity, bool alive)
{
	for (int i = 0; i < FALL_PLATFORM_COUNT; ++i)
	{
		FallPlatform& platform = fallPlatforms[i];
		const Point& spawn = fallPlatformSpawns[i];
		if (platform.mode == FallMode::Fallen)
		{
			const float dx = spawn.x - playerOrigin.x, dy = spawn.y - playerOrigin.y;
			if (dx * dx + dy * dy <= FALL_RESET_DISTANCE * FALL_RESET_DISTANCE)
				continue;
			platform.y = spawn.y;
			platform.speed = 0.0f;
			platform.mode = FallMode::Ready;
		}

		const float oldY = platform.y;
		if (platform.mode == FallMode::Ready &&
		    (s_dropPending || (alive && collision::overlap(view, translated(FALL_NOTIFIER, spawn.x, oldY)) &&
		                      collision::overlap(playerBody, translated(FALL_DETECTOR, spawn.x, oldY)))))
			platform.mode = FallMode::Falling;

		if (platform.mode == FallMode::Falling)
		{
			if (fabsf(platform.y - playerOrigin.y) >= FALL_HIDE_DISTANCE)
			{
				platform.mode = FallMode::Fallen;
				platform.fanSpeed = 1.0f;
				continue;
			}
			platform.y += platform.speed * STEP;
			platform.speed += FALL_ACCEL * STEP;
			platform.fanSpeed = fmaxf(0.0f, platform.fanSpeed - FAN_BRAKE);
		}
		platform.fanTicks += platform.fanSpeed;
		const int ticks = int(platform.fanTicks);
		platform.fanTicks -= ticks;
		if (ticks)
			animAdvance(platform.fan, anims, animSteps, ticks);

		const Rect before = pixelRect(translated(FALL_BODY, spawn.x, oldY));
		const Rect after = pixelRect(translated(FALL_BODY, spawn.x, platform.y));
		if (after.top != before.top &&
		    (collision::overlap(after, vicinity) || collision::overlap(before, vicinity)) &&
		    s_deckCount < DECK_CAPACITY)
			s_decks[s_deckCount++] = { after.left, after.right, before.top, after.top };
	}
	s_dropPending = false;
}

void stepThinPlatforms(const Rect& vicinity)
{
	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
	{
		ThinPlatform& p = thinPlatforms[i];
		const ThinPlatformSpawn& s = thinPlatformSpawns[i];
		p.previousY = p.y;
		if (fabsf(p.y - s.pos.y) >= THIN_PLATFORM_TRAVEL)
		{
			p.direction = -p.direction;
			if (p.direction < 0)
				p.startElevating = true;
		}
		p.y += p.direction * THIN_PLATFORM_SPEED * STEP;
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

void emitElevatorSmoke(float x, float y)
{
	static const int smoke = vfxFindAnim("battonBoneSmoke");
	static const float length = vfxAnimLength(smoke);
	if (smoke < 0)
		return;
	// elevator_large.gd _create_smoke(): three random pairs at y + 17.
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

void stepElevators(Player& player, const Rect& vicinity)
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
				sigma3::onStartLargeElevator(player);
			}
		}
		if (!elev.moving)
			continue;

		const float dy = spawn.pos.y - elev.y;
		if (dy * dy > spawn.travelDistance * spawn.travelDistance)
		{
			elev.moving = false;
			elev.complete = true;
			elev.motorLooping = false;
			audioSetLoop(SFX_MOTOR_LOOP, false);
			audioPlaySfx(SFX_MOTOR_STOP);
			sigma3::onStartVileFight();
			continue;
		}

		const Rect before = elevatorBody(i);
		elev.y -= spawn.speed * STEP;
		const Rect after = elevatorBody(i);
		if (after.top != before.top &&
		    (collision::overlap(after, vicinity) || collision::overlap(before, vicinity)) &&
		    s_deckCount < DECK_CAPACITY)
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
		vfxSpawnDebris(spikeDebris[0], pos.x, pos.y - 9.0f, 1, DEBRIS_SIGMA3_GIMMICKS);
		vfxSpawnDebris(spikeDebris[1], pos.x + 1.0f, pos.y - 12.0f, 1, DEBRIS_SIGMA3_GIMMICKS);
		vfxSpawnDebris(spikeDebris[1], pos.x - 2.0f, pos.y + 8.0f, -1, DEBRIS_SIGMA3_GIMMICKS);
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
	s_random = 0x51A3C0DEu;
	s_worldFrozen = false;
	s_dropPending = false;

	const float fanTicks = FALL_FAN_PROGRESS * animSteps[anims[FALL_FAN_ANIM].start].ticks;
	const int fanWhole = int(fanTicks);
	for (int i = 0; i < FALL_PLATFORM_COUNT; ++i)
		fallPlatforms[i] = {
			fallPlatformSpawns[i].y, 0.0f, 1.0f, fanTicks - fanWhole,
			{ FALL_FAN_ANIM, 0, fanWhole, false }, FallMode::Ready,
		};

	for (int i = 0; i < ELEVATOR_COUNT; ++i)
		elevators[i] = { elevatorSpawns[i].pos.y, 0, 0, false, false, false,
		                 { ELEVATOR_IDLE, 0, 0, false } };

	for (int i = 0; i < THIN_PLATFORM_COUNT; ++i)
	{
		const ThinPlatformSpawn& s = thinPlatformSpawns[i];
		thinPlatforms[i] = {
			s.pos.y, s.pos.y, s.direction, false,
			{ s.direction < 0 ? THIN_JET_ELEVATING : THIN_JET_IDLE, 0, 0, false },
		};
	}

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

	for (ExplodingSpike& sp : explodingSpikes)
		sp = { SpikeMode::Live, randRange(1, 60) };

	for (PipeSmoke& puff : pipeSmokes)
		puff = { PIPE_SMOKE_INITIAL_TICKS, PIPE_SMOKE_INITIAL_TICKS, { PIPE_SMOKE_ANIM, 0, 0, false }, false };

	const Rect fullWorld = { -32768.0f, -32768.0f, 32768.0f, 32768.0f };
	for (int step = 0; step < 90; ++step)
		stepBoxes(nullptr, fullWorld);

	s_vicinity = vicinityOf(player);
	bindSolids(s_vicinity);
	resetArt();
}

void update(Player& player, bool worldFrozen)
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

	const Rect body = collision::playerRect(player);
	const Rect vicinity = vicinityOf(player);
	const Rect view = { float(cameraLeft()), float(cameraTop()), float(cameraRight()), float(cameraBottom()) };
	const Point playerOrigin = { player.x - SIGMA3_PLAYER_ORIGIN_X, player.y };

	s_deckCount = 0;
	stepFallPlatforms(body, playerOrigin, view, vicinity, player.hp > 0);
	stepThinPlatforms(vicinity);
	stepElevators(player, vicinity);
	stepBoxes(&player, vicinity);
	stepExplodingSpikes();
	stepPipeSmoke(playerOrigin);

	s_vicinity = vicinityOf(player);
	bindSolids(s_vicinity);
	worldBindStageDecks(s_decks, s_deckCount);
	stepArt();
}

void damagePlayer(Player* player)
{
	if (!loaded() || s_worldFrozen || player->hp <= 0)
		return;
	for (int i = 0; i < EXPLODING_SPIKE_COUNT; ++i)
	{
		if (explodingSpikes[i].mode != SpikeMode::Live)
			continue;
		const Rect rect = translated(EXPLODING_SPIKE_DAMAGE, explodingSpikeSpawns[i].x, explodingSpikeSpawns[i].y);
		if (collision::playerBodyOverlaps(*player, rect) && playerDamage(player, SPIKE_DAMAGE_HP, HAZARD_SOURCE_X))
			return;
	}
}

void explodeSpikes(const Player& player)
{
	if (!loaded())
		return;
	const Point origin = { player.x - SIGMA3_PLAYER_ORIGIN_X, player.y };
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

void dropPlatforms()
{
	if (loaded())
		s_dropPending = true;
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
		sweep.test(hurt.left, hurt.top, hurt.right, hurt.bottom, BUSTER_SIGMA3_GIMMICK, i, false);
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
		bindSolids(s_vicinity);
	}
	return false;
}

} } // namespace sigma3::gimmicks
