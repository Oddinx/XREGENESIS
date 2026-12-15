#include "snow_enemy_internal.h"

namespace snow { namespace enemies {
namespace {

constexpr float SPEED = 410.0f;
constexpr float START_DISTANCE = 340.0f;
constexpr float WAKE_DISTANCE = 60.0f;
constexpr int SMOKE_TICKS = 4;

void init(Enemy& e, const Player& player)
{
	e.scratch.origin.x = e.x;
	e.scratch.origin.y = e.y;
	e.dir = player.x - PLAYER_GODOT_X_OFFSET < e.x ? -1 : 1;
	e.x += e.dir > 0 ? -START_DISTANCE : START_DISTANCE;
	animPlay(e.anim, STORK_BODY);
	animPlay(e.anim2, STORK_JETS);
}

void update(Enemy& e, const Player& player, float dt)
{
	if (!e.flag)
	{
		const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.scratch.origin.x;
		const float dy = player.y - e.scratch.origin.y;
		e.flag = dx * dx + dy * dy < WAKE_DISTANCE * WAKE_DISTANCE;
		return;
	}
	e.vx += (SPEED * e.dir - e.vx) * 0.1f;
	e.x += e.vx * dt;
	if (++e.timer1 >= SMOKE_TICKS)
	{
		e.timer1 = 0;
		smoke(e.x - 25.0f * e.dir, e.y + 24.0f, e.dir < 0);
	}
	advance(e.anim);
	advance(e.anim2);
}

void draw(const Enemy& e, const EnemyDrawCtx& c)
{
	if (!e.flag)
		return;
	drawClip(e.anim, c.x, c.y, e.dir > 0, c.tint);
	drawClip(e.anim2, c.x - 22.0f * e.dir, c.y + 4.0f, e.dir > 0, c.tint);
}

}

const EnemyDef STORK_DEF = {
	.hp = 2, .contactDamage = 3, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) {
		return e.flag ? EnemyHurtBox{ e.x, e.y + 4.0f, 9.5f, 2.5f } : hiddenBox(e);
	},
	.debris = [](const Enemy& e) { debris(e, storkDebris); },
	.draw = draw,
	.drawMargin = 48.0f, .fixedFacing = true, .despawnDistance = 1200.0f,
};

} }
