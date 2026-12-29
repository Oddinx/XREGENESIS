#include <math.h>

#include "audio.h"
#include "camera.h"
#include "desert_enemy_internal.h"
#include "desert_stage.h"
#include "gameplay_anims.h"
#include "stage.h"

namespace desert { namespace enemies {
namespace {

constexpr int SAND_STORMER_HP = 64;
constexpr int SAND_STORMER_DAMAGE = 6;
constexpr int SHOT_DELAY_TICKS = 72;
constexpr int DOWN_MISSILE_DELAY = 24;
constexpr int DYING_TICKS = 180;
constexpr int DEATH_EXPLOSION_INTERVAL = 18; // dyingFXTimer is 0.3 s.
constexpr float SPAWN_HEIGHT = 384.0f;
constexpr float SELF_LIGHT_REDUCTION = 0.3f; // sand_stormer.gd

enum StormerStateId { ST_IDLE, ST_LOW_SHOT, ST_HIGH_SHOT, ST_UP_SHOT };

void fireMissile(float x, float y, float targetVx, float targetVy)
{
	enemyShotSpawn({ true, SHOT_CITY_STORMER_MISSILE, false, x, y, 0.0f, 0.0f,
	                 targetVx, targetVy, 90, { CITY_STORMER_MISSILE, 0, 0 }, 0 });
}

void init(Enemy& e, const Player&)
{
	markStormerSpawned(e.spawnIndex);
	e.dir = -1;
	e.state = ST_IDLE;
	animPlay(e.anim, STORMER_IDLE);
	animPlay(e.anim2, STORMER_JET);
	e.timer2 = 30; // sfxTimer 0.5s
}

EnemyHurtBox hurtBox(const Enemy& e)
{
	return { e.x + 3.5f, e.y - 3.5f, 21.5f, 15.5f };
}

bool armorBox(const Enemy& e, EnemyHurtBox& out)
{
	out = { e.x + 1.25f, e.y + 38.875f, 22.75f, 27.125f };
	return true;
}

int extraContact(const Enemy& e, const Player& player, int damage)
{
	return enemyOverlapsPlayer({ e.x + 0.375f, e.y + 20.625f, 23.375f, 41.375f }, player)
	       ? SAND_STORMER_DAMAGE : damage;
}

bool onHit(Enemy& e)
{
	e.timer3 = 36; // sparksTimer 0.6s
	return false;
}

DefeatResult onDefeat(Enemy& e)
{
	desert::onSandStormerDied();
	e.deathTimer = DYING_TICKS;
	enemySpawnExplosion(e.x, e.y);
	return DEFEAT_DEFERRED;
}

void updateDying(Enemy& e, float dt)
{
	e.y += 20.0f * dt;
	if (e.deathTimer < DYING_TICKS && e.deathTimer % DEATH_EXPLOSION_INTERVAL == 0)
		enemySpawnExplosion(e.x + 18.0f * ((e.deathTimer / DEATH_EXPLOSION_INTERVAL) % 2 == 0 ? 1 : -1),
		                    e.y - 25.0f + (e.deathTimer % 84));
}

void update(Enemy& e, const Player&, float dt)
{
	if (e.timer2 > 0 && --e.timer2 == 0)
		audioPlaySfx(SFX_HEAVY_MACHINE);
	if (e.timer3 > 0)
		--e.timer3;

	if (e.scratch.stormer.missileTimer > 0 && --e.scratch.stormer.missileTimer == 0)
	{
		const int shift = e.scratch.stormer.missileShift;
		e.scratch.stormer.missileShift = shift == 0 ? 20 : 0;
		const float xs[] = { -110.0f, -50.0f, -180.0f, -240.0f };
		const float ys[] = { -200.0f, -225.0f, -175.0f, -150.0f };
		for (int i = 0; i < 4; ++i)
			fireMissile(e.x + xs[i] + shift, e.y + ys[i], 0.0f, 180.0f);
	}

	if (!e.grounded)
	{
		const int rayY = (int)floorf(e.y) + 46;
		if (stageColumnSolid((int)floorf(e.x), rayY, rayY + 27))
		{
			e.grounded = true;
			e.vy = 0.0f;
			e.timer1 = SHOT_DELAY_TICKS;
			e.flag = true;
			e.scratch.stormer.hoverY = e.y;
		}
		else
			e.y += 150.0f * dt;
		advance(e.anim);
		advance(e.anim2);
		return;
	}

	switch (e.state)
	{
		case ST_IDLE:
			animPlay(e.anim, STORMER_IDLE);
			if (e.flag)
			{
				if (e.y < e.scratch.stormer.hoverY - 15.0f)
				{
					e.flag = false;
					e.vy = 0.0f;
				}
				else
					e.vy += (-20.0f - e.vy) * 0.1f;
			}
			else
			{
				if (e.y > e.scratch.stormer.hoverY)
				{
					e.flag = true;
					e.vy = 0.0f;
				}
				else
					e.vy += (20.0f - e.vy) * 0.1f;
			}
			e.y += e.vy * dt;
			if (--e.timer1 <= 0)
			{
				e.vy = 0.0f;
				e.flag2 = false;
				if ((e.scratch.stormer.volleyCount++ & 1) == 0)
				{
					e.state = ST_LOW_SHOT;
					animPlay(e.anim, STORMER_LOW_SHOT);
				}
				else
				{
					e.state = ST_UP_SHOT;
					e.scratch.stormer.upBursts = 0;
					animPlay(e.anim, STORMER_UP_SHOT);
				}
			}
			break;
		case ST_LOW_SHOT:
			if (e.anim.frame == 2 && !e.flag2)
			{
				e.flag2 = true;
				audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
				fireMissile(e.x - 40.0f, e.y + 40.0f, -180.0f, 0.0f);
				smallSmoke(e.x - 50.0f, e.y + 13.0f);
			}
			else if (e.anim.frame >= 4)
			{
				e.flag2 = false;
				e.state = ST_HIGH_SHOT;
				animPlay(e.anim, STORMER_HIGH_SHOT);
			}
			break;
		case ST_HIGH_SHOT:
			if (e.anim.frame == 2 && !e.flag2)
			{
				e.flag2 = true;
				audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
				fireMissile(e.x - 40.0f, e.y - 11.0f, -180.0f, 0.0f);
				smallSmoke(e.x - 50.0f, e.y - 38.0f);
			}
			else if (e.anim.frame >= 4)
			{
				e.flag2 = false;
				e.state = ST_IDLE;
				e.timer1 = SHOT_DELAY_TICKS;
			}
			break;
		case ST_UP_SHOT:
			if (e.anim.frame == 3 && !e.flag2)
			{
				e.flag2 = true;
				audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
				fireMissile(e.x - 20.0f, e.y - 29.0f, 0.0f, -180.0f);
				fireMissile(e.x + 32.0f, e.y - 29.0f, 0.0f, -180.0f);
				smallSmoke(e.x - 30.0f, e.y - 56.0f);
				smallSmoke(e.x + 22.0f, e.y - 56.0f);
				++e.scratch.stormer.upBursts;
			}
			else if (e.anim.frame >= 5)
			{
				e.flag2 = false;
				if (e.scratch.stormer.upBursts >= 2)
				{
					e.scratch.stormer.missileTimer = DOWN_MISSILE_DELAY;
					e.state = ST_IDLE;
					e.timer1 = SHOT_DELAY_TICKS;
				}
				else
					e.anim.frame = 2;
			}
			break;
	}
	advance(e.anim);
	advance(e.anim2);
}

void draw(const Enemy& e, const EnemyDrawCtx& c)
{
	const float sx = c.x - 2.0f;
	const float sy = c.y + 16.0f;
	const u8 effectBrightness = terrainBrightness();
	if (e.deathTimer == 0)
	{
		const SpriteAnim tornado = { STORMER_TORNADO, (int)((c.tick / 3) % 3), 0 };
		drawClip(tornado, sx + 2.0f, sy - 115.0f, false, nullptr, 0.0f, effectBrightness);
		drawClip(e.anim2, sx - 12.0f, sy + 53.0f, false, nullptr, 0.0f, effectBrightness);
		drawClip(e.anim2, sx + 19.0f, sy + 53.0f, false, nullptr, 0.0f, effectBrightness);
	}
	drawClip(e.anim, sx, sy, false, c.tint, 0.0f, selfLitBrightness(SELF_LIGHT_REDUCTION));
	if (e.timer3 > 0 && e.deathTimer == 0)
	{
		const SpriteAnim sparks = { STORMER_SPARKS, (int)((c.tick / 2) % 3), 0 };
		drawClip(sparks, c.x - 1.0f, c.y + 12.0f, false, nullptr, 0.0f, effectBrightness);
	}
}

bool spawnInRange(const EnemySpawn& spawn)
{
	return spawn.x >= cameraLeft() - ENEMY_DESPAWN_MARGIN &&
	       spawn.x <= cameraRight() + ENEMY_DESPAWN_MARGIN &&
	       spawn.y >= cameraTop() - SPAWN_HEIGHT && spawn.y <= cameraBottom();
}

bool stayInRange(const Enemy& e)
{
	const EnemySpawn& spawn = enemySystemSet()->spawns[e.spawnIndex];
	return enemyNearView(e.x, e.y, ENEMY_DESPAWN_MARGIN) ||
	       enemyNearView(spawn.x, e.y, ENEMY_DESPAWN_MARGIN) ||
	       (!e.grounded && e.x >= cameraLeft() - ENEMY_DESPAWN_MARGIN &&
	        e.x <= cameraRight() + ENEMY_DESPAWN_MARGIN &&
	        e.y >= cameraTop() - SPAWN_HEIGHT && e.y <= cameraBottom());
}

} // namespace

const EnemyDef SAND_STORMER_DEF = {
	.hp = SAND_STORMER_HP, .contactDamage = SAND_STORMER_DAMAGE,
	.init = init, .update = update, .updateDying = updateDying,
	.hurtBox = hurtBox, .armorBox = armorBox,
	.extraContact = extraContact, .onHit = onHit, .onDefeat = onDefeat,
	.debris = [](const Enemy& e) { debris(e, sand_stormerDebris); },
	.draw = draw, .spawnInRange = spawnInRange, .stayInRange = stayInRange,
	.drawMargin = 64.0f, .fixedFacing = true, .blinkWhenDying = true,
	.clearsSpawn = true, .persistWhileDying = true,
	.armorIgnoresSaber = true,
};

} }
