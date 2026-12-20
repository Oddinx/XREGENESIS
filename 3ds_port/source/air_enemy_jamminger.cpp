#include <math.h>

#include "air_enemy_internal.h"
#include "enemy_system.h"

namespace air::enemies {
namespace {

// jamminger.gd and jamminger.tscn.
constexpr float FAST_SPEED = 280.0f;
constexpr float SLOW_SPEED = 50.0f;
constexpr float ACCELERATION = 0.2f;
constexpr float SPAWN_X_SHIFT = 50.0f;
constexpr float SPAWN_Y_SHIFT = -140.0f;
constexpr float WAKE_DISTANCE = 120.0f;
constexpr float CHASE_DISTANCE = 80.0f;
constexpr float RETREAT_HEIGHT = 600.0f;
constexpr float FALL_DISTANCE = 300.0f;
constexpr int WAIT_TICKS = 180;
enum Phase { WAIT_FOR_PLAYER, APPROACH, HUNT, RETREAT, GIVE_UP };

float distanceSquared(float x, float y, float tx, float ty)
{
	const float dx = tx - x, dy = ty - y;
	return dx * dx + dy * dy;
}

void steer(Enemy& e, float x, float y, float speed)
{
	const float dx = x - e.x, dy = y - e.y;
	const float distance = sqrtf(dx * dx + dy * dy);
	const float scale = distance > 0.0f ? speed / distance : 0.0f;
	e.vx += (dx * scale - e.vx) * ACCELERATION;
	e.vy += (dy * scale - e.vy) * ACCELERATION;
}

void waitToHunt(Enemy& e)
{
	e.vx = e.vy = 0.0f;
	e.state = HUNT;
	e.timer1 = WAIT_TICKS;
}

void init(Enemy& e, const Player&)
{
	e.scratch.jamminger = { e.x, e.y, 0.0f, 0.0f };
	e.x += SPAWN_X_SHIFT;
	e.y += SPAWN_Y_SHIFT;
	animPlay(e.anim, JAMMINGER_IDLE);
	animPlay(e.anim2, JAMMINGER_PROP);
}

void update(Enemy& e, const Player& player, float dt)
{
	auto& state = e.scratch.jamminger;
	const float playerX = player.x - PLAYER_GODOT_X_OFFSET;
	const float huntX = playerX + 18.0f, huntY = player.y - 16.0f;
	const float toPlayer = distanceSquared(e.x, e.y, huntX, huntY);
	const float playerFromSpawn = distanceSquared(state.spawnX, state.spawnY, huntX, huntY);
	switch (e.state)
	{
		case WAIT_FOR_PLAYER:
			if (playerFromSpawn < WAKE_DISTANCE * WAKE_DISTANCE)
				e.state = APPROACH;
			else if (huntY < e.y)
				e.vy += (FAST_SPEED - e.vy) * ACCELERATION;
			break;
		case APPROACH:
			steer(e, state.spawnX, state.spawnY, FAST_SPEED);
			if (distanceSquared(e.x, e.y, state.spawnX, state.spawnY) < 25.0f ||
			    distanceSquared(e.x, e.y, playerX, player.y) < 400.0f)
				waitToHunt(e);
			break;
		case HUNT:
			if (e.timer1 > 0 && --e.timer1 != 0)
				break;
			if (playerFromSpawn > CHASE_DISTANCE * CHASE_DISTANCE)
				e.state = GIVE_UP;
			else
			{
				steer(e, huntX, huntY, SLOW_SPEED);
				if (toPlayer < 25.0f)
				{
					e.state = RETREAT;
					state.retreatX = e.x - 5.0f;
					state.retreatY = e.y - 40.0f;
				}
			}
			break;
		case RETREAT:
			steer(e, state.retreatX, state.retreatY, FAST_SPEED);
			if (distanceSquared(e.x, e.y, state.retreatX, state.retreatY) < 25.0f)
				waitToHunt(e);
			break;
		case GIVE_UP:
			steer(e, state.spawnX + SPAWN_X_SHIFT, state.spawnY - RETREAT_HEIGHT, FAST_SPEED);
			if (toPlayer > FALL_DISTANCE * FALL_DISTANCE ||
			    (huntY < e.y && toPlayer > WAKE_DISTANCE * WAKE_DISTANCE))
				e.vy += (FAST_SPEED - e.vy) * ACCELERATION;
			break;
	}
	e.x += e.vx * dt;
	e.y += e.vy * dt;
	advance(e.anim);
	advance(e.anim2);
}

}

const EnemyDef JAMMINGER_DEF = {
	.hp = 4, .contactDamage = 1,
	.init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x + 1.0f, e.y - 1.0f, 11.0f, 11.0f }; },
	.debris = [](const Enemy& e) { enemySpawnDebrisParts(e.x, e.y, jammingerDebris, DEBRIS_AIR_ENEMIES); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& ctx) {
		drawClip(e.anim, ctx.x, ctx.y - 1.0f, ctx.tint);
		drawClip(e.anim2, ctx.x, ctx.y - 16.0f, ctx.tint);
	},
	.stayInRange = [](const Enemy& e) {
		const auto& state = e.scratch.jamminger;
		return enemyNearView(e.x, e.y, ENEMY_DESPAWN_MARGIN) ||
		       ((e.state == WAIT_FOR_PLAYER || e.state == APPROACH) &&
		        enemyNearView(state.spawnX, state.spawnY, ENEMY_DESPAWN_MARGIN));
	},
	.drawMargin = 32.0f,
};

}
