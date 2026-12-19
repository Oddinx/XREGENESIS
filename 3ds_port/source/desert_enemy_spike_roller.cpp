#include <math.h>

#include "desert_enemy_internal.h"

namespace desert { namespace enemies {
namespace {

constexpr int SPIKE_ROLLER_HP = 12;
constexpr int SPIKE_ROLLER_DAMAGE = 4;
constexpr float SPEED = 120.0f;
constexpr int TURN_TICKS = 18;
constexpr int BOUNCE_CHECK_TICKS = 240;
constexpr WalkerBody BODY = { 12.0f, 48, 0.0f, 0.0f };

void init(Enemy& e, const Player&)
{
	e.dir = -1;
	animPlay(e.anim, SPIKE_ROLLER_WALK);
	e.timer2 = BOUNCE_CHECK_TICKS;
	e.flag = false;  // turning
	e.flag2 = false; // bouncing
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
}

void update(Enemy& e, const Player&, float dt)
{
	if (e.flag)
	{
		e.vx *= 0.5f;
		enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, e.vx, dt, BODY, true);
		advance(e.anim);
		if (--e.timer1 == 0)
		{
			e.dir = -e.dir;
			e.flag = false;
			animPlay(e.anim, SPIKE_ROLLER_WALK);
		}
		return;
	}

	if (e.flag2)
	{
		e.vx *= 0.5f;
		enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, e.vx, dt, BODY, true);
		if (advance(e.anim))
		{
			e.flag2 = false;
			animPlay(e.anim, SPIKE_ROLLER_WALK);
		}
		return;
	}

	if (--e.timer2 <= 0)
	{
		e.timer2 = BOUNCE_CHECK_TICKS;
		if ((e.spawnIndex + (int)e.x) % 3 == 0)
		{
			e.flag2 = true;
			e.vx = 0.0f;
			animPlay(e.anim, SPIKE_ROLLER_BOUNCE);
			return;
		}
	}

	e.vx += (e.dir * SPEED - e.vx) * 0.1f;
	if (enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, e.vx, dt, BODY, true))
	{
		e.flag = true;
		e.timer1 = TURN_TICKS;
		e.vx = 0.0f;
		animPlay(e.anim, SPIKE_ROLLER_TURN);
		return;
	}
	if (++e.timer3 % 8 == 0 && e.grounded)
		smoke(e.x - e.dir * 10.0f, e.y - 4.0f, e.dir > 0);
	advance(e.anim);
}

EnemyHurtBox hurtBox(const Enemy& e)
{
	return { e.x, e.y - 26.0f, 12.0f, 26.0f };
}

} // namespace

const EnemyDef SPIKE_ROLLER_DEF = {
	.hp = SPIKE_ROLLER_HP, .contactDamage = SPIKE_ROLLER_DAMAGE,
	.init = init, .update = update, .hurtBox = hurtBox,
	.debris = [](const Enemy& e) { debris(e, spike_rollerDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		drawClip(e.anim, c.x, c.y - 28.0f, e.dir > 0, c.tint);
	},
	.drawMargin = 32.0f,
};

} }
