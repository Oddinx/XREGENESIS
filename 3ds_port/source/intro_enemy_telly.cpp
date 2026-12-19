/* Intro Stage Telly: homes in on X; a Buster hit turns it into a ram. */
#include <math.h>

#include "camera.h"
#include "intro_enemy_internal.h"
#include "stage.h"
#include "vfx.h"

namespace introEnemy {

namespace {

constexpr int TELLY_HP = 4;
constexpr int TELLY_RAM_DAMAGE = 12;
constexpr float TELLY_SPEED = 60.0f;

void initTelly(Enemy& e, const Player& player)
{
	e.dir = player.x + 15.0f < e.x ? 1 : -1;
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
	return stageBoxSolid(x - 9.0f, y - 10.0f, x + 9.0f, y + 10.0f);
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

	float huntX = player.x + 18.0f - enemy.x;
	float huntY = player.y - 15.0f - enemy.y;
	enemy.dir = player.x + 15.0f < enemy.x ? 1 : -1;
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
			if (stageColumnSolid((int)floorf(enemy.x), rayY, rayY + 42))
				enemy.vy += (-TELLY_SPEED - enemy.vy) * 0.1f;
			else if (fabsf(player.x - enemy.x) > 100.0f)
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
	return stageBoxSolid(x - 15.0f, row, x - 7.0f, row + 1.0f) ||
	       stageBoxSolid(x + 9.0f, row, x + 17.0f, row + 1.0f);
}

void updateLaunchedTelly(Enemy& enemy, float dt)
{
	enemy.vx += (enemy.dir * TELLY_SPEED * 4.0f - enemy.vx) * 0.2f;
	float nextX = enemy.x + enemy.vx * dt;
	if (--enemy.launchTimer == 0 || tellyBoxSolid(nextX, enemy.y) ||
	    tellySideProbeHitsTerrain(enemy.x, enemy.y - 12.0f) ||
	    tellySideProbeHitsTerrain(enemy.x, enemy.y + 12.0f))
	{
		explode(enemy);
		return;
	}

	EnemyHurtBox ram = hurtBox(enemy);
	ram.x = (enemy.x + nextX) * 0.5f;
	ram.halfW += fabsf(nextX - enemy.x) * 0.5f;
	for (Enemy& other : enemyPool)
	{
		if (&other == &enemy || !canBeHit(other))
			continue;
		EnemyHurtBox target = hurtBox(other);
		if (fabsf(ram.x - target.x) < ram.halfW + target.halfW &&
		    fabsf(ram.y - target.y) < ram.halfH + target.halfH)
		{
			hitEnemy(other, TELLY_RAM_DAMAGE);
			explode(enemy);
			return;
		}
	}
	enemy.x = nextX;
	advance(enemy.anim, 4);
}

}

const EnemyDef TELLY_DEF = {
	.hp = TELLY_HP, .contactDamage = 4,
	.init = initTelly, .update = updateTelly, .updateLaunched = updateLaunchedTelly,
	.hurtBox = tellyHurtBox, .debris = tellyDebris,
	.drawMargin = 32.0f, .fixedFacing = true, .explodeOnContact = true
};

} // namespace introEnemy
