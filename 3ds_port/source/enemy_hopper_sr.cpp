#include <math.h>

#include "props.h"
#include "swamp_enemy_internal.h"

namespace swamp { namespace enemies {
namespace {

constexpr float DASH_SPEED = 220.0f;
constexpr float BOB_SPEED = 40.0f;
constexpr float SHOOT_DISTANCE = 125.0f;
constexpr int IDLE_TICKS = 60;
constexpr int SHOT_COOLDOWN = 360;

void idle(Enemy& e)
{
	animPlay(e.anim, HOPPER_IDLE);
	e.timer1 = IDLE_TICKS;
}

void init(Enemy& e, const Player&)
{
	e.scratch.origin.y = e.y;
	e.flag = true; // bobbing up
	idle(e);
}

void updateIdle(Enemy& e, float dx, float dy)
{
	const float baseY = e.scratch.origin.y;
	if (--e.timer1 == 0)
	{
		e.y = baseY;
		e.vy = 0.0f;
		if (dx * dx + dy * dy > SHOOT_DISTANCE * SHOOT_DISTANCE && e.timer2 == 0)
		{
			animPlay(e.anim, HOPPER_SHOOT);
			e.timer2 = SHOT_COOLDOWN;
			e.flag2 = false;
		}
		else
			animPlay(e.anim, HOPPER_WINDUP);
		return;
	}
	if (e.y < baseY)
		e.flag = false;
	else if (e.y > baseY + 1.5f)
		e.flag = true;
	e.vy += ((e.flag ? -BOB_SPEED : BOB_SPEED) - e.vy) * 0.1f;
}

bool seesWall(const Enemy& e)
{
	// The scene's two rays slope down from the sides of the body.
	const float start = e.dir < 0 ? -19.0f : 18.0f;
	const float reach = e.dir < 0 ? 11.0f : 10.0f;
	for (int i = 0; i <= 8; ++i)
	{
		const int x = (int)floorf(e.x + start + e.dir * reach * (i / 8.0f));
		const int y = (int)floorf(e.y - 2.0f + i);
		if (worldSolidPixel(x, y))
			return true;
	}
	return false;
}

void update(Enemy& e, const Player& player, float dt)
{
	const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.x;
	if (e.timer2 > 0)
		--e.timer2;
	switch (e.anim.id)
	{
		case HOPPER_IDLE:
			updateIdle(e, dx, player.y - e.y);
			break;
		case HOPPER_SHOOT:
			e.dir = dx + 10.0f > 0.0f ? 1 : -1;
			if (e.anim.frame == 3 && !e.flag2)
			{
				e.flag2 = true;
				spawnHopperBolt(e.x - 6.0f * e.dir, e.y - 16.0f, e.dir);
			}
			else if (e.anim.frame == 4)
				idle(e);
			break;
		case HOPPER_WINDUP:
			if (e.anim.frame == 4)
				animPlay(e.anim, HOPPER_DASH);
			break;
		case HOPPER_DASH:
			if (seesWall(e))
			{
				e.vx = 0.0f;
				e.dir = -e.dir;
				idle(e);
			}
			else
			{
				e.vx = DASH_SPEED * e.dir;
				if (++e.timer3 % 5 == 0)
					smoke(e.x - 12.0f * e.dir, e.y - 14.0f, e.dir > 0);
			}
			break;
	}
	moveFlying(e, dt, 0.0f, -9.0f, 10.0f, 9.0f);
	advance(e.anim);
}

}

const EnemyDef HOPPER_DEF = {
	.hp = 16, .contactDamage = 4, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y - 10.0f, 16.0f, 10.0f }; },
	.debris = [](const Enemy& e) { debris(e, hopper_srDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		drawClip(e.anim, c.x, c.y - 16.0f, e.dir > 0, c.tint);
	},
	.drawMargin = 24.0f,
};

} }
