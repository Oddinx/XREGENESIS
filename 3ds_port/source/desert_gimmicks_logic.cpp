#include "desert_gimmicks.h"

#include <math.h>

#include "audio.h"
#include "camera.h"
#include "desert_gimmicks_internal.h"
#include "desert_progression.h"
#include "enemy_system.h"
#include "pickups.h"
#include "props.h"
#include "stage.h"

namespace desert { namespace gimmicks {

Falling platforms[sizeof(sandPlatformSpawns) / sizeof(*sandPlatformSpawns)];
Falling blocks[sizeof(fallingBlockSpawns) / sizeof(*fallingBlockSpawns)];
Crusher crushers[sizeof(movingWallSpawns) / sizeof(*movingWallSpawns)];
Target targets[sizeof(targetSpawns) / sizeof(*targetSpawns)];
Sand sand;
VfxStream sandStream;
VfxStream arenaSandStream;

namespace {

constexpr float STEP = 1.0f / 60.0f;
constexpr float PLATFORM_ACCEL_PER_TICK = 3.0f;
constexpr float PLATFORM_TRAVEL = 1000.0f;
constexpr float PLATFORM_RESET_X = 260.0f;
constexpr float BLOCK_INITIAL_SPEED = 40.0f, BLOCK_RESET_SPEED = 100.0f;
constexpr float BLOCK_ACCEL = 140.0f, BLOCK_ONE_WAY_SPEED = 400.0f;
constexpr float BLOCK_RETIRE_Y = 700.0f, BLOCK_RESET_DISTANCE = 450.0f;
constexpr float CRUSHER_SPEED = 220.0f, CRUSHER_DOWN_EASE = 0.08f, CRUSHER_UP_EASE = 0.70f;
constexpr float SAND_INITIAL_SPEED = 0.2f, SAND_PARTICLE_STOP_MARGIN = 300.0f;
constexpr float SOLID_MARGIN = 64.0f;
constexpr float SPINE_RACK_MARGIN = 24.0f; // Covers the 19 px wall probe plus one movement step.
constexpr int WALL_HP = 4, RACK_HP = 6, STANDARD_SPACE_DAMAGE = 6;
constexpr int SHAFT_SOLID_SLOT = 6; // Desert's four doors and two entrance/gallery walls occupy 0–5.
constexpr int PLATFORM_COUNT = sizeof(platforms) / sizeof(*platforms);
constexpr int BLOCK_COUNT = sizeof(blocks) / sizeof(*blocks);
constexpr int CRUSHER_COUNT = sizeof(crushers) / sizeof(*crushers);
constexpr int TARGET_COUNT = sizeof(targets) / sizeof(*targets);
constexpr int SOLID_CAPACITY = PLATFORM_COUNT + BLOCK_COUNT + CRUSHER_COUNT + TARGET_COUNT + 1;
static_assert(TARGET_COUNT <= DESERT_SHOT_HIT_WORDS * 32, "shot history needs one bit per target");

collision::Rect s_solids[SOLID_CAPACITY];
StageDeck s_decks[PLATFORM_COUNT + BLOCK_COUNT];
int s_solidCount, s_deckCount;
unsigned s_random;
bool s_crushRequested;

float randomUnit()
{
	s_random = s_random * 1664525u + 1013904223u;
	return (float)(s_random >> 16) / 65536.0f;
}

bool rayTouches(const Ray& ray, Point pos, const collision::Rect& body)
{
	const float y = pos.y + ray.origin.y;
	const float first = fmaxf(0.0f, (body.bottom - y) / ray.delta.y);
	const float last = fminf(1.0f, (body.top - y) / ray.delta.y);
	if (first > last)
		return false;
	const float x = pos.x + ray.origin.x;
	const float x0 = x + first * ray.delta.x, x1 = x + last * ray.delta.x;
	return fmaxf(x0, x1) >= body.left && fminf(x0, x1) <= body.right;
}

void grains(Point pos, int count, float span, float minVy, float maxVy, float life)
{
	const u32 sandColor = C2D_Color32(214, 184, 115, 205);
	for (int i = 0; i < count; ++i)
	{
		const float x = pos.x + (randomUnit() - 0.5f) * span;
		const float vy = minVy + (maxVy - minVy) * randomUnit();
		vfxSpawnParticle(x, pos.y, 0.0f, vy, 98.0f, life, sandColor, sandColor & 0x00ffffff);
	}
}

void updatePlatform(Falling& platform, Point spawn, const collision::Rect& player, float playerNodeX)
{
	switch (platform.phase)
	{
		case FallPhase::Ready:
			if (collision::overlap(translated(sandPlatformTrigger, spawn), player))
			{
				platform.phase = FallPhase::Warning;
				platform.timer = sandPlatformDelay;
				cameraShake(3.0f);
				grains({ spawn.x + sandPlatformGrains.x, spawn.y + sandPlatformGrains.y },
				       6, 30.0f, -90.61f, -13.42f, 1.0f);
			}
			break;
		case FallPhase::Warning:
			if (--platform.timer == 0)
			{
				platform.phase = FallPhase::Falling;
				audioPlaySfx(SFX_SWAMP_SMASH);
			}
			break;
		case FallPhase::Falling:
			if (platform.offset > PLATFORM_TRAVEL)
				platform.phase = FallPhase::Fallen;
			else
			{
				platform.speed += PLATFORM_ACCEL_PER_TICK;
				platform.offset += platform.speed * STEP;
			}
			break;
		case FallPhase::Fallen:
			if (fabsf(spawn.x - playerNodeX) > PLATFORM_RESET_X)
				platform = {};
			break;
	}
}

void updateBlock(Falling& block, Point spawn, const collision::Rect& body, Point playerNode)
{
	const Point pos = { spawn.x, spawn.y + block.offset };
	switch (block.phase)
	{
		case FallPhase::Ready:
			if (rayTouches(fallingBlockRays[0], pos, body) || rayTouches(fallingBlockRays[1], pos, body))
			{
				block.phase = FallPhase::Warning;
				block.timer = fallingBlockDelay;
				audioPlaySfx(SFX_FALLING_BLOCK);
			}
			break;
		case FallPhase::Warning:
			if (--block.timer == 0)
				block.phase = FallPhase::Falling;
			break;
		case FallPhase::Falling:
			if (fabsf(pos.y - playerNode.y) >= BLOCK_RETIRE_Y)
				block.phase = FallPhase::Fallen;
			else
			{
				block.offset += block.speed * STEP;
				block.speed += BLOCK_ACCEL * STEP;
				block.oneWay = block.speed > BLOCK_ONE_WAY_SPEED;
			}
			break;
		case FallPhase::Fallen:
		{
			const float dx = spawn.x - playerNode.x, dy = spawn.y - playerNode.y;
			if (dx * dx + dy * dy > BLOCK_RESET_DISTANCE * BLOCK_RESET_DISTANCE)
				block = { 0.0f, BLOCK_RESET_SPEED, FallPhase::Ready, 0, false };
			break;
		}
	}
}

void completeSand()
{
	sand.completed = true;
	sand.rising = false;
}

void updateSand(const Player& player, const collision::Rect& body)
{
	if (sand.completed || !collision::overlap(sandEnableBounds,
	     { (float)cameraLeft(), (float)cameraTop(), (float)cameraRight(), (float)cameraBottom() }))
		return;
	if (!sand.rising)
		sand.rising = player.hp > 0 && rayTouches(sandTrigger, {}, body);
	else if (-sand.offset > sandTravel)
		completeSand();
	else
	{
		const float maxStep = sandSpeed * STEP; // Normal difficulty, like the rest of the port.
		sand.offset -= player.hp <= 0 ? maxStep / 6.0f : fminf(sand.speed, maxStep);
		if (sand.speed < maxStep && player.hp > 0)
			sand.speed += STEP * 0.5f;
	}
}

bool crusherFloor(Point spawn, float offset)
{
	const Ray& ray = movingWallFloorRay;
	const int x = (int)floorf(spawn.x + ray.origin.x);
	const float y = spawn.y + offset + ray.origin.y;
	return stageColumnSolid(x, (int)floorf(y), (int)ceilf(y + ray.delta.y) + 1);
}

void updateCrusher(Crusher& crusher, Point spawn)
{
	crusher.previousOffset = crusher.offset;
	switch (crusher.phase)
	{
		case CrusherPhase::Idle: break;
		case CrusherPhase::Warning:
			if (--crusher.timer == 0)
				crusher.phase = CrusherPhase::Descending;
			break;
		case CrusherPhase::Descending:
			if (crusherFloor(spawn, crusher.offset))
			{
				crusher.phase = CrusherPhase::Holding;
				crusher.timer = movingWallReturnDelay;
				crusher.speed = 0.0f;
				audioPlaySfx(SFX_HEAVY_MACHINE);
				cameraShake(3.0f);
				grains({ spawn.x, spawn.y + crusher.offset - 4.0f }, 6, 54.0f, -75.0f, -20.0f, 0.6f);
			}
			else
			{
				crusher.speed += (CRUSHER_SPEED - crusher.speed) * CRUSHER_DOWN_EASE;
				crusher.offset += crusher.speed * STEP;
			}
			break;
		case CrusherPhase::Holding:
			if (--crusher.timer == 0)
				crusher.phase = CrusherPhase::Returning;
			break;
		case CrusherPhase::Returning:
			crusher.speed += (-CRUSHER_SPEED - crusher.speed) * CRUSHER_UP_EASE;
			crusher.offset += crusher.speed * STEP;
			if (crusher.offset <= 0.0f)
				crusher = {};
			break;
	}
}

collision::Rect pixelBounds(const collision::Rect& box)
{
	return { ceilf(box.left), ceilf(box.top), ceilf(box.right), ceilf(box.bottom) };
}

void bindFalling(const collision::Rect& vicinity, const collision::Rect& bounds, Point spawn,
                 const Falling& state, float prevOffset)
{
	const collision::Rect box = translated(bounds, spawn, state.offset);
	if (!collision::overlap(box, vicinity))
		return;
	const collision::Rect pixels = pixelBounds(box);
	if (state.phase != FallPhase::Fallen)
		s_decks[s_deckCount++] = { pixels.left, pixels.right, ceilf(spawn.y + prevOffset + bounds.top), pixels.top };
	if (!state.oneWay)
		s_solids[s_solidCount++] = pixels;
}

collision::Rect targetBody(TargetKind kind)
{
	return kind == Wall ? breakableWallBody : kind == Rack ? smallRackBody : largeRackBody;
}

void bindTargets(const collision::Rect& vicinity)
{
	collision::Rect spineAreas[MAX_ENEMIES];
	int spineCount = 0;
	for (const Enemy& enemy : enemyPool)
	{
		if (enemy.active && enemy.type == ENEMY_SPINE)
			spineAreas[spineCount++] = {
				enemy.x - SPINE_RACK_MARGIN, enemy.y - SPINE_RACK_MARGIN,
				enemy.x + SPINE_RACK_MARGIN, enemy.y + SPINE_RACK_MARGIN,
			};
	}

	for (int i = 0; i < TARGET_COUNT; ++i)
	{
		Target& target = targets[i];
		target.boundSolid = nullptr;
		const TargetSpawn& spawn = targetSpawns[i];
		if (target.hp <= 0)
			continue;
		const collision::Rect box = translated(targetBody(spawn.kind), spawn.pos);
		bool nearby = collision::overlap(box, vicinity);
		if (spawn.kind != Wall)
		{
			for (int spine = 0; !nearby && spine < spineCount; ++spine)
				nearby = collision::overlap(box, spineAreas[spine]);
		}
		if (nearby)
		{
			target.boundSolid = &s_solids[s_solidCount++];
			*target.boundSolid = pixelBounds(box);
		}
	}
}

void bindCrushers(const collision::Rect& vicinity)
{
	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		const Point spawn = movingWallSpawns[i];
		const float offset = crushers[i].offset;
		const collision::Rect base = pixelBounds(translated(movingWallBase, spawn, offset));
		const collision::Rect shaft = pixelBounds(translated(movingWallShaft, spawn, offset));
		if (collision::overlap(base, vicinity))
			s_solids[s_solidCount++] = base;
		propsSetExtraSolid(SHAFT_SOLID_SLOT + i, collision::overlap(shaft, vicinity),
		                   shaft.left, shaft.top, shaft.right, shaft.bottom, false);
	}
}

void updateSolids(const Player& player, bool advance)
{
	const collision::Rect body = collision::playerRect(player);
	const collision::Rect triggerBody = player.hp > 0 ? body : collision::Rect{};
	const collision::Rect vicinity = { body.left - SOLID_MARGIN, body.top - SOLID_MARGIN,
	                                   body.right + SOLID_MARGIN, body.bottom + SOLID_MARGIN };
	const Point playerNode = { player.x - DESERT_PLAYER_ORIGIN_X, player.y };
	s_solidCount = s_deckCount = 0;
	for (int i = 0; i < PLATFORM_COUNT; ++i)
	{
		Falling& platform = platforms[i];
		const float previous = platform.offset;
		if (advance)
			updatePlatform(platform, sandPlatformSpawns[i], triggerBody, playerNode.x);
		bindFalling(vicinity, sandPlatformBody, sandPlatformSpawns[i], platform, previous);
	}
	for (int i = 0; i < BLOCK_COUNT; ++i)
	{
		Falling& block = blocks[i];
		const Point spawn = fallingBlockSpawns[i];
		const float previous = block.offset;
		if (advance && (block.phase != FallPhase::Ready || fabsf(spawn.x - player.x) < SOLID_MARGIN))
			updateBlock(block, spawn, triggerBody, playerNode);
		bindFalling(vicinity, fallingBlockBody, spawn, block, previous);
	}
	bindTargets(vicinity);
	bindCrushers(vicinity);
	if (sand.completed && collision::overlap(sandCompletedBody, vicinity))
		s_solids[s_solidCount++] = pixelBounds(sandCompletedBody);
	worldBindStageSolids(s_solids, s_solidCount);
	worldBindStageDecks(s_decks, s_deckCount);
}

void breakTarget(const TargetSpawn& target)
{
	const Point pos = target.pos;
	if (target.kind == Wall)
	{
		vfxSpawnLitEnemyExplosion(pos.x - 5.0f, pos.y + 5.0f, true);
		vfxSpawnLitEnemyExplosion(pos.x - 5.0f, pos.y - 25.0f, false);
		vfxSpawnLitEnemyExplosion(pos.x + 5.0f, pos.y + 25.0f, true);
		// create_broken_parts offsets in breakable_desert_wall.gd.
		constexpr Point OFFSETS[] = { {0, 0}, {5, -40}, {0, 20}, {-4, -6}, {6, 25}, {0, -35}, {2, 5}, {5, -15} };
		for (unsigned i = 0; i < sizeof(OFFSETS) / sizeof(*OFFSETS); ++i)
			vfxSpawnDebris(wallDebris[i < 2 ? i : 2], pos.x + OFFSETS[i].x, pos.y + OFFSETS[i].y,
			               i == 1 || i == 2 || i == 4 || i == 6 ? 1 : -1, DEBRIS_DESERT_GIMMICKS);
		pickupsTryDropExtraLife(pos.x, pos.y);
	}
	else
	{
		audioPlaySfx(SFX_ICE_BREAK);
		vfxSpawnLitEnemyExplosion(pos.x, pos.y, true);
		for (int i = 0; i < 8; ++i)
			vfxSpawnDebris(rackDebris[i == 0 || i == 5 ? 0 : 1], pos.x, pos.y,
			               i == 1 || i == 3 || i == 6 ? 1 : -1, DEBRIS_DESERT_GIMMICKS);
	}
}

} // namespace

void resetLogic(const Player& player, int checkpoint)
{
	for (Falling& platform : platforms)
		platform = {};
	for (Falling& block : blocks)
		block = { 0.0f, BLOCK_INITIAL_SPEED, FallPhase::Ready, 0, false };
	for (Crusher& crusher : crushers)
		crusher = {};
	for (int i = 0; i < TARGET_COUNT; ++i)
		targets[i] = { targetSpawns[i].kind == Wall ? WALL_HP : RACK_HP, 0, nullptr };
	sand = { 0.0f, SAND_INITIAL_SPEED, false, false };
	if (checkpoint == 3)
	{
		sand.offset = -sandTravel;
		completeSand();
	}
	sandStream = sand.completed ? VfxStream{ 0.0f, -1.0f }
	                           : VfxStream{ shaftSand[0].preprocess, shaftSand[0].preprocess };
	arenaSandStream = { arenaSand[0].preprocess, arenaSand[0].preprocess };
	s_random = 1;
	s_crushRequested = false;
	updateSolids(player, false);
}

void startCrushers()
{
	s_crushRequested = loaded();
}

static void activateCrushers()
{
	s_crushRequested = false;
	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		Crusher& crusher = crushers[i];
		if (crusher.phase != CrusherPhase::Idle)
			continue;
		crusher.phase = CrusherPhase::Warning;
		crusher.timer = movingWallDelay;
		const Point spawn = movingWallSpawns[i];
		grains({ spawn.x + 2.0f, spawn.y - 25.0f }, 4, 54.0f, -35.0f, -15.0f, 0.6f);
	}
	audioPlaySfx(SFX_DESERT_MECHANICAL);
	cameraShake(1.0f);
}

void update(const Player& player, bool worldFrozen)
{
	arenaSandStream.time += STEP;
	arenaSandStream.lastEmission = arenaSandStream.time;
	if (worldFrozen)
		return;
	const collision::Rect body = collision::playerRect(player);
	updateSand(player, body);
	sandStream.time += STEP;
	// Existing grains finish their fall after the outlets stop emitting.
	if (!sand.completed && -sand.offset <= sandTravel - SAND_PARTICLE_STOP_MARGIN)
		sandStream.lastEmission = sandStream.time;
	if (player.hp > 0)
	{
		if (s_crushRequested)
			activateCrushers();
		for (int i = 0; i < CRUSHER_COUNT; ++i)
			updateCrusher(crushers[i], movingWallSpawns[i]);
	}
	for (Target& target : targets)
		if (target.flash > 0)
			--target.flash;
	updateSolids(player, true);
	updateArt();
}

void damagePlayer(Player* player)
{
	if (player->hp <= 0)
		return;
	const collision::Rect body = collision::playerRect(*player);
	const float hazardOffset = sand.offset + (sand.completed ? sandSafeDrop : 0.0f);
	if (collision::overlap(body, translated(sandDeathBody, {}, hazardOffset)))
	{
		playerKill(player, player->x);
		return;
	}
	for (int i = 0; i < CRUSHER_COUNT; ++i)
	{
		const Crusher& crusher = crushers[i];
		if (crusher.offset <= crusher.previousOffset)
			continue;
		const Point spawn = movingWallSpawns[i];
		const collision::Rect base = pixelBounds(translated(movingWallBase, spawn, crusher.offset));
		if (!collision::overlap(body, base) || body.top < base.top)
			continue;
		const float pushedFeet = base.bottom + PLAYER_HITBOX_HEIGHT;
		if (worldBoxSolid(body.left, base.bottom, body.right, pushedFeet))
			playerKill(player, spawn.x);
		else
			player->y = pushedFeet;
		return;
	}
}

void trace(BusterSweep& sweep)
{
	if (!loaded())
		return;
	const float left = fminf(sweep.fromX, sweep.toX) - sweep.halfW - 16.0f;
	const float right = fmaxf(sweep.fromX, sweep.toX) + sweep.halfW + 16.0f;
	for (int i = 0; i < TARGET_COUNT; ++i)
	{
		const TargetSpawn& spawn = targetSpawns[i];
		if (spawn.pos.x > right)
			break;
		if (spawn.pos.x < left || targets[i].hp <= 0 ||
		    (sweep.desertHits && (sweep.desertHits[i / 32] & (1u << (i % 32)))))
			continue;
		const bool wall = spawn.kind == Wall;
		const collision::Rect hurt = translated(wall ? breakableWallHurt :
		                                       spawn.kind == Rack ? smallRackHurt : largeRackHurt, spawn.pos);
		sweep.test(hurt.left, hurt.top, hurt.right, hurt.bottom, BUSTER_DESERT_GIMMICK, i,
		           wall && sweep.weapon != WEAPON_SPACE);
	}
}

int hp(int index)
{
	return targets[index].hp;
}

int shotDamage(int index, const PlayerShot& shot)
{
	return targetSpawns[index].kind == Wall && shot.weapon == WEAPON_SPACE ? STANDARD_SPACE_DAMAGE : shot.damage;
}

bool hit(int index, int damage, WeaponId weapon)
{
	Target& target = targets[index];
	const TargetSpawn& spawn = targetSpawns[index];
	if (target.hp <= 0 || (spawn.kind == Wall && weapon != WEAPON_SPACE))
		return false;
	target.hp -= damage;
	if (target.hp <= 0)
	{
		if (target.boundSolid)
			*target.boundSolid = {};
		breakTarget(spawn);
	}
	else if (target.flash == 0)
		target.flash = rackFlashTicks;
	return false; // The bound slot is cleared in place.
}

} } // namespace desert::gimmicks
