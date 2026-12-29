/* Intro Stage Pusher: slow, tough walker that shoves X. */
#include <math.h>

#include "camera.h"
#include "intro_enemy_internal.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"

namespace introEnemy {

namespace {

constexpr int PUSHER_HP = 20;
constexpr WalkerBody PUSHER_BODY = { 10.0f, 48, 0.0f, 0.0f };

void initPusher(Enemy& e, const Player&)
{
	e.dir = -1;
	e.anim.id = PUSHER_WALK;
	snapWalkerOnSpawn(e, PUSHER_BODY);
}

EnemyHurtBox pusherHurtBox(const Enemy& e)
{
	return { e.x - 5.0f * e.dir, e.y - 27.0f, 11.0f, 26.25f };
}

void pusherDebrisFn(const Enemy& e)
{
	enemySpawnDebrisParts(e.x, e.y, pusherDebris);
}

void pusherOffset(const Enemy&, float&, float& y)
{
	y -= 27.0f;
}

void updatePusher(Enemy& enemy, const Player&, float dt)
{
	if (enemy.grounded)
	{
		int lookAhead = (int)floorf(enemy.x + enemy.dir * 15.0f);
		int feet = (int)floorf(enemy.y);
		if (!worldColumnSolid(lookAhead, feet - ENEMY_WALKER_STEP, feet + 17))
			enemy.dir = -enemy.dir;
	}
	enemy.vx += (55.0f * enemy.dir - enemy.vx) * 0.1f;
	if (moveWalker(enemy, enemy.vx, dt, PUSHER_BODY, true))
	{
		enemy.dir = enemy.vx > 0.0f ? -1 : 1;
		enemy.vx = 0.0f;
	}
	advance(enemy.anim);
}

}

const EnemyDef PUSHER_DEF = {
	.hp = PUSHER_HP, .contactDamage = 6,
	.init = initPusher, .update = updatePusher, .hurtBox = pusherHurtBox,
	.debris = pusherDebrisFn, .adjustDraw = pusherOffset, .drawMargin = 76.0f, .weakToDesert = true
};

} // namespace introEnemy
