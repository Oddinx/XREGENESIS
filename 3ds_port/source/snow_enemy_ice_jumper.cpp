#include "snow_enemy_internal.h"

namespace snow { namespace enemies {
namespace {

constexpr WalkerBody BODY = { 10.0f, 24, 14.0f, 0.0f };
constexpr float GRAVITY = 800.0f;
constexpr float JUMP_SPEED = -200.0f;
constexpr float RANGE = 250.0f;
constexpr int JUMP_TICKS = 15;     // movingUpTimer 0.25 s
constexpr int AIR_SHOT_TICKS = 30; // airShotTimer 0.5 s

void init(Enemy& e, const Player&)
{
	animPlay(e.anim, ICE_JUMPER_IDLE);
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
}

void shoot(const Enemy& e, float dy)
{
	spawnIceShot(e.x + 12.0f * e.dir, e.y + dy, e.dir);
}

void update(Enemy& e, const Player& player, float dt)
{
	const float px = player.x - PLAYER_GODOT_X_OFFSET;
	const float dx = px - e.x;
	const float dy = player.y - 16.0f - e.y;
	e.dir = px + 11.0f < e.x ? -1 : 1;
	const bool jumping = dx * dx + dy * dy < RANGE * RANGE;

	if (e.timer2 > 0 && --e.timer2 == 0)
		shoot(e, -6.0f);

	if (e.grounded)
	{
		if (jumping)
		{
			if ((e.anim.id == ICE_JUMPER_LAND && e.anim.frame == 3) || e.anim.id == ICE_JUMPER_IDLE)
			{
				animPlay(e.anim, ICE_JUMPER_START);
				shoot(e, 1.0f);
				e.timer2 = AIR_SHOT_TICKS;
			}
			else if (e.anim.id == ICE_JUMPER_START && e.anim.frame == 3)
				animPlay(e.anim, ICE_JUMPER_LAND);
		}
		else
			animPlay(e.anim, ICE_JUMPER_IDLE);
	}
	if (e.timer1 == 0 && e.grounded && e.anim.id == ICE_JUMPER_START && e.anim.frame == 2)
		e.timer1 = JUMP_TICKS;
	else if (e.timer1 > 0)
	{
		--e.timer1;
		e.vy = JUMP_SPEED;
	}
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, BODY, false, true, GRAVITY);
	advance(e.anim);
}

}

const EnemyDef ICE_JUMPER_DEF = {
	.hp = 4, .contactDamage = 4, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y + 2.0f, 12.0f, 12.0f }; },
	.debris = [](const Enemy& e) { debris(e, ice_jumperDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y, e.dir < 0, c.tint); },
	.drawMargin = 32.0f, .fixedFacing = true, .weakToFire = true,
};

} }
