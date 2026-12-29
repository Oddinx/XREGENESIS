/* Intro Stage Phunter: shoots when X is near, otherwise chases. */
#include <math.h>

#include "camera.h"
#include "intro_enemy_internal.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

namespace introEnemy {

namespace {

constexpr int PHUNTER_HP = 7;
constexpr float PHUNTER_SPEED = 70.0f;
constexpr WalkerBody PHUNTER_BODY = { 8.0f, 38, 16.0f, 0.0f };
// phunter.tscn: RayCastLeftFloor at (-15, -2), RayCastRightFloor at (16, -3), default target (0, 50).
constexpr float PHUNTER_RAY_LENGTH = 50.0f;

bool phunterFloorAhead(const Enemy& e)
{
	const float rx = e.x + (e.dir < 0 ? -15.0f : 16.0f);
	const float ry = e.y + (e.dir < 0 ? -2.0f : -3.0f);
	return worldColumnSolid((int)floorf(rx), (int)floorf(ry), (int)ceilf(ry + PHUNTER_RAY_LENGTH));
}

void initPhunter(Enemy& e, const Player& player)
{
	e.dir = player.x + 18.0f < e.x ? -1 : 1;
	e.timer1 = 120;
	e.anim.id = PHUNTER_IDLE;
	snapWalkerOnSpawn(e, PHUNTER_BODY);
}

EnemyHurtBox phunterHurtBox(const Enemy& e)
{
	return { e.x, e.y - 3.0f, 5.0f, 17.0f };
}

bool phunterBodySpaceOccupied(const Enemy& enemy)
{
	for (const Enemy& other : enemyPool)
	{
		if (&other != &enemy && other.active && other.type == ENEMY_PHUNTER &&
		    fabsf(other.x - enemy.x) < 10.0f && fabsf(other.y - enemy.y) < 9.0f)
			return true;
	}
	return false;
}

void updatePhunter(Enemy& enemy, const Player& player, float dt)
{
	float dx = player.x - enemy.x;
	float dy = player.y - enemy.y;
	bool actionTick = --enemy.timer1 == 0;
	if (actionTick)
		enemy.timer1 = 120;

	if (enemy.timer2 > 0 && --enemy.timer2 == 0)
	{
		if (phunterBodySpaceOccupied(enemy))
			enemy.timer2 = 42 + (enemy.spawnIndex * 17) % 49;
		else if (enemy.anim.id == PHUNTER_RUN)
			play(enemy.anim, PHUNTER_IDLE);
	}

	if (enemy.hurtTimer > 0)
	{
		if (--enemy.hurtTimer == 0)
			play(enemy.anim, PHUNTER_IDLE);
	}
	else if (enemy.anim.id == PHUNTER_SHOOT)
	{
		int frame = enemy.anim.frame;
		advance(enemy.anim);
		if (enemy.anim.frame == 18)
			play(enemy.anim, PHUNTER_IDLE);
		else if (frame != enemy.anim.frame &&
		         (enemy.anim.frame == 4 || enemy.anim.frame == 9 || enemy.anim.frame == 14))
			fireEnemyShot(enemy.x + enemy.dir * 29.0f, enemy.y - 4.0f,
			              enemy.dir * 145.0f, 0.0f, 120, HUNTER_SHOT);

		moveWalker(enemy, 0.0f, dt, PHUNTER_BODY, true);
		return;
	}
	else if (actionTick && enemy.timer2 == 0)
	{
		enemy.dir = dx + 18.0f < 0.0f ? -1 : 1;
		if (dx * dx + dy * dy < 150.0f * 150.0f)
			play(enemy.anim, PHUNTER_SHOOT);
		else
		{
			play(enemy.anim, PHUNTER_RUN);
			enemy.timer2 = 90;
		}
	}

	// phunter.gd: turn back before RayCastLeftFloor / RayCastRightFloor leaves the ledge.
	if (enemy.grounded && enemy.hurtTimer == 0 && !phunterFloorAhead(enemy))
	{
		const bool keepFacingPlayer = enemy.anim.id != PHUNTER_RUN &&
			dx * dx + dy * dy < 150.0f * 150.0f &&
			((dx + 18.0f < 0.0f && enemy.dir < 0) || (dx + 18.0f > 0.0f && enemy.dir > 0));
		if (!keepFacingPlayer)
		{
			if (enemy.anim.id == PHUNTER_RUN)
				play(enemy.anim, PHUNTER_IDLE);
			enemy.dir = -enemy.dir;
		}
	}

	float speed = enemy.anim.id == PHUNTER_RUN ? PHUNTER_SPEED * enemy.dir : 0.0f;
	if (moveWalker(enemy, speed, dt, PHUNTER_BODY, true))
	{
		play(enemy.anim, PHUNTER_IDLE);
		enemy.dir = -enemy.dir;
	}
	advance(enemy.anim);
}

void updatePhunterDying(Enemy& e, float dt)
{
	moveWalker(e, 0.0f, dt, PHUNTER_BODY, true);
	if (e.anim.id == PHUNTER_DYING_SABER)
		advance(e.anim);
}

bool phunterHit(Enemy& e)
{
	play(e.anim, e.hp <= 0 && weaponsApplyingSaberHit() ? PHUNTER_DYING_SABER : PHUNTER_HURT);
	if (e.hp <= 0)
		e.deathTimer = 18;
	else
		e.hurtTimer = 18;
	return true;
}

void phunterDebrisFn(const Enemy& e)
{
	enemySpawnDebrisParts(e.x, e.y, phunterDebris);
}

void phunterOffset(const Enemy& e, float& x, float& y)
{
	x += 6.0f * e.dir;
	y -= 4.0f;
}

}

const EnemyDef PHUNTER_DEF = {
	.hp = PHUNTER_HP, .contactDamage = 4,
	.init = initPhunter, .update = updatePhunter, .updateDying = updatePhunterDying,
	.hurtBox = phunterHurtBox, .onHit = phunterHit, .debris = phunterDebrisFn,
	.adjustDraw = phunterOffset, .drawMargin = 32.0f
};

} // namespace introEnemy
