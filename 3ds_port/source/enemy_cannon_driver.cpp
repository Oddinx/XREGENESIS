#include <math.h>

#include "swamp_enemy_internal.h"

namespace swamp { namespace enemies {
namespace {

constexpr int DAMAGED_HP = 6;
constexpr int DAMAGED_SHOT_COOLDOWN = 30;
constexpr int DYING_TICKS = 120;
constexpr int DYING_FX_TICKS = 18;
constexpr int SMOKE_TICKS = 90;

// Capsule feet are narrower than the maximum width used for contact damage.
constexpr WalkerBody BODY = { 12.0f, 70, 7.0f, 0.0f };
constexpr WalkerBody DAMAGED_BODY = { 10.0f, 40, 20.0f, 0.0f };

void init(Enemy& e, const Player&)
{
	animPlay(e.anim, DRIVER_IDLE);
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
}

void stepBody(Enemy& e, float dt)
{
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt,
	                e.flag ? DAMAGED_BODY : BODY, false, false, 980.0f);
}

void disableLegs(Enemy& e)
{
	e.flag = true;
	if (e.grounded)
		e.y += BODY.feetOffset - DAMAGED_BODY.feetOffset;
	e.grounded = false;
	animPlay(e.anim, DRIVER_DAMAGED);
	for (const auto& part : cannon_driver_legsDebris)
		vfxSpawnDebris(part.rect, e.x, e.y, part.direction * e.dir, DEBRIS_SWAMP_ENEMIES);
	vfxSpawnExplosion(e.x, e.y + 20.0f, e.dir > 0);
}

void update(Enemy& e, const Player& player, float dt)
{
	if (!e.flag && e.hp <= DAMAGED_HP)
		disableLegs(e);
	stepBody(e, dt);

	const float playerX = player.x - PLAYER_GODOT_X_OFFSET;
	const bool inRange = fabsf(playerX - e.x) < 220.0f && fabsf(player.y - e.y) < 120.0f;
	const float muzzleX = e.x + (e.dir < 0 ? -18.0f : 20.0f);
	if (e.flag)
	{
		if (e.timer1 > 0)
			--e.timer1;
		if (inRange && e.anim.frame == 1 && e.timer1 == 0)
		{
			spawnDriverBall(muzzleX, e.y + 5.0f, e.dir, false);
			e.timer1 = DAMAGED_SHOT_COOLDOWN;
		}
		if (e.timer2 == 0 || --e.timer2 == 0)
		{
			smoke(e.x, e.y + 15.0f);
			smoke(e.x + 15.0f, e.y - 15.0f, true);
			e.timer2 = SMOKE_TICKS;
		}
	}
	else
	{
		animPlay(e.anim, inRange ? DRIVER_SHOOT : DRIVER_IDLE);
		if (inRange && e.anim.frame == (e.flag2 ? 2 : 0))
		{
			spawnDriverBall(muzzleX, e.y - (e.flag2 ? 25.0f : 35.0f), e.dir, e.flag2);
			e.flag2 = !e.flag2;
		}
	}
	advance(e.anim);
}

void dyingExplosions(const Enemy& e)
{
	const int phase = e.deathTimer / DYING_FX_TICKS;
	vfxSpawnExplosion(e.x + phase % 4 * 8.0f, e.y + 10.0f + phase % 5 * 10.0f, true);
	vfxSpawnExplosion(e.x + 24.0f - phase % 4 * 8.0f, e.y + 55.0f - phase % 5 * 10.0f);
}

DefeatResult defeat(Enemy& e)
{
	e.deathTimer = DYING_TICKS;
	dyingExplosions(e);
	return DEFEAT_DEFERRED;
}

void updateDying(Enemy& e, float dt)
{
	stepBody(e, dt);
	if (e.deathTimer % DYING_FX_TICKS == 0)
		dyingExplosions(e);
}

EnemyHurtBox hurtBox(const Enemy& e)
{
	return { e.x, e.y - (e.flag ? 0.0f : 28.0f), 20.0f, e.flag ? 20.0f : 35.0f };
}

void draw(const Enemy& e, const EnemyDrawCtx& c)
{
	drawClip(e.anim, c.x, c.y + (e.flag ? 9.0f : -31.0f), e.dir > 0, c.tint);
}

}

const EnemyDef DRIVER_DEF = {
	.hp = 18, .contactDamage = 8, .init = init, .update = update, .updateDying = updateDying,
	.hurtBox = hurtBox, .onDefeat = defeat, .debris = [](const Enemy& e) { debris(e, cannon_driverDebris); },
	.draw = draw, .drawMargin = 54.0f, .blinkWhenDying = true, .dropAtSpawn = true,
};

} }
