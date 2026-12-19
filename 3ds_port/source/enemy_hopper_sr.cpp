#include <math.h>

#include "desert_enemy_internal.h"
#include "props.h"
#include "swamp_enemy_internal.h"

namespace {

constexpr float DASH_SPEED = 220.0f;
constexpr float BOB_SPEED = 40.0f;
constexpr float SHOOT_DISTANCE = 125.0f;
constexpr int IDLE_TICKS = 60;
constexpr int SHOT_COOLDOWN = 360;

struct HopperOps
{
	int idleClip, shootClip, windupClip, dashClip;
	bool (*advance)(SpriteAnim&);
	void (*spawnBolt)(float x, float y, int dir);
	void (*smoke)(float x, float y, bool flip);
	void (*move)(Enemy& e, float dt, float dx, float dy, float halfW, float halfH);
};

void idle(Enemy& e, const HopperOps& ops)
{
	animPlay(e.anim, ops.idleClip);
	e.timer1 = IDLE_TICKS;
}

void initHopper(Enemy& e, const HopperOps& ops)
{
	e.scratch.origin.y = e.y;
	e.flag = true; // bobbing up
	idle(e, ops);
}

void updateIdle(Enemy& e, float dx, float dy, const HopperOps& ops)
{
	const float baseY = e.scratch.origin.y;
	if (--e.timer1 == 0)
	{
		e.y = baseY;
		e.vy = 0.0f;
		if (dx * dx + dy * dy > SHOOT_DISTANCE * SHOOT_DISTANCE && e.timer2 == 0)
		{
			animPlay(e.anim, ops.shootClip);
			e.timer2 = SHOT_COOLDOWN;
			e.flag2 = false;
		}
		else
			animPlay(e.anim, ops.windupClip);
		return;
	}
	if (e.y < baseY)
		e.flag = false;
	else if (e.y > baseY + 1.5f)
		e.flag = true;
	e.vy += ((e.flag ? -BOB_SPEED : BOB_SPEED) - e.vy) * 0.1f;
}

bool seesWall(const Enemy& e)
{
	// The scene's two rays slope down from the sides of the body.
	const float start = e.dir < 0 ? -19.0f : 18.0f;
	const float reach = e.dir < 0 ? 11.0f : 10.0f;
	for (int i = 0; i <= 8; ++i)
	{
		const int x = (int)floorf(e.x + start + e.dir * reach * (i / 8.0f));
		const int y = (int)floorf(e.y - 2.0f + i);
		if (worldSolidPixel(x, y))
			return true;
	}
	return false;
}

void updateHopper(Enemy& e, const Player& player, float dt, const HopperOps& ops)
{
	const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.x;
	if (e.timer2 > 0)
		--e.timer2;
	if (e.anim.id == ops.idleClip)
		updateIdle(e, dx, player.y - e.y, ops);
	else if (e.anim.id == ops.shootClip)
	{
		e.dir = dx + 10.0f > 0.0f ? 1 : -1;
		if (e.anim.frame == 3 && !e.flag2)
		{
			e.flag2 = true;
			ops.spawnBolt(e.x - 6.0f * e.dir, e.y - 16.0f, e.dir);
		}
		else if (e.anim.frame == 4)
			idle(e, ops);
	}
	else if (e.anim.id == ops.windupClip)
	{
		if (e.anim.frame == 4)
			animPlay(e.anim, ops.dashClip);
	}
	else if (e.anim.id == ops.dashClip)
	{
		if (seesWall(e))
		{
			e.vx = 0.0f;
			e.dir = -e.dir;
			idle(e, ops);
		}
		else
		{
			e.vx = DASH_SPEED * e.dir;
			if (++e.timer3 % 5 == 0)
				ops.smoke(e.x - 12.0f * e.dir, e.y - 14.0f, e.dir > 0);
		}
	}
	ops.move(e, dt, 0.0f, -9.0f, 10.0f, 9.0f);
	ops.advance(e.anim);
}

EnemyHurtBox hopperHurtBox(const Enemy& e)
{
	return { e.x, e.y - 10.0f, 16.0f, 10.0f };
}

} // namespace

namespace swamp { namespace enemies {
namespace {

constexpr HopperOps SWAMP_OPS = {
	HOPPER_IDLE, HOPPER_SHOOT, HOPPER_WINDUP, HOPPER_DASH,
	advance, spawnHopperBolt, smoke, moveFlying,
};

} // namespace

const EnemyDef HOPPER_DEF = {
	.hp = 16, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) { initHopper(e, SWAMP_OPS); },
	.update = [](Enemy& e, const Player& player, float dt) { updateHopper(e, player, dt, SWAMP_OPS); },
	.hurtBox = hopperHurtBox,
	.debris = [](const Enemy& e) { debris(e, hopper_srDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		drawClip(e.anim, c.x, c.y - 16.0f, e.dir > 0, c.tint);
	},
	.drawMargin = 24.0f,
};

} }

namespace desert { namespace enemies {
namespace {

constexpr float SELF_LIGHT_REDUCTION = 0.05f; // hopper_sr.gd

constexpr HopperOps DESERT_OPS = {
	HOPPER_IDLE, HOPPER_SHOOT, HOPPER_WINDUP, HOPPER_DASH,
	advance, spawnHopperBolt, smoke, moveFlying,
};

} // namespace

const EnemyDef HOPPER_DEF = {
	.hp = 16, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) { initHopper(e, DESERT_OPS); },
	.update = [](Enemy& e, const Player& player, float dt) { updateHopper(e, player, dt, DESERT_OPS); },
	.hurtBox = hopperHurtBox,
	.debris = [](const Enemy& e) { debris(e, hopper_srDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		drawClip(e.anim, c.x, c.y - 16.0f, e.dir > 0, c.tint, 0.0f, selfLitBrightness(SELF_LIGHT_REDUCTION));
	},
	.drawMargin = 24.0f,
};

} }
