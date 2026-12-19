#include <math.h>

#include "copter_bomb.h"
#include "props.h"
#include "stage.h"
#include "train_enemy_internal.h"

namespace train::enemies {
namespace {

constexpr float CHASE_SPEED = 85.0f;
constexpr float RETURN_SPEED = 100.0f;
constexpr float CHASE_LIMIT = 150.0f;
constexpr float ATTACK_WINDOW = 35.0f;
constexpr float FALLBACK_BOMB_HEIGHT = 180.0f;
constexpr float BODY_RADIUS = 11.0f;
constexpr int RAY_LENGTH = 46;
constexpr int LANE_STEP = 8;
constexpr int SPAWN_REST_TICKS = 90;
constexpr int REST_TICKS = 72;
constexpr int GIVE_UP_TICKS = 240; // giveUpTimer in copter.tscn
constexpr int SMOKE_TICKS = 12;
enum Phase { CHASE, REST_AFTER_BOMB, RETURN, REST_AT_SPAWN };

const copterBomb::Rules BOMB_RULES = {
	copterBomb::Ground::TopSurface, true,
	[](float x, float y) { vfxSpawnExplosion(x, y); },
};

bool flightBlocked(float x0, float y0, float x1, float y1)
{
	return worldBoxSolid(fminf(x0, x1) - BODY_RADIUS, fminf(y0, y1) + 1.0f - BODY_RADIUS,
	                     fmaxf(x0, x1) + BODY_RADIUS, fmaxf(y0, y1) + 1.0f + BODY_RADIUS);
}

void move(Enemy& e, float dt)
{
	const float x = e.x + e.vx * dt;
	const float y = e.y + e.vy * dt;
	if (!flightBlocked(x, e.y, x, e.y))
		e.x = x;
	else
		e.vx = 0.0f;
	if (!flightBlocked(e.x, y, e.x, y))
		e.y = y;
	else
		e.vy = 0.0f;
	if (++e.timer3 == SMOKE_TICKS)
	{
		e.timer3 = 0;
		smallSmoke(e.x - 8.0f, e.y + 10.0f);
	}
}

void steer(Enemy& e, float dt, float x, float y, float speed, bool checkGround, float playerX)
{
	const float dx = x - e.x;
	const float dy = y - e.y;
	const float distance = hypotf(dx, dy);
	const float factor = distance > 0.0f ? speed / fmaxf(distance, speed * dt) : 0.0f;
	e.vx += (dx * factor - e.vx) * 0.8f;
	e.vy += (dy * factor - e.vy) * 0.8f;
	if (checkGround)
	{
		const int rayStart = (int)floorf(e.y) + 1;
		if (worldColumnSolid((int)floorf(e.x), rayStart, rayStart + RAY_LENGTH + 1))
			e.vy += (-CHASE_SPEED - e.vy) * 0.8f;
		else if (fabsf(playerX - e.x) > 100.0f)
			e.vy *= 0.9f;
	}
	move(e, dt);
}

int findLane(const Enemy& e, float targetY)
{
	// Look for a column wide enough for the body, with a clear approach from its current altitude.
	const int center = (int)roundf(e.x);
	for (int offset = LANE_STEP; offset <= 2.0f * CHASE_LIMIT; offset += LANE_STEP)
	{
		const int candidates[] = { center + offset, center - offset };
		for (int lane : candidates)
		{
			if (fabsf(lane - e.scratch.copter.spawnX) <= CHASE_LIMIT &&
			    !flightBlocked(lane, e.y, lane, targetY) &&
			    !flightBlocked(e.x, e.y, lane, e.y))
				return lane;
		}
	}
	return STAGE_NO_ROW;
}

bool followLane(Enemy& e, float dt, float x, float y, float speed)
{
	CopterState& route = e.scratch.copter;
	if (!route.searchedForLane && fabsf(x - e.x) < ATTACK_WINDOW && fabsf(y - e.y) > BODY_RADIUS &&
	    flightBlocked(e.x, e.y, e.x, y))
	{
		route.laneX = findLane(e, y);
		route.searchedForLane = true;
		if (route.laneX != STAGE_NO_ROW)
		{
			e.vx = e.vy = 0.0f;
			e.timer2 = GIVE_UP_TICKS;
		}
	}
	if (route.laneX == STAGE_NO_ROW)
		return false;

	const float lane = (float)route.laneX;
	if (fabsf(e.x - lane) > 2.0f)
		steer(e, dt, lane, e.y, speed, false, 0.0f);
	else if (fabsf(e.y - y) > 3.0f)
		steer(e, dt, lane, y, speed, false, 0.0f);
	else
	{
		route.laneX = STAGE_NO_ROW;
		e.timer2 = GIVE_UP_TICKS;
		return false;
	}
	return true;
}

void startFlight(Enemy& e, Phase phase)
{
	e.state = phase;
	e.timer2 = GIVE_UP_TICKS;
	e.scratch.copter.laneX = STAGE_NO_ROW;
	e.scratch.copter.searchedForLane = false;
}

void rest(Enemy& e, Phase phase)
{
	e.state = phase;
	e.timer1 = REST_TICKS;
	e.vx = e.vy = 0.0f;
}

void update(Enemy& e, const Player& player, float dt)
{
	advance(e.anim);
	if (e.timer1 > 0 && --e.timer1 != 0)
		return;
	if (e.state == REST_AFTER_BOMB)
		startFlight(e, RETURN);
	else if (e.state == REST_AT_SPAWN)
		startFlight(e, CHASE);

	const CopterState& route = e.scratch.copter;
	const float fromSpawnX = e.x - route.spawnX;
	const float fromSpawnY = e.y - route.spawnY;
	const bool expired = --e.timer2 <= 0;
	if (e.state == RETURN)
	{
		if (expired || (fabsf(fromSpawnX) <= 2.0f && fabsf(fromSpawnY) <= 2.0f))
			rest(e, REST_AT_SPAWN);
		else if (!followLane(e, dt, route.spawnX, route.spawnY, RETURN_SPEED))
			steer(e, dt, route.spawnX, route.spawnY, RETURN_SPEED, false, 0.0f);
		return;
	}

	const float playerX = player.x - PLAYER_GODOT_X_OFFSET;
	const float huntX = playerX + 18.0f;
	const float huntY = player.y - 50.0f;
	const float dy = huntY - e.y;
	const bool close = route.laneX == STAGE_NO_ROW &&
	                   fabsf(huntX - e.x) < ATTACK_WINDOW && fabsf(dy) < ATTACK_WINDOW;
	const bool beyondRange = fabsf(fromSpawnX) > CHASE_LIMIT || fabsf(fromSpawnY) > CHASE_LIMIT;
	if (close || beyondRange || expired)
	{
		rest(e, REST_AFTER_BOMB);
		if (fabsf(dy) < FALLBACK_BOMB_HEIGHT)
			copterBomb::drop(SHOT_TRAIN_COPTER_BOMB, e.x, e.y - 15.0f, playerX, player.y);
		return;
	}

	if (!followLane(e, dt, huntX, huntY, CHASE_SPEED))
		steer(e, dt, huntX, huntY, CHASE_SPEED, true, playerX);
}

}

const EnemyDef COPTER_DEF = {
	.hp = 4, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) {
		e.scratch.copter = { e.x, e.y, STAGE_NO_ROW, false };
		startFlight(e, CHASE);
		e.timer1 = SPAWN_REST_TICKS;
		animPlay(e.anim, COPTER_IDLE);
	},
	.update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, 11.0f, 11.0f }; },
	.debris = [](const Enemy& e) { debris(e.x, e.y, copterDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& ctx) {
		drawClip(e.anim, ctx.x, ctx.y - 5.0f, false, ctx.tint);
	},
	.drawMargin = 32.0f,
};

const ShotDef COPTER_BOMB_DEF = {
	144.0f,
	[](Shot& shot, float dt) { copterBomb::update(shot, dt, BOMB_RULES); },
	[](Shot& shot, Player* player) { copterBomb::touch(shot, player, shot.x, BOMB_RULES); },
	copterBomb::draw, nullptr,
};

}
