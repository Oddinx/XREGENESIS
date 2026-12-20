#include <math.h>

#include "desert_enemy_internal.h"
#include "props.h"
#include "swamp_enemy_internal.h"
#include "water.h"

namespace {

constexpr float CHASE_SPEED = 80.0f;
constexpr float RETURN_SPEED = 100.0f;
constexpr float CHASE_RANGE = 200.0f;
constexpr int SPAWN_REST_TICKS = 90;
constexpr int REST_TICKS = 150;
constexpr int GIVE_UP_TICKS = 180;
constexpr int SMOKE_TICKS = 12;
constexpr float BODY_X = 1.0f, BODY_Y = -3.0f, BODY_RADIUS = 10.0f;

struct BatOps
{
	int idleClip, flyClip;
	bool (*advance)(SpriteAnim&);
	void (*move)(Enemy& e, float dt, float dx, float dy, float halfW, float halfH);
};

void initBat(Enemy& e, const BatOps& ops)
{
	animPlay(e.anim, ops.flyClip);
	e.timer1 = SPAWN_REST_TICKS;
}

bool atCeiling(const Enemy& e)
{
	return worldBoxSolid(e.x - 2.0f, e.y - 15.0f, e.x + 2.0f, e.y - 12.0f);
}

void spawnSmoke(const Enemy& e)
{
	// Spawn offset (-10, 20) plus the SmallSmoke sprite position (20, -13).
	const float x = e.x + 10.0f, y = e.y + 7.0f;
	if (!enemyNearView(x, y, 24.0f))
		return;
	const int clip = vfxFindAnim("battonBoneSmoke");
	if (clip >= 0)
		vfxSpawn(clip, x, y, 0.0f, 0.0f, false, vfxAnimLength(clip), false);
}

void rest(Enemy& e, int anim)
{
	e.vx = e.vy = 0.0f;
	animPlay(e.anim, anim);
	e.timer1 = REST_TICKS;
	e.timer2 = 0;
	e.timer3 = 0;
}

void updateBat(Enemy& e, const Player& player, float dt, const BatOps& ops)
{
	if (e.timer1 > 0)
	{
		if (--e.timer1 == 0)
			e.flag = false;
		ops.advance(e.anim);
		return;
	}
	const float dx = player.x - PLAYER_GODOT_X_OFFSET + 13.0f - e.x;
	const float dy = player.y - 15.0f - e.y;
	const float distance2 = dx * dx + dy * dy;
	// RayCastDown in batton_bone.tscn starts at y + 8 and ends at y + 16.
	if (!e.flag && water::surfaceRayHits(e.x, e.y + 8.0f, e.y + 16.0f))
	{
		e.flag = true;
		e.vy = -RETURN_SPEED;
	}
	if (e.flag)
	{
		if (atCeiling(e))
			rest(e, ops.idleClip);
		else
			e.vy += (-RETURN_SPEED - e.vy) * 0.8f;
	}
	else if (distance2 < CHASE_RANGE * CHASE_RANGE)
	{
		animPlay(e.anim, ops.flyClip);
		if (++e.timer2 >= GIVE_UP_TICKS || (fabsf(dx) < 3.0f && fabsf(dy) < 3.0f))
		{
			e.flag = true;
			e.vy = -RETURN_SPEED;
		}
		else
		{
			const float speed = CHASE_SPEED / sqrtf(distance2);
			e.vx += (dx * speed - e.vx) * 0.8f;
			e.vy += (dy * speed - e.vy) * 0.8f;
		}
	}
	else
		rest(e, ops.flyClip);

	if (e.timer1 == 0 && ++e.timer3 >= SMOKE_TICKS)
	{
		spawnSmoke(e);
		e.timer3 = 0;
	}
	ops.move(e, dt, BODY_X, BODY_Y, BODY_RADIUS, BODY_RADIUS);
	ops.advance(e.anim);
}

EnemyHurtBox batHurtBox(const Enemy& e)
{
	return { e.x + BODY_X, e.y + BODY_Y, BODY_RADIUS, BODY_RADIUS };
}

} // namespace

namespace swamp { namespace enemies {
namespace {

constexpr BatOps SWAMP_OPS = {
	BAT_IDLE, BAT_FLY, advance, moveFlying,
};

} // namespace

const EnemyDef BAT_DEF = {
	.hp = 1, .contactDamage = 1,
	.init = [](Enemy& e, const Player&) { initBat(e, SWAMP_OPS); },
	.update = [](Enemy& e, const Player& player, float dt) { updateBat(e, player, dt, SWAMP_OPS); },
	.hurtBox = batHurtBox,
	.debris = [](const Enemy& e) { debris(e, batton_boneDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y - 3.0f, false, c.tint); },
	.drawMargin = 24.0f,
};

} }

namespace desert { namespace enemies {
namespace {

constexpr BatOps DESERT_OPS = {
	BAT_IDLE, BAT_FLY, advance, moveFlying,
};

} // namespace

const EnemyDef BAT_DEF = {
	.hp = 1, .contactDamage = 1,
	.init = [](Enemy& e, const Player&) { initBat(e, DESERT_OPS); },
	.update = [](Enemy& e, const Player& player, float dt) { updateBat(e, player, dt, DESERT_OPS); },
	.hurtBox = batHurtBox,
	.debris = [](const Enemy& e) { debris(e, batton_boneDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y - 3.0f, false, c.tint); },
	.drawMargin = 24.0f,
};

} }
