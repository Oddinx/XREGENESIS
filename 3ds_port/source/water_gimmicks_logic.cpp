#include "water_gimmicks_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>

#include "audio.h"
#include "camera.h"
#include "props.h"
#include "stage.h"
#include "water_progression.h"

namespace water { namespace gimmicks {

Ship shipState[SHIPS];
Rider riderState[RIDERS];
Spike spikeState[SPIKES];
Lamp lampState[LAMPS];
float ambientTime;

namespace {

using collision::Rect;
constexpr int SHIP_HP = 64, PIPE_HP = 24, RIDER_HP = 36, RIDER_GLASS_HP = 18;
constexpr float SHIP_TRAVEL = 6, SHIP_SPEED = 8, SHIP_SINK_ACCEL = 0.2f;
// sound_manager.tscn enemyShotFiredSFX.
constexpr float SHIP_SETTLE_SOUND_RANGE = 799.0f, SHIP_SETTLE_SOUND_ATTENUATION = 0.50000006f;
constexpr int PIPE_DAMAGE = 6, RIDER_CONTACT_DAMAGE = 6;
constexpr int SPIKE_DAMAGE_HP = 99;
constexpr int FLASH_TICKS = 6, PIPE_EXPLODE_TICKS = 6, PIPE_END_TICKS = 72, SHIP_EXPLODE_TICKS = 24;
constexpr int BOMB_PERIODS[] = { 210, 150, 270 };
constexpr float BOMB_OFFSET_X[] = { 0, 15, -15 };
constexpr float BOMB_OFFSET_Y = -32;
constexpr float RIDER_TRAVEL = 425, RIDER_SPEED = 180, RIDER_FALL_SPEED = 50;
constexpr int RIDER_SHOOT_TICKS = 60, BRACE_BURST_TICKS = 12, BRACE_BURSTS = 14;
constexpr float LAMP_ANGLES[] = { 0, 3, 6, 9, 6, 3, 0, -3, -6, -9, -6, -3 };
constexpr float DEGREES_TO_RADIANS = 0.01745329252f;
constexpr float LAMP_CULL_MARGIN = 300; // Covers the offset and diagonal reach of the rotated beam.
constexpr float SOLID_NEIGHBORHOOD = 96;
constexpr int HULL_STRIPS = sizeof(shipHull) / sizeof(*shipHull);

Rect s_solids[SHIPS * (HULL_STRIPS + 1) + RIDERS + EARTH_PLATFORMS];
StageDeck s_decks[SHIPS + RIDERS];
float s_solidX;

Rect pixelRect(const Rect& box, float x, float y)
{
	return { std::ceil(box.left + x), std::ceil(box.top + y),
	         std::ceil(box.right + x), std::ceil(box.bottom + y) };
}

bool closeToPlayerX(const Rect& box)
{
	return box.left <= s_solidX + SOLID_NEIGHBORHOOD && box.right >= s_solidX - SOLID_NEIGHBORHOOD;
}

void bindCollision()
{
	int solidCount = 0, deckCount = 0;
	for (int i = 0; i < SHIPS; ++i)
	{
		const Ship& ship = shipState[i];
		const float x = ships[i].pos.x;
		const Rect top = pixelRect(SHIP_DECK, x, ship.y);
		if (!ship.active || !closeToPlayerX(top))
			continue;
		s_decks[deckCount++] = { top.left, top.right, std::ceil(SHIP_DECK.top + ship.previousY), top.top };
		s_solids[solidCount++] = top;
		for (const Rect& strip : shipHull)
		{
			const Rect solid = pixelRect(strip, x, ship.y);
			if (closeToPlayerX(solid))
				s_solids[solidCount++] = solid;
		}
	}
	for (int i = 0; i < RIDERS; ++i)
	{
		const Rider& rider = riderState[i];
		const Rect brace = pixelRect(BRACE_SOLID, riders[i].transform.pos.x, rider.y);
		if (!rider.gone && closeToPlayerX(brace))
		{
			s_solids[solidCount++] = brace;
			s_decks[deckCount++] = { brace.left, brace.right, std::ceil(BRACE_SOLID.top + rider.previousY), brace.top };
		}
	}
	solidCount += bindEarthSolids(s_solids + solidCount, s_solidX - SOLID_NEIGHBORHOOD, s_solidX + SOLID_NEIGHBORHOOD);
	worldBindStageSolids(s_solids, solidCount);
	worldBindStageDecks(s_decks, deckCount);
}

Point riderCab(int i)
{
	return { riders[i].transform.pos.x + riderState[i].x, riderState[i].y + RIDER_START.y };
}

void stepBombTimers(Ship& ship, float x, const Player& player)
{
	for (int type = 0; type < 3; ++type)
	{
		if (--ship.bombTimer[type] != 0)
			continue;
		ship.bombTimer[type] = BOMB_PERIODS[type];
		for (int p = 0; p < PIPES; ++p)
		{
			const Point pipe = { x + pipes[p].pos.x, ship.y + pipes[p].pos.y };
			if (ship.pipeHp[p] > 0 && std::abs(player.x - WATER_PLAYER_ORIGIN_X - pipe.x) < 900 &&
			    std::abs(player.y - pipe.y) < 500)
				launchBomb({ pipe.x + BOMB_OFFSET_X[type], pipe.y + BOMB_OFFSET_Y }, type);
		}
	}
}

void stepPipes(Ship& ship, float x)
{
	for (int p = 0; p < PIPES; ++p)
		if (ship.pipeHp[p] <= 0 && !ship.pipeStarted[p])
		{
			ship.pipeStarted[p] = ship.pipeFlash[p] = true;
			ship.pipesEnd = PIPE_END_TICKS + 1;
			ship.pipesExplode = PIPE_EXPLODE_TICKS + 1;
		}
	if (ship.pipesEnd <= 0)
		return;
	const bool end = --ship.pipesEnd == 0;
	const bool burst = --ship.pipesExplode == 0;
	if (burst)
		ship.pipesExplode = PIPE_EXPLODE_TICKS;
	for (int p = 0; p < PIPES; ++p)
	{
		if (!ship.pipeStarted[p] || ship.pipeGone[p])
			continue;
		const Point pipe = { x + pipes[p].pos.x, ship.y + pipes[p].pos.y };
		if (end)
		{
			ship.pipeGone[p] = true;
			for (unsigned d = 0; d < sizeof(pipeDebris) / sizeof(*pipeDebris); ++d)
				vfxSpawnDebris(pipeDebris[d], pipe.x, pipe.y, d % 2 ? -1 : 1, DEBRIS_WATER_GIMMICKS);
		}
		else if (burst && enemyNearView(pipe.x, pipe.y, 88))
		{
			const float bx = pipe.x + randomBetween(-15, 15), by = pipe.y + randomBetween(-15, 65);
			spawnExplosion(bx, by, true);
			spawnExplosion(bx, by, false);
		}
	}
}

void stepShip(Ship& ship, Point spawn, const Player& player)
{
	ship.previousY = ship.y;
	if (!ship.active)
		return;
	if (!enabledInView(SHIP_ENABLER, spawn.x, ship.y))
		return;
	if (ship.flash > 0 && --ship.flash == 0)
	{
		ship.mainFlash = false;
		for (int p = 0; p < PIPES; ++p)
			ship.pipeFlash[p] = ship.pipeStarted[p];
	}
	if (!ship.sinking)
	{
		if (std::abs(ship.y - spawn.y) >= SHIP_TRAVEL)
			ship.direction = -ship.direction;
		ship.y += ship.direction * SHIP_SPEED * STEP;
		if (ship.hp <= 0)
		{
			ship.sinking = true;
			animPlay(ship.anim, SHIP_SINKING);
			ship.sinkingTimer = SHIP_EXPLODE_TICKS + 1;
			for (int& hp : ship.pipeHp)
				hp = 0;
		}
	}
	else if (!ship.settled)
	{
		const int sx = std::round(spawn.x);
		if (stageColumnSolid(sx, std::ceil(ship.y), std::ceil(ship.y + SHIP_RAY.y) + 1))
		{
			ship.settled = true;
			const float gain = shipSoundGain({ spawn.x, ship.y }, SHIP_SETTLE_SOUND_RANGE,
			                                 SHIP_SETTLE_SOUND_ATTENUATION);
			audioPlaySfxAtVolume(SFX_WATER_SHIP_SETTLE, gain);
		}
		else
		{
			ship.y += ship.sinkVelocity * STEP;
			ship.sinkVelocity += SHIP_SINK_ACCEL;
			if (--ship.sinkingTimer == 0)
			{
				ship.sinkingTimer = SHIP_EXPLODE_TICKS;
				spawnExplosion(spawn.x + randomBetween(-300, 300), ship.y + randomBetween(-10, 45), true);
				spawnExplosion(spawn.x + randomBetween(-250, 250), ship.y + randomBetween(-15, 35), false);
			}
		}
	}
	stepPipes(ship, spawn.x);
	stepBombTimers(ship, spawn.x, player);
	animAdvance(ship.anim, anims, animSteps);
}

int riderRay(Point cab, const Player& player)
{
	const Rect body = collision::playerRect(player);
	if (cab.y < body.top || cab.y >= body.bottom || player.hp <= 0)
		return 0;
	if (body.right > cab.x + 11 && body.left < cab.x + RIDER_RAY_RIGHT)
		return 1;
	if (body.left < cab.x - 11 && body.right > cab.x + RIDER_RAY_LEFT)
		return -1;
	return 0;
}

void explodeRider(int i)
{
	Rider& rider = riderState[i];
	if (rider.exploding)
		return;
	rider.exploding = true;
	rider.braceCountdown = BRACE_BURST_TICKS;
	const Point cab = riderCab(i);
	for (int p = 0; p < 2; ++p)
		spawnExplosion(cab.x + randomBetween(-10, 10), cab.y + randomBetween(-25, 25), p == 0);
	for (unsigned d = 0; d < sizeof(riderDebris) / sizeof(*riderDebris); ++d)
		vfxSpawnDebris(riderDebris[d], cab.x, cab.y, d % 2 ? -1 : 1, DEBRIS_WATER_GIMMICKS);
}

void stepBrace(Rider& rider, float x)
{
	rider.fallVelocity += (RIDER_FALL_SPEED - rider.fallVelocity) * STEP;
	rider.y += rider.fallVelocity * STEP;
	if (--rider.braceCountdown != 0)
		return;
	rider.braceCountdown = BRACE_BURST_TICKS;
	spawnExplosion(x + randomBetween(-225, 225), rider.y + randomBetween(10, 30), true);
	if (++rider.braceBursts < BRACE_BURSTS)
		return;
	// Piece number, local X and direction, in zontal_rider.gd order.
	const int pieces[][3] = {
		{1,-200,1}, {3,200,-1}, {2,-100,1}, {2,-100,-1}, {3,-50,1}, {1,50,-1}, {3,0,-1},
		{2,-175,1}, {1,175,-1}, {2,-75,-1}, {3,75,1}, {1,-225,1}, {2,225,-1},
		{4,-200,-1}, {4,-150,1}, {4,-100,-1}, {4,-50,1}, {4,0,-1}, {4,50,1}, {4,100,-1}, {4,150,1}, {4,200,-1},
	};
	for (const auto& piece : pieces)
		vfxSpawnDebris(braceDebris[piece[0] - 1], x + piece[1], rider.y, piece[2], DEBRIS_WATER_GIMMICKS);
	rider.gone = true;
}

void stepRider(int i, const Player& player)
{
	Rider& rider = riderState[i];
	rider.previousY = rider.y;
	const float x = riders[i].transform.pos.x;
	if (rider.gone || (!rider.exploding && !enabledInView(RIDER_ENABLER, x, rider.y)))
		return;
	animAdvance(rider.anim, anims, animSteps);
	animAdvance(rider.brace, anims, animSteps);
	if (rider.muzzle.id >= 0 && animAdvance(rider.muzzle, anims, animSteps))
		rider.muzzle.id = -1;
	if (rider.flash)
		--rider.flash;
	if (rider.hp <= 0 && !rider.exploding)
		explodeRider(i);
	if (rider.exploding)
	{
		stepBrace(rider, x);
		return;
	}
	const Point cab = riderCab(i);
	const int ray = riderRay(cab, player);
	if (!rider.started)
		rider.started = ray != 0;
	else if (!rider.broken)
	{
		if (rider.x >= RIDER_START.x + RIDER_TRAVEL)
			rider.direction = -1;
		else if (rider.x <= RIDER_START.x)
			rider.direction = 1;
		const float speed = RIDER_SPEED * riders[i].speedFactor * (ray ? 1.5f : 1.0f);
		rider.x = std::round(rider.x + rider.direction * speed * STEP);
	}
	if (rider.broken && --rider.shoot == 0)
	{
		rider.shoot = RIDER_SHOOT_TICKS;
		if (ray && launchBolt({ cab.x + ray * 10, cab.y - 5 }, ray))
		{
			rider.muzzle = { BOLT_FLASH, 0, 0, false };
			rider.muzzleLeft = ray < 0;
			audioPlaySfx(SFX_ENEMY_SOUND2);
			cameraShake(1.0f);
		}
	}
}

void stepSpike(int i)
{
	Spike& spike = spikeState[i];
	if (spike.mode != SpikeMode::Fusing || --spike.timer > 0)
		return;
	const auto& pos = spikes[i].pos;
	spawnExplosion(pos.x + randomBetween(-4, 4), pos.y + randomBetween(10, 35), randomBetween(0, 1));
	vfxSpawnDebris(spikeDebris[0], pos.x, pos.y - 9, 1, DEBRIS_WATER_GIMMICKS);
	vfxSpawnDebris(spikeDebris[1], pos.x + 1, pos.y - 12, 1, DEBRIS_WATER_GIMMICKS);
	vfxSpawnDebris(spikeDebris[1], pos.x - 2, pos.y + 8, -1, DEBRIS_WATER_GIMMICKS);
	spike.mode = SpikeMode::Gone;
}

void tracePart(BusterSweep& sweep, int index, const Rect& rect)
{
	sweep.test(rect.left, rect.top, rect.right, rect.bottom, BUSTER_WATER_GIMMICK, index, false);
}

void traceShips(BusterSweep& sweep, unsigned hits)
{
	for (int i = 0; i < SHIPS; ++i)
	{
		const int target = i * SHIP_PARTS;
		const Ship& ship = shipState[i];
		if (!ship.active || ship.hp <= 0 || ((hits >> target) & ((1u << SHIP_PARTS) - 1)))
			continue;
		const float x = ships[i].pos.x, y = ship.y;
		tracePart(sweep, target, translated(SHIP_DAMAGE, x, y));
		if (!sweep.homing)
			for (int p = 0; p < PIPES; ++p)
				if (ship.pipeHp[p] > 0)
					tracePart(sweep, target + 1 + p, translated(pipes[p].damage, x, y));
	}
}

} // namespace

bool enabledInView(const collision::Rect& bounds, float x, float y)
{
	return x + bounds.left < cameraRight() && x + bounds.right > cameraLeft() &&
	       y + bounds.top < cameraBottom() && y + bounds.bottom > cameraTop();
}

int randomBetween(int low, int high)
{
	return low + std::rand() % (high - low + 1);
}

void spawnExplosion(float x, float y, bool flip)
{
	if (!enemyNearView(x, y, 52))
		return;
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnExplosion(x, y - 30.0f, flip); // enemy_explosion.gd sprite offset.
}

void unbind()
{
	worldBindStageSolids(nullptr, 0);
	worldBindStageDecks(nullptr, 0);
	enemyShotsReset();
}

void reset(const Player& player, bool finalCheckpoint)
{
	for (int i = 0; i < SHIPS; ++i)
	{
		Ship& ship = shipState[i];
		ship = {};
		ship.active = true;
		ship.y = ship.previousY = ships[i].pos.y;
		ship.sinkVelocity = 1;
		ship.hp = SHIP_HP;
		ship.direction = -1;
		ship.anim = { SHIP_IDLE, 0, 7, false };
		for (int& hp : ship.pipeHp)
			hp = PIPE_HP;
		std::copy(std::begin(BOMB_PERIODS), std::end(BOMB_PERIODS), ship.bombTimer);
	}
	for (int i = 0; i < RIDERS; ++i)
	{
		Rider& rider = riderState[i];
		rider = {};
		rider.x = RIDER_START.x;
		rider.y = rider.previousY = riders[i].transform.pos.y;
		rider.direction = 1;
		rider.hp = RIDER_HP;
		rider.anim.id = RIDER_IDLE;
		rider.brace.id = BRACE_IDLE;
		rider.muzzle.id = -1;
	}
	for (Spike& spike : spikeState)
		spike = { SpikeMode::Live, randomBetween(1, 60) };
	for (Lamp& lamp : lampState)
		lamp = { { LAMP_SWING, 0, 0, false }, 0 };
	resetEarth(finalCheckpoint);
	ambientTime = 0;
	s_solidX = player.x;
	bindCollision();
	bindShots();
}

void freeShip()
{
	if (!loaded())
		return;
	for (Ship& ship : shipState)
		ship.active = false;
	bindCollision();
}

float sinkingHullPush(float x, float y, float radius)
{
	float push = 0.0f;
	for (int i = 0; i < SHIPS; ++i)
	{
		const Ship& ship = shipState[i];
		if (!ship.active || !ship.sinking || ship.y <= ship.previousY)
			continue;
		const float sx = ships[i].pos.x;
		if (x + radius <= sx + SHIP_DECK.left || x - radius >= sx + SHIP_DECK.right)
			continue;

		for (const Rect& strip : shipHull)
		{
			const float dx = std::max(0.0f, std::max(std::ceil(sx + strip.left) - x,
			                                        x - std::ceil(sx + strip.right)));
			if (dx >= radius)
				continue;
			const float previousBottom = std::ceil(ship.previousY + strip.bottom);
			const float bottom = std::ceil(ship.y + strip.bottom);
			if (bottom <= previousBottom)
				continue;
			const float extent = std::sqrt(radius * radius - dx * dx);
			if (y + extent > previousBottom && y - extent < bottom)
				push = std::max(push, bottom - (y - extent));
		}
	}
	return push;
}

bool circleTouchesStaticSpikes(float x, float y, float radius)
{
	for (const WorldRect& rect : waterSpikeRects)
	{
		const float dx = std::max(0.0f, std::max(rect.left - x, x - rect.right));
		const float dy = std::max(0.0f, std::max(rect.top - y, y - rect.bottom));
		if (dx * dx + dy * dy < radius * radius)
			return true;
	}
	return false;
}

void explodeSpikes(const Player& player)
{
	constexpr float RANGE = 800;
	for (int i = 0; i < SPIKES; ++i)
	{
		const float dx = player.x - WATER_PLAYER_ORIGIN_X - spikes[i].pos.x, dy = player.y - spikes[i].pos.y;
		if (spikeState[i].mode == SpikeMode::Live && dx * dx + dy * dy < RANGE * RANGE)
			spikeState[i].mode = SpikeMode::Fusing;
	}
}

void update(const Player& player, bool worldFrozen, bool finalCheckpoint)
{
	if (worldFrozen || !loaded())
		return;
	for (int i = 0; i < SHIPS; ++i)
		stepShip(shipState[i], ships[i].pos, player);
	for (int i = 0; i < RIDERS; ++i)
		stepRider(i, player);
	for (int i = 0; i < SPIKES; ++i)
		stepSpike(i);
	updateEarth(player, finalCheckpoint);
	for (int i = 0; i < LAMPS; ++i)
	{
		const auto& pos = lamps[i].transform.pos;
		if (!enemyNearView(pos.x, pos.y, LAMP_CULL_MARGIN))
			continue;
		Lamp& lamp = lampState[i];
		animAdvance(lamp.anim, anims, animSteps);
		lamp.angle += (LAMP_ANGLES[lamp.anim.frame] * DEGREES_TO_RADIANS - lamp.angle) * 0.1f;
	}
	ambientTime += STEP;
	s_solidX = player.x;
	bindCollision();
}

void damagePlayer(Player* player)
{
	for (int i = 0; i < SPIKES; ++i)
		if (spikeState[i].mode == SpikeMode::Live &&
		    collision::playerBodyOverlaps(*player, translated(SPIKE_DAMAGE, spikes[i].pos.x, spikes[i].pos.y)) &&
		    playerDamage(player, SPIKE_DAMAGE_HP, spikes[i].pos.x))
			return;
	for (int i = 0; i < RIDERS; ++i)
	{
		const Point cab = riderCab(i);
		if (!riderState[i].exploding && collision::playerBodyOverlaps(*player, translated(RIDER_DAMAGE, cab.x, cab.y)) &&
		    playerDamage(player, RIDER_CONTACT_DAMAGE, riders[i].transform.pos.x))
			return;
	}
	for (int i = 0; i < SHIPS; ++i)
		if (shipState[i].active && shipState[i].hp > 0)
			for (int p = 0; p < PIPES; ++p)
				if (shipState[i].pipeHp[p] > 0 &&
				    collision::playerBodyOverlaps(*player, translated(pipes[p].damage, ships[i].pos.x, shipState[i].y)) &&
				    playerDamage(player, PIPE_DAMAGE, 99999))
					return;
	touchShots(player);
	if (player->hp <= 0 || player->invulnTimer > 0)
		return;
	for (const WorldRect& spikes : waterSpikeRects)
		if (collision::playerBodyOverlaps(*player, { spikes.left, spikes.top, spikes.right, spikes.bottom }))
		{
			playerDamage(player, SPIKE_DAMAGE_HP, 999999);
			return;
		}
}

void trace(BusterSweep& sweep)
{
	if (!loaded())
		return;
	const unsigned hits = sweep.desertHits ? sweep.desertHits[0] : 0;
	traceShips(sweep, hits);
	for (int i = 0; i < RIDERS; ++i)
		if (riderState[i].hp > 0 && !(hits & (1u << (FIRST_RIDER + i))))
		{
			const Point cab = riderCab(i);
			tracePart(sweep, FIRST_RIDER + i, translated(RIDER_DAMAGE, cab.x, cab.y));
		}
	if (!sweep.homing)
		traceBombs(sweep);
}

bool hitShipWithTelly(BusterSweep& sweep, int damage)
{
	if (!loaded())
		return false;
	traceShips(sweep, 0);
	if (sweep.target != BUSTER_WATER_GIMMICK)
		return false;
	hit(sweep.index, damage);
	return true;
}

int hp(int index)
{
	if (index >= FIRST_BOMB)
		return enemyShotAt(index - FIRST_BOMB).active ? 1 : 0;
	if (index >= FIRST_RIDER)
		return riderState[index - FIRST_RIDER].hp;
	const Ship& ship = shipState[index / SHIP_PARTS];
	const int part = index % SHIP_PARTS;
	return part ? ship.pipeHp[part - 1] : ship.hp;
}

bool hit(int index, int damage)
{
	if (damage <= 0 || hp(index) <= 0)
		return false;
	if (index >= FIRST_BOMB)
	{
		detonateBomb(enemyShotAt(index - FIRST_BOMB));
		return false;
	}
	if (index < FIRST_RIDER)
	{
		Ship& ship = shipState[index / SHIP_PARTS];
		const int part = index % SHIP_PARTS;
		(part ? ship.pipeHp[part - 1] : ship.hp) -= damage;
		(part ? ship.pipeFlash[part - 1] : ship.mainFlash) = true;
		if (!ship.flash)
			ship.flash = FLASH_TICKS;
		return false; // Hull and brace solids stay in place during their defeat sequences.
	}
	const int i = index - FIRST_RIDER;
	Rider& rider = riderState[i];
	rider.hp -= damage;
	if (!rider.flash)
		rider.flash = FLASH_TICKS;
	if (!rider.broken && rider.hp <= RIDER_GLASS_HP)
	{
		rider.broken = true;
		rider.shoot = RIDER_SHOOT_TICKS;
		animPlay(rider.anim, RIDER_BROKEN);
		audioPlaySfx(SFX_ICE_BREAK);
		const Point cab = riderCab(i);
		for (int j = 0; j < 8; ++j)
			vfxSpawnDebris(glassDebris[(j / 2) % 2], cab.x, cab.y, j % 2 ? -1 : 1, DEBRIS_WATER_GIMMICKS);
	}
	else if (rider.hp <= 0)
		explodeRider(i);
	return false;
}

} }
