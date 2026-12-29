#include <math.h>

#include "desert_enemy_internal.h"
#include "props.h"

namespace desert { namespace enemies {
namespace {

constexpr int SPINE_HP = 2;
constexpr int SPINE_DAMAGE = 3;
constexpr float SPEED = 200.0f;
constexpr float GRAVITY = 1200.0f;
constexpr int STUN_TICKS = 300;
// spine.tscn: horizontal 18 × 8 capsule, with its bottom at the node origin.
constexpr WalkerBody BODY = { 9.0f, 8, 0.0f, 0.0f };
constexpr float WALL_PROBE_START = 12.0f, WALL_PROBE_END = 19.0f;
constexpr float FLOOR_PROBE_X = 16.0f;

void init(Enemy& e, const Player&)
{
	e.dir = -1;
	e.flag = true; // moving
	animPlay(e.anim, SPINE_SPINNING);
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
}

void reverse(Enemy& e)
{
	e.dir = -e.dir;
	e.vx = -e.vx;
}

void checkPatrolEdge(Enemy& e)
{
	const float wallStart = e.x + e.dir * WALL_PROBE_START;
	const float wallEnd = e.x + e.dir * WALL_PROBE_END;
	const int floorColumn = (int)floorf(e.x + e.dir * FLOOR_PROBE_X);
	const int feet = (int)floorf(e.y);
	// RayCastWallLeft/Right at y - 6 and RayCastFloorLeft/Right from y - 3 to y + 7.
	if (worldBoxSolid(fminf(wallStart, wallEnd), e.y - 6.0f,
	                  fmaxf(wallStart, wallEnd), e.y - 5.0f) ||
	    !worldColumnSolid(floorColumn, feet - 3, feet + 8))
		reverse(e);
}

bool move(Enemy& e, float speed, float dt)
{
	return enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, speed, dt, BODY, true, true, GRAVITY);
}

void update(Enemy& e, const Player&, float dt)
{
	if (!e.flag && --e.timer1 == 0)
		e.flag = true;
	if (!e.flag)
	{
		if (e.anim.id == SPINE_SPINNING)
			animPlay(e.anim, SPINE_SLOWING);
		else if (e.anim.id == SPINE_SLOWING && advance(e.anim))
			animPlay(e.anim, SPINE_RETRACT);
		else if (e.anim.id == SPINE_RETRACT)
		{
			e.vx *= 0.7f;
			advance(e.anim);
		}
		move(e, e.vx, dt);
		return;
	}

	if (e.anim.id == SPINE_RETRACT || e.anim.id == SPINE_EXTEND)
	{
		if (e.anim.id == SPINE_RETRACT)
		{
			const int extendFrame = clips[SPINE_EXTEND].count - 1 - e.anim.frame;
			animPlay(e.anim, SPINE_EXTEND);
			e.anim.frame = extendFrame;
		}
		if (advance(e.anim))
			animPlay(e.anim, SPINE_SLOWING);
		move(e, 0.0f, dt);
		return;
	}
	if (e.anim.id == SPINE_SLOWING)
	{
		if (advance(e.anim))
			animPlay(e.anim, SPINE_SPINNING);
	}
	else
		advance(e.anim);

	if (e.grounded)
		checkPatrolEdge(e);
	e.vx += (e.dir * SPEED - e.vx) * 0.1f;
	if (move(e, e.vx, dt))
		reverse(e);
}

void stopMoving(Enemy& e)
{
	e.flag = false;
	e.timer1 = STUN_TICKS;
	e.flash = 6;
}

EnemyHurtBox hurtBox(const Enemy& e)
{
	return { e.x, e.y - 6.25f, 6.0f, 5.0f };
}

} // namespace

const EnemyDef SPINE_DEF = {
	.hp = SPINE_HP, .contactDamage = SPINE_DAMAGE,
	.init = init, .update = update, .hurtBox = hurtBox,
	.bodyArmored = [](const Enemy&) { return true; },
	.onArmorHit = [](Enemy& e, BusterCharge charge) {
		if (e.flag && charge != BusterCharge::None)
			stopMoving(e);
	},
	.debris = [](const Enemy& e) { debris(e, spineDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		drawClip(e.anim, c.x, c.y - 7.0f, false, c.tint);
	},
	.drawMargin = 24.0f, .fixedFacing = true,
	.isExposed = [](const Enemy& e) { return e.anim.id != SPINE_RETRACT && e.anim.id != SPINE_EXTEND; },
	.onSaberGuard = stopMoving,
};

} }
