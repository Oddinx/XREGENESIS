#include <math.h>

#include "copter_bomb.h"
#include "props.h"
#include "train_enemy_internal.h"

namespace train::enemies {
namespace {

constexpr float CHASE_SPEED = 85.0f;
constexpr float RETURN_SPEED = 100.0f;
constexpr float CHASE_LIMIT = 150.0f;
constexpr int SPAWN_REST_TICKS = 90;
constexpr int REST_TICKS = 72;
constexpr int SMOKE_TICKS = 12;
enum Phase { CHASE, REST_AFTER_BOMB, RETURN, REST_AT_SPAWN };

const copterBomb::Rules BOMB_RULES = {
	copterBomb::Ground::TopSurface, true,
	[](float x, float y) { vfxSpawnExplosion(x, y); },
};

void move(Enemy& e, float dt, float vx, float vy)
{
	e.vx += (vx - e.vx) * 0.8f;
	e.vy += (vy - e.vy) * 0.8f;
	const float x = e.x + e.vx * dt;
	const float y = e.y + e.vy * dt;
	if (!worldBoxSolid(x - 11.0f, e.y - 10.0f, x + 11.0f, e.y + 12.0f))
		e.x = x;
	if (!worldBoxSolid(e.x - 11.0f, y - 10.0f, e.x + 11.0f, y + 12.0f))
		e.y = y;
	if (++e.timer3 == SMOKE_TICKS)
	{
		e.timer3 = 0;
		smallSmoke(e.x - 8.0f, e.y + 10.0f);
	}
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
		e.state = RETURN;
	else if (e.state == REST_AT_SPAWN)
		e.state = CHASE;

	const float toSpawnX = e.scratch.origin.x - e.x;
	const float toSpawnY = e.scratch.origin.y - e.y;
	if (e.state == RETURN)
	{
		if (fabsf(toSpawnX) <= 2.0f && fabsf(toSpawnY) <= 2.0f)
			rest(e, REST_AT_SPAWN);
		else
			move(e, dt, copysignf(RETURN_SPEED, toSpawnX), copysignf(RETURN_SPEED, toSpawnY));
		return;
	}

	const float dx = player.x - 1.0f - e.x;
	const float dy = player.y - 50.0f - e.y;
	const bool close = fabsf(dx) < 35.0f && fabsf(dy) < 35.0f;
	if (close || fabsf(toSpawnX) > CHASE_LIMIT || fabsf(toSpawnY) > CHASE_LIMIT)
	{
		rest(e, REST_AFTER_BOMB);
		if (fabsf(dy) < 180.0f)
			copterBomb::drop(SHOT_TRAIN_COPTER_BOMB, e.x, e.y - 15.0f, player.x, player.y);
		return;
	}

	const float factor = CHASE_SPEED / hypotf(dx, dy);
	float vy = dy * factor;
	const int column = (int)floorf(e.x);
	const int rayStart = (int)floorf(e.y) + 1;
	if (worldColumnSolid(column, rayStart, rayStart + 46))
		vy = -CHASE_SPEED;
	else if (fabsf(dx) > 100.0f)
		vy *= 0.9f;
	move(e, dt, dx * factor, vy);
}

}

const EnemyDef COPTER_DEF = {
	.hp = 4, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) {
		e.scratch.origin = { e.x, e.y };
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
