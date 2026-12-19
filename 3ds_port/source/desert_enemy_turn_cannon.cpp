#include <math.h>

#include "desert_enemy_internal.h"

namespace desert { namespace enemies {
namespace {

constexpr int TURN_CANNON_HP = 4;
constexpr int TURN_CANNON_DAMAGE = 4;
constexpr float RANGE = 250.0f;
constexpr float SHOT_SPEED = 180.0f;
constexpr float STRAIGHT_SPEED = 220.0f;
constexpr int COOLDOWN_TICKS = 30;
constexpr float HALF_PI = 1.5707963f;
constexpr float PI_F = 3.1415927f;
constexpr float SPRITE_OFFSET_Y = -9.0f;
constexpr float HURTBOX_OFFSET_Y = -10.0f; // turn_cannon.tscn, Damage and its child shape

// Mount codes from enemies.gd: 2 = floor, 3 = right wall, 4 = left wall, 5 = ceiling.
float mountAngle(int mount)
{
	switch (mount)
	{
		case 3: return -HALF_PI;
		case 4: return HALF_PI;
		case 5: return PI_F;
		default: return 0.0f;
	}
}

void rotateVec(float angle, float lx, float ly, float& ox, float& oy)
{
	const float c = cosf(angle);
	const float s = sinf(angle);
	ox = lx * c - ly * s;
	oy = lx * s + ly * c;
}

void fireBarrels(const Enemy& e, bool angled)
{
	const float angle = e.scratch.cannon.angle;
	const float lx = angled ? 10.0f : 16.0f;
	const float ly = angled ? -18.0f : -11.0f;
	const float vx = angled ? SHOT_SPEED : STRAIGHT_SPEED;
	const float vy = angled ? -SHOT_SPEED : 0.0f;
	for (int side = -1; side <= 1; side += 2)
	{
		float px, py, svx, svy;
		rotateVec(angle, side * lx, ly, px, py);
		rotateVec(angle, side * vx, vy, svx, svy);
		spawnTurnCannonShot(e.x + px, e.y + py, svx, svy);
		smallSmoke(e.x + px, e.y + py);
	}
}

void init(Enemy& e, const Player&)
{
	// Enemy::dir is normalized for movement. Read the mount from the authored spawn.
	const int mount = e.spawnIndex >= 0 ? enemySystemSet()->spawns[e.spawnIndex].dir : 0;
	e.scratch.cannon.angle = mountAngle(mount);
	animPlay(e.anim, TURN_CANNON_IDLE);
	e.timer1 = COOLDOWN_TICKS;
	e.flag = false;  // shooting
	e.flag2 = false; // false = last was straight, so next is angled
}

void update(Enemy& e, const Player& player, float)
{
	if (!e.flag)
	{
		if (e.timer1 > 0)
		{
			--e.timer1;
			return;
		}
		const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.x;
		const float dy = player.y - e.y;
		if (dx * dx + dy * dy < RANGE * RANGE)
		{
			e.flag = true;
			e.flag2 = !e.flag2;
			animPlay(e.anim, e.flag2 ? TURN_CANNON_ANGLED : TURN_CANNON_STRAIGHT);
		}
		return;
	}

	advance(e.anim);
	if (e.anim.frame >= 3)
	{
		fireBarrels(e, e.flag2);
		e.flag = false;
		e.timer1 = COOLDOWN_TICKS;
	}
}

EnemyHurtBox hurtBox(const Enemy& e)
{
	float ox, oy;
	rotateVec(e.scratch.cannon.angle, 0.0f, HURTBOX_OFFSET_Y, ox, oy);
	return { e.x + ox, e.y + oy, 10.0f, 10.0f };
}

void draw(const Enemy& e, const EnemyDrawCtx& c)
{
	const float angle = e.scratch.cannon.angle;
	float ox, oy;
	rotateVec(angle, 0.0f, SPRITE_OFFSET_Y, ox, oy);
	drawClip(e.anim, c.x + ox, c.y + oy, false, c.tint, angle);
}

} // namespace

const EnemyDef TURN_CANNON_DEF = {
	.hp = TURN_CANNON_HP, .contactDamage = TURN_CANNON_DAMAGE,
	.init = init, .update = update, .hurtBox = hurtBox,
	.debris = [](const Enemy& e) { debris(e, turn_cannonDebris); },
	.draw = draw, .drawMargin = 24.0f, .fixedFacing = true,
};

} }
