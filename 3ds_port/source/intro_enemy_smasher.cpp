/* Intro Stage Smasher: swings a hammer; only a full charge stuns it. */
#include <math.h>

#include "camera.h"
#include "intro_enemy_internal.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

namespace introEnemy {

namespace {

constexpr int SMASHER_HP = 16;
constexpr WalkerBody SMASHER_BODY = { 10.0f, 48, 9.0f, 19.0f };

void initSmasher(Enemy& e, const Player&)
{
	e.anim.id = SMASHER_IDLE;
	snapWalkerOnSpawn(e, SMASHER_BODY);
	if (e.grounded)
		return;

	const float bodyX = e.x - SMASHER_BODY.backwardOffset * e.dir;
	if (!enemyWalkerSolid(bodyX, e.y + SMASHER_BODY.feetOffset, SMASHER_BODY))
		return;

	// Godot's move_and_slide recovers from wall overlap at the authored markers.
	// Find the nearest clear position over solid ground with the facing already set.
	const int sides[] = { e.dir, -e.dir };
	for (int distance = 1; distance <= 2 * SMASHER_BODY.halfW; ++distance)
	{
		for (int side : sides)
		{
			const float x = e.x + distance * side;
			float y = e.y;
			enemySnapWalker(x, y, e.grounded, e.dir, SMASHER_BODY);
			if (e.grounded)
			{
				e.x = x;
				e.y = y;
				return;
			}
		}
	}
}

EnemyHurtBox smasherHurtBox(const Enemy& e)
{
	return { e.x - 19.0f * e.dir, e.y - 16.0f, 10.0f, 24.0f };
}

EnemyHurtBox hammerBox(const Enemy& enemy)
{
	float x = -24.0f;
	float y = -58.0f;
	if (enemy.anim.id == SMASHER_ATTACK)
	{
		switch (enemy.anim.frame)
		{
			case 2: x = -38.0f; y = -53.0f; break;
			case 4:
			case 10: x = 0.0f; y = -32.0f; break;
			case 5:
			case 9: x = 32.0f; y = -27.0f; break;
			case 6:
			case 7:
			case 8: x = 28.0f; y = -7.0f; break;
		}
	}
	return { enemy.x + x * enemy.dir, enemy.y + y, 13.0f, 20.0f };
}

bool smasherArmorBox(const Enemy& e, EnemyHurtBox& out)
{
	if (e.hurtTimer != 0)
		return false;
	out = hammerBox(e);
	return true;
}

int smasherExtraContact(const Enemy& e, const Player& player, int damage)
{
	if (damage != 0)
		return damage;
	EnemyHurtBox hammer = hammerBox(e);
	hammer.halfW = 12.0f;
	hammer.halfH = 17.0f;
	return enemyOverlapsPlayer(hammer, player) ? 2 : 0;
}

bool smasherHit(Enemy& e)
{
	if (e.hp <= 0)
	{
		play(e.anim, weaponsApplyingSaberHit() ? SMASHER_DYING_SABER : SMASHER_DYING);
		e.deathTimer = 78;
		enemySpawnExplosion(e.x, e.y - 27.0f);
	}
	else if (e.anim.id == SMASHER_IDLE)
		play(e.anim, SMASHER_ATTACK);
	return true;
}

void smasherArmorHit(Enemy& e, BusterCharge charge)
{
	if (charge == BusterCharge::Full && e.anim.id == SMASHER_ATTACK && e.anim.frame >= 5 && e.anim.frame <= 9)
	{
		e.hurtTimer = 90;
		e.flash = 6;
		play(e.anim, SMASHER_VULNERABLE);
	}
}

void smasherDebrisFn(const Enemy& e)
{
	enemySpawnDebrisParts(e.x, e.y, smasherDebris);
}

void smasherOffset(const Enemy&, float&, float& y)
{
	y -= 32.0f;
}

void updateSmasherDying(Enemy& enemy, float dt)
{
	moveWalker(enemy, 0.0f, dt, SMASHER_BODY, true);
	int lastFrame = enemy.anim.frame;
	advance(enemy.anim);
	if (lastFrame != 3 && enemy.anim.frame == 3)
	{
		int dir = -enemy.dir;
		vfxSpawnDebris(smasherClawRects[dir < 0], enemy.x + 35.0f * dir, enemy.y - 40.0f, dir);
	}
	if (enemy.deathTimer % 18 == 0)
		enemySpawnExplosion(enemy.x + 18.0f * ((enemy.deathTimer % 36 == 0) ? 1 : -1),
		                    enemy.y - 27.0f);
}

void updateSmasher(Enemy& enemy, const Player& player, float dt)
{
	moveWalker(enemy, 0.0f, dt, SMASHER_BODY, true);
	if (enemy.hurtTimer > 0)
	{
		if (--enemy.hurtTimer == 0)
			play(enemy.anim, SMASHER_IDLE);
		else
			advance(enemy.anim);
		return;
	}
	if (enemy.anim.id == SMASHER_ATTACK)
	{
		if (advance(enemy.anim))
			play(enemy.anim, SMASHER_IDLE);
		return;
	}

	float ahead = (player.x - enemy.x) * enemy.dir;
	if (ahead >= -PLAYER_HITBOX_WIDTH * 0.5f && ahead <= 110.0f &&
	    enemy.y - 9.0f >= player.y - PLAYER_HITBOX_HEIGHT && enemy.y - 9.0f <= player.y)
		play(enemy.anim, SMASHER_ATTACK);
	else
		advance(enemy.anim);
}

}

const EnemyDef SMASHER_DEF = {
	.hp = SMASHER_HP, .contactDamage = 6,
	.init = initSmasher, .update = updateSmasher, .updateDying = updateSmasherDying,
	.hurtBox = smasherHurtBox, .armorBox = smasherArmorBox, .extraContact = smasherExtraContact,
	.onHit = smasherHit, .onArmorHit = smasherArmorHit, .debris = smasherDebrisFn, .adjustDraw = smasherOffset,
	.drawMargin = 76.0f, .blinkWhenDying = true,
	// Godot's Damage area receives the saber. ProtectedArea only monitors bodies.
	.armorIgnoresSaber = true
};

} // namespace introEnemy
