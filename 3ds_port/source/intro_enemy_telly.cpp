/* Intro Stage Telly: homes in on X; a Buster hit turns it into a ram. */
#include <math.h>

#include "intro_enemy_internal.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

namespace introEnemy {

namespace {

constexpr int TELLY_HP = 4;
constexpr int TELLY_RAM_DAMAGE = 12;
constexpr float TELLY_SPEED = 60.0f;
constexpr float TELLY_HUNT_X = 18.0f - PLAYER_GODOT_X_OFFSET;
constexpr float TELLY_LAUNCH_X = 15.0f - PLAYER_GODOT_X_OFFSET;
constexpr float TELLY_BODY_HALF_W = 9.5f;
constexpr float TELLY_BODY_HALF_H = 10.0f;
constexpr float TELLY_BLAST_HALF_SIZE = 16.0f;

void initTelly(Enemy& e, const Player& player)
{
	e.dir = player.x + TELLY_LAUNCH_X < e.x ? 1 : -1;
	e.anim.id = TELLY_FLY;
}

EnemyHurtBox tellyHurtBox(const Enemy& e)
{
	return { e.x, e.y + 1.0f, 7.0f, 9.0f };
}

void tellyDebris(const Enemy& e)
{
	vfxSpawnExplosion(e.x - 12.0f, e.y - 12.0f);
	vfxSpawnExplosion(e.x + 12.0f, e.y - 12.0f);
	vfxSpawnExplosion(e.x - 12.0f, e.y + 12.0f);
	vfxSpawnExplosion(e.x + 12.0f, e.y + 12.0f);
}

bool tellyBoxSolid(float x, float y)
{
	return worldBoxSolid(x - TELLY_BODY_HALF_W, y - TELLY_BODY_HALF_H,
	                     x + TELLY_BODY_HALF_W, y + TELLY_BODY_HALF_H);
}

void updateTelly(Enemy& enemy, const Player& player, float dt)
{
	const EnemySpawn& spawn = enemySystemSet()->spawns[enemy.spawnIndex];
	float homeX = spawn.x - enemy.x;
	float homeY = spawn.y - enemy.y;
	float distanceHome = homeX * homeX + homeY * homeY;
	if (distanceHome > 400.0f * 400.0f)
		enemy.flag = true;
	else if (distanceHome < 15.0f * 15.0f)
		enemy.flag = false;

	float huntX = player.x + TELLY_HUNT_X - enemy.x;
	float huntY = player.y - 15.0f - enemy.y;
	enemy.dir = player.x + TELLY_LAUNCH_X < enemy.x ? 1 : -1;
	if (fabsf(huntX) < 5.0f && fabsf(huntY) < 5.0f)
		enemy.vx = enemy.vy = 0.0f;
	else
	{
		float dx = enemy.flag ? homeX : huntX;
		float dy = enemy.flag ? homeY : huntY;
		float speed = TELLY_SPEED / fmaxf(0.001f, sqrtf(dx * dx + dy * dy));
		enemy.vx += (dx * speed - enemy.vx) * 0.1f;
		enemy.vy += (dy * speed - enemy.vy) * 0.1f;
		if (!enemy.flag)
		{
			int rayY = (int)floorf(enemy.y) - 1;
			if (worldColumnSolid((int)floorf(enemy.x), rayY, rayY + 42))
				enemy.vy += (-TELLY_SPEED - enemy.vy) * 0.1f;
			else if (fabsf(player.x - PLAYER_GODOT_X_OFFSET - enemy.x) > 100.0f)
				enemy.vy *= 0.9f;
		}
	}

	float nextX = enemy.x + enemy.vx * dt;
	float nextY = enemy.y + enemy.vy * dt;
	if (!tellyBoxSolid(nextX, enemy.y))
		enemy.x = nextX;
	if (!tellyBoxSolid(enemy.x, nextY))
		enemy.y = nextY;
	advance(enemy.anim);
}

bool tellySideProbeHitsTerrain(float x, float y)
{
	float row = floorf(y);
	return worldBoxSolid(x - 15.0f, row, x - 7.0f, row + 1.0f) ||
	       worldBoxSolid(x + 9.0f, row, x + 17.0f, row + 1.0f);
}

bool hitTellyTarget(const Enemy& enemy, float nextX, bool detonating)
{
	// telly.gd expands the projectile body to 32 x 32 when it detonates.
	BusterSweep sweep = {};
	sweep.fromX = enemy.x;
	sweep.toX = detonating ? enemy.x : nextX;
	sweep.y = enemy.y;
	sweep.halfW = detonating ? TELLY_BLAST_HALF_SIZE : TELLY_BODY_HALF_W;
	sweep.halfH = detonating ? TELLY_BLAST_HALF_SIZE : TELLY_BODY_HALF_H;
	for (int i = 0; i < MAX_ENEMIES; ++i)
	{
		const Enemy& other = enemyPool[i];
		if (&other == &enemy || !canBeHit(other))
			continue;
		const EnemyHurtBox target = hurtBox(other);
		sweep.test(target.x - target.halfW, target.y - target.halfH,
		           target.x + target.halfW, target.y + target.halfH, BUSTER_ENEMY, i, false);
	}

	const auto hitStageTarget = enemySystemSet()->hitTellyTarget;
	if (hitStageTarget && hitStageTarget(sweep, TELLY_RAM_DAMAGE))
		return true;
	if (sweep.target == BUSTER_ENEMY)
	{
		hitEnemy(enemyPool[sweep.index], TELLY_RAM_DAMAGE);
		return true;
	}
	return false;
}

void updateLaunchedTelly(Enemy& enemy, float dt)
{
	enemy.vx += (enemy.dir * TELLY_SPEED * 4.0f - enemy.vx) * 0.2f;
	const float nextX = enemy.x + enemy.vx * dt;
	const bool detonating = --enemy.launchTimer == 0 ||
	                        tellySideProbeHitsTerrain(enemy.x, enemy.y - 12.0f) ||
	                        tellySideProbeHitsTerrain(enemy.x, enemy.y + 12.0f);
	if (hitTellyTarget(enemy, nextX, detonating) || detonating)
	{
		explode(enemy);
		return;
	}

	enemy.x = nextX;
	advance(enemy.anim, 4);
}

}

const EnemyDef TELLY_DEF = {
	.hp = TELLY_HP, .contactDamage = 4,
	.init = initTelly, .update = updateTelly, .updateLaunched = updateLaunchedTelly,
	.hurtBox = tellyHurtBox, .debris = tellyDebris,
	.drawMargin = 32.0f, .fixedFacing = true, .explodeOnContact = true, .noDrop = true,
	.customDeathDebris = true,
};

} // namespace introEnemy
