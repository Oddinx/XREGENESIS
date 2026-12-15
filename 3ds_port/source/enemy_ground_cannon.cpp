#include "swamp_enemy_internal.h"

namespace swamp { namespace enemies {
namespace {

constexpr WalkerBody BODY = { 8.0f, 20, 0.0f, 0.0f };
constexpr float GRAVITY = 300.0f;
constexpr float FIRE_DISTANCE = 200.0f;
constexpr int COOLDOWN_TICKS = 96;

void init(Enemy& e, const Player&)
{
	animPlay(e.anim, CANNON_IDLE);
	e.vy = GRAVITY;
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
}

void update(Enemy& e, const Player& player, float dt)
{
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, BODY, false, false, GRAVITY);
	if (e.timer1 > 0)
		--e.timer1;
	const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.x;
	const float dy = player.y - e.y;
	if (enemyNearView(e.x, e.y, 10.0f))
	{
		if (e.anim.id == CANNON_IDLE && e.timer1 == 0 && dx * dx + dy * dy < FIRE_DISTANCE * FIRE_DISTANCE)
			animPlay(e.anim, CANNON_SHOOT);
		else if (e.anim.id == CANNON_SHOOT && e.anim.frame == 4)
		{
			spawnCannonBolt(e.x, e.y - 19.0f);
			animPlay(e.anim, CANNON_IDLE);
			e.timer1 = COOLDOWN_TICKS;
		}
	}
	advance(e.anim);
}

}

const EnemyDef CANNON_DEF = {
	.hp = 4, .contactDamage = 4, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y - 10.0f, 10.0f, 10.0f }; },
	.debris = [](const Enemy& e) { debris(e, ground_cannonDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y - 17.0f, false, c.tint); },
	.drawMargin = 24.0f, .noDrop = true,
};

} }
