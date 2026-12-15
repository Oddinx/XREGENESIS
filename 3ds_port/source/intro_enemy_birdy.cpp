/* Intro Stage Birdy: perches until X is close, then flies off. */
#include <math.h>

#include "camera.h"
#include "intro_enemy_internal.h"
#include "stage.h"
#include "vfx.h"

namespace introEnemy {

namespace {

constexpr int BIRDY_HP = 2;

void initBirdy(Enemy& e, const Player&)
{
	e.dir = -1;
	e.anim.id = BIRDY_IDLE;
}

EnemyHurtBox birdyHurtBox(const Enemy& e)
{
	return { e.x, e.y, 6.08276f, 6.08276f };
}

void birdyDebrisFn(const Enemy& e)
{
	enemySpawnDebrisParts(e.x, e.y, birdyDebris);
}

void birdyOffset(const Enemy&, float&, float& y)
{
	y -= 3.0f;
}

void updateBirdy(Enemy& enemy, const Player& player, float dt)
{
	if (enemy.anim.id == BIRDY_IDLE)
	{
		float dx = player.x - enemy.x;
		float dy = player.y - enemy.y;
		if (dx * dx + dy * dy < 100.0f * 100.0f)
		{
			enemy.dir = dx < 0.0f ? 1 : -1;
			enemy.timer1 = 360;
			play(enemy.anim, BIRDY_FLY);
		}
	}
	else if (--enemy.timer1 == 0)
	{
		retire(enemy);
		return;
	}
	else
	{
		enemy.x += enemy.dir * 85.0f * dt;
		enemy.y -= 85.0f * dt;
	}
	advance(enemy.anim);
}

}

const EnemyDef BIRDY_DEF = {
	.hp = BIRDY_HP, .contactDamage = 1,
	.init = initBirdy, .update = updateBirdy, .hurtBox = birdyHurtBox,
	.debris = birdyDebrisFn, .adjustDraw = birdyOffset, .drawMargin = 32.0f
};

} // namespace introEnemy
