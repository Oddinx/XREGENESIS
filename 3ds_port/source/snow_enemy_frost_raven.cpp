#include "snow_enemy_internal.h"

namespace snow { namespace enemies {
namespace {

constexpr float SPEED = 60.0f;
constexpr float DISTANCE = 14.0f;
constexpr float CHECK_RANGE = 200.0f;
constexpr int SHOOT_TICKS = 30;  // shootingTimer 0.5 s
constexpr int CHECK_TICKS = 60;  // checkForPlayerTimer, one second

void init(Enemy& e, const Player&)
{
	animPlay(e.anim, RAVEN_FLY);
	e.scratch.origin.y = e.y;
	e.flag = true; // moving up
}

void playKeepingFrame(Enemy& e, Clip clip)
{
	const int frame = e.anim.frame;
	animPlay(e.anim, clip);
	e.anim.frame = frame;
}

void bob(Enemy& e, float dt)
{
	const float offset = e.y - e.scratch.origin.y;
	if (e.flag)
	{
		if (offset < -DISTANCE)
			e.flag = false;
		else
			e.vy += (-SPEED - e.vy) * dt * 2.0f;
	}
	else if (offset > DISTANCE)
		e.flag = true;
	else
		e.vy += (SPEED - e.vy) * dt * 2.0f;
}

void update(Enemy& e, const Player& player, float dt)
{
	const float px = player.x - PLAYER_GODOT_X_OFFSET;
	if (e.timer2 > 0)
		--e.timer2;
	if (e.timer1 > 0 && --e.timer1 == 0)
	{
		e.flag2 = false;
		playKeepingFrame(e, RAVEN_FLY);
		e.timer2 = CHECK_TICKS;
	}

	if (!e.flag2)
	{
		bob(e, dt);
		const float dx = px - e.x;
		const float dy = player.y - 16.0f - e.y;
		if (dx * dx + dy * dy < CHECK_RANGE * CHECK_RANGE && e.timer1 == 0 && e.timer2 == 0)
			e.flag2 = true;
	}
	else
	{
		e.vy += (0.0f - e.vy) * dt * 2.0f;
		if (e.vy >= -2.0f && e.vy <= 2.0f && e.timer1 == 0)
		{
			e.vy = 0.0f;
			e.timer1 = SHOOT_TICKS;
			playKeepingFrame(e, RAVEN_SHOOT);
			spawnRavenShot(e.x + 16.0f * e.dir, e.y, e.dir);
		}
	}
	e.dir = px + 10.0f < e.x ? -1 : 1;
	moveFlying(e, dt, 0.0f, 0.0f, 4.0f, 2.5f);
	advance(e.anim);
}

}

const EnemyDef FROST_RAVEN_DEF = {
	.hp = 2, .contactDamage = 4, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, 8.75f, 3.75f }; },
	.debris = [](const Enemy& e) { debris(e, frost_ravenDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y - 5.0f, e.dir < 0, c.tint); },
	.drawMargin = 32.0f, .fixedFacing = true,
};

} }
