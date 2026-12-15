/* Intro Stage City Stormer: descends, hovers and fires missile volleys. */
#include <math.h>

#include "camera.h"
#include "intro_enemy_internal.h"
#include "stage.h"
#include "vfx.h"

namespace introEnemy {

namespace {

constexpr int CITY_STORMER_HP = 16;
constexpr int CITY_STORMER_SHOT_DELAY = 72;
constexpr float CITY_STORMER_SPAWN_HEIGHT = 384.0f;

void initStormer(Enemy& e, const Player&)
{
	e.dir = -1;
	e.anim.id = CITY_STORMER_IDLE;
	e.anim2.id = CITY_STORMER_JET;
}

EnemyHurtBox stormerHurtBox(const Enemy& e)
{
	return { e.x + 3.5f, e.y - 3.5f, 21.5f, 15.5f };
}

bool stormerArmorBox(const Enemy& e, EnemyHurtBox& out)
{
	out = { e.x, e.y + 38.625f, 19.5f, 25.625f };
	return true;
}

int stormerExtraContact(const Enemy& e, const Player& player, int damage)
{
	return enemyOverlapsPlayer({ e.x, e.y + 21.0f, 23.75f, 41.75f }, player) ? 6 : damage;
}

bool stormerHit(Enemy& e)
{
	if (e.hp > 0)
		return false;
	e.deathTimer = 180;
	vfxSpawnExplosion(e.x, e.y);
	return true;
}

void stormerDebris(const Enemy& e)
{
	enemySpawnDebrisParts(e.x, e.y, city_stormerDebris);
}

bool stormerSpawnInRange(const EnemySpawn& spawn)
{
	return spawn.x >= cameraLeft() - DESPAWN_MARGIN && spawn.x <= cameraRight() + DESPAWN_MARGIN &&
	       spawn.y >= cameraTop() - CITY_STORMER_SPAWN_HEIGHT && spawn.y <= cameraBottom();
}

void stormerOffset(const Enemy&, float& x, float& y)
{
	x -= 2.0f;
	y += 16.0f;
}

void drawThrusters(const C2D_Image* images, const SpriteAnim& jet, float x, float y)
{
	drawIntroAnimation(images, jet, x - 12.0f, y + 53.0f, false);
	drawIntroAnimation(images, jet, x + 19.0f, y + 53.0f, false);
}

void stormerExtraDraw(const Enemy& e, const EnemyDrawCtx& c)
{
	if (e.deathTimer == 0)
		drawThrusters(c.images, e.anim2, c.x, c.y);
}

void updateStormerDying(Enemy& enemy, float dt)
{
	enemy.y += 20.0f * dt;
	if (enemy.deathTimer % 12 == 0)
		vfxSpawnExplosion(enemy.x + 18.0f * ((enemy.deathTimer % 24 == 0) ? 1 : -1),
		                  enemy.y - 25.0f + (enemy.deathTimer % 84));
}

bool cityStormerInRange(const Enemy& enemy)
{
	const EnemySpawn& spawn = introEnemySpawns[enemy.spawnIndex];
	return (enemyNearView(enemy.x, enemy.y, DESPAWN_MARGIN) ||
	        enemyNearView(spawn.x, enemy.y, DESPAWN_MARGIN)) ||
	       (!enemy.grounded && enemy.x >= cameraLeft() - DESPAWN_MARGIN &&
	        enemy.x <= cameraRight() + DESPAWN_MARGIN &&
	        enemy.y >= cameraTop() - CITY_STORMER_SPAWN_HEIGHT && enemy.y <= cameraBottom());
}

void fireCarrierMissile(float x, float y, float targetVx, float targetVy)
{
	fireEnemyShot(x, y, targetVx, targetVy, 90, CITY_STORMER_MISSILE);
}

// The stormer drops in until it finds the floor.  Returns true while it falls.
bool updateDescent(Enemy& enemy, float dt)
{
	if (!enemy.grounded)
	{
		int rayY = (int)floorf(enemy.y) + 46;
		if (stageColumnSolid((int)floorf(enemy.x), rayY, rayY + 27))
		{
			enemy.grounded = true;
			enemy.vy = 0.0f;
			enemy.timer1 = CITY_STORMER_SHOT_DELAY;
			enemy.flag = true;
			enemy.scratch.stormer.hoverY = enemy.y;
		}
		else
			enemy.y += 180.0f * dt;
		advance(enemy.anim);
		return true;
	}
	return false;
}

void updateMissileRain(Enemy& enemy)
{
	if (enemy.scratch.stormer.missileTimer > 0 && --enemy.scratch.stormer.missileTimer == 0)
	{
		fireCarrierMissile(enemy.x - 110.0f + enemy.scratch.stormer.missileShift, enemy.y - 200.0f, 0.0f, 180.0f);
		fireCarrierMissile(enemy.x -  50.0f + enemy.scratch.stormer.missileShift, enemy.y - 225.0f, 0.0f, 180.0f);
		fireCarrierMissile(enemy.x - 180.0f + enemy.scratch.stormer.missileShift, enemy.y - 175.0f, 0.0f, 180.0f);
		fireCarrierMissile(enemy.x - 240.0f + enemy.scratch.stormer.missileShift, enemy.y - 150.0f, 0.0f, 180.0f);
		enemy.scratch.stormer.missileShift = 20 - enemy.scratch.stormer.missileShift;
	}
}

// The run to the side and back.  Returns true while it runs.
bool updateRun(Enemy& enemy, float dt)
{
	const EnemySpawn& spawn = introEnemySpawns[enemy.spawnIndex];
	if (enemy.timer2 != 0)
	{
		enemy.vx += (enemy.timer2 * 80.0f - enemy.vx) * 0.1f;
		enemy.x += enemy.vx * dt;
		if (enemy.x <= spawn.x - 240.0f)
			enemy.timer2 = 1;
		else if (enemy.timer2 == 1 && enemy.x >= spawn.x)
		{
			enemy.x = spawn.x;
			enemy.vx = 0.0f;
			enemy.timer2 = 0;
			enemy.timer1 = CITY_STORMER_SHOT_DELAY;
		}
		advance(enemy.anim);
		return true;
	}
	return false;
}

// The hover between the shots.  Returns true while the stormer is idle.
bool updateHover(Enemy& enemy, float dt)
{
	if (enemy.anim.id == CITY_STORMER_IDLE)
	{
		if (enemy.flag && enemy.y <= enemy.scratch.stormer.hoverY - 15.0f)
		{
			enemy.flag = false;
			enemy.vy = 0.0f;
		}
		else if (!enemy.flag && enemy.y >= enemy.scratch.stormer.hoverY)
		{
			enemy.flag = true;
			enemy.vy = 0.0f;
		}
		float nextSpeed = enemy.flag ? -20.0f : 20.0f;
		enemy.vy += (nextSpeed - enemy.vy) * 0.1f;
		enemy.y += enemy.vy * dt;
		advance(enemy.anim);
		if (--enemy.timer1 != 0)
			return true;

		enemy.vy = 0.0f;
		if (enemy.scratch.stormer.volleyCount == 6)
		{
			enemy.scratch.stormer.volleyCount = 0;
			enemy.timer2 = -1;
		}
		else
		{
			enemy.scratch.stormer.upBursts = 0;
			play(enemy.anim, enemy.scratch.stormer.volleyCount % 2 == 0 ? CITY_STORMER_LOW_SHOT : CITY_STORMER_UP_SHOT);
		}
		return true;
	}
	return false;
}

void updateAttack(Enemy& enemy)
{
	int attack = enemy.anim.id;
	int prevFrame = enemy.anim.frame;
	advance(enemy.anim);
	if (prevFrame == enemy.anim.frame)
		return;

	if (attack == CITY_STORMER_UP_SHOT)
	{
		if (enemy.anim.frame == 3)
		{
			fireCarrierMissile(enemy.x - 20.0f, enemy.y - 29.0f, 0.0f, -180.0f);
			fireCarrierMissile(enemy.x + 32.0f, enemy.y - 29.0f, 0.0f, -180.0f);
			enemy.scratch.stormer.upBursts++;
		}
		else if (enemy.anim.frame == 5)
		{
			if (enemy.scratch.stormer.upBursts == 2)
			{
				enemy.scratch.stormer.missileTimer = 24;
				enemy.scratch.stormer.volleyCount++;
				enemy.timer1 = CITY_STORMER_SHOT_DELAY;
				play(enemy.anim, CITY_STORMER_IDLE);
			}
			else
			{
				enemy.anim.frame = 2;
				enemy.anim.ticks = 0;
			}
		}
	}
	else if (enemy.anim.frame == 2)
	{
		float y = enemy.y + (attack == CITY_STORMER_LOW_SHOT ? 40.0f : -11.0f);
		fireCarrierMissile(enemy.x - 40.0f, y, -180.0f, 0.0f);
	}
	else if (enemy.anim.frame == 4)
	{
		if (attack == CITY_STORMER_LOW_SHOT)
			play(enemy.anim, CITY_STORMER_HIGH_SHOT);
		else
		{
			enemy.scratch.stormer.volleyCount++;
			enemy.timer1 = CITY_STORMER_SHOT_DELAY;
			play(enemy.anim, CITY_STORMER_IDLE);
		}
	}
}

void updateCityStormer(Enemy& enemy, const Player&, float dt)
{
	advance(enemy.anim2);
	if (updateDescent(enemy, dt))
		return;
	updateMissileRain(enemy);
	if (updateRun(enemy, dt) || updateHover(enemy, dt))
		return;
	updateAttack(enemy);
}
}

const EnemyDef CITY_STORMER_DEF = {
	.hp = CITY_STORMER_HP, .contactDamage = 2,
	.init = initStormer, .update = updateCityStormer, .updateDying = updateStormerDying,
	.hurtBox = stormerHurtBox, .armorBox = stormerArmorBox, .extraContact = stormerExtraContact,
	.onHit = stormerHit, .debris = stormerDebris, .adjustDraw = stormerOffset,
	.drawExtra = stormerExtraDraw, .spawnInRange = stormerSpawnInRange,
	.stayInRange = cityStormerInRange, .drawMargin = 88.0f,
	.blinkWhenDying = true, .clearsSpawn = true, .persistWhileDying = true
};

} // namespace introEnemy
