#include <math.h>

#include "props.h"
#include "swamp_enemy_internal.h"

namespace swamp { namespace enemies {
namespace {

constexpr float CHASE_SPEED = 80.0f;
constexpr float RETURN_SPEED = 100.0f;
constexpr float CHASE_RANGE = 200.0f;
constexpr int SPAWN_REST_TICKS = 90;
constexpr int REST_TICKS = 150;
constexpr int GIVE_UP_TICKS = 180;
constexpr int SMOKE_TICKS = 12;

void init(Enemy& e, const Player&)
{
	animPlay(e.anim, BAT_FLY);
	e.timer1 = SPAWN_REST_TICKS;
}

bool atCeiling(const Enemy& e)
{
	return worldBoxSolid(e.x - 2.0f, e.y - 15.0f, e.x + 2.0f, e.y - 12.0f);
}

void rest(Enemy& e, Clip anim)
{
	e.vx = e.vy = 0.0f;
	animPlay(e.anim, anim);
	e.timer1 = REST_TICKS;
	e.timer2 = 0;
	e.timer3 = 0;
}

void update(Enemy& e, const Player& player, float dt)
{
	if (e.timer1 > 0)
	{
		if (--e.timer1 == 0)
			e.flag = false;
		advance(e.anim);
		return;
	}
	const float dx = player.x - PLAYER_GODOT_X_OFFSET + 13.0f - e.x;
	const float dy = player.y - 15.0f - e.y;
	const float distance2 = dx * dx + dy * dy;
	if (e.flag)
	{
		if (atCeiling(e))
			rest(e, BAT_IDLE);
		else
			e.vy += (-RETURN_SPEED - e.vy) * 0.8f;
	}
	else if (distance2 < CHASE_RANGE * CHASE_RANGE)
	{
		animPlay(e.anim, BAT_FLY);
		if (++e.timer2 >= GIVE_UP_TICKS || (fabsf(dx) < 3.0f && fabsf(dy) < 3.0f))
		{
			e.flag = true;
			e.vy = -RETURN_SPEED;
		}
		else
		{
			const float speed = CHASE_SPEED / sqrtf(distance2);
			e.vx += (dx * speed - e.vx) * 0.8f;
			e.vy += (dy * speed - e.vy) * 0.8f;
		}
	}
	else
		rest(e, BAT_FLY);

	if (e.timer1 == 0 && ++e.timer3 >= SMOKE_TICKS)
	{
		smoke(e.x - 10.0f, e.y + 20.0f);
		e.timer3 = 0;
	}
	moveFlying(e, dt, 1.0f, -3.0f, 10.0f, 10.0f);
	advance(e.anim);
}

}

const EnemyDef BAT_DEF = {
	.hp = 1, .contactDamage = 1, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x + 1.0f, e.y - 3.0f, 10.0f, 10.0f }; },
	.debris = [](const Enemy& e) { debris(e, batton_boneDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y - 3.0f, false, c.tint); },
	.drawMargin = 24.0f,
};

} }
