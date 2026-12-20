#include <cmath>

#include "stage.h"
#include "swamp_enemy_internal.h"

namespace swamp { namespace enemies {
namespace {

constexpr float SPEED = 85.0f;
constexpr float PATROL_RADIUS = 170.0f;
constexpr float DIP_DEPTH = 50.0f;
constexpr int FLOOR_RAY_LENGTH = 33;
constexpr int TURN_WAIT_TICKS = 48;
constexpr int SHOT_COOLDOWN = 120;
constexpr int DETECT_LEFT = 1;
constexpr int DETECT_RIGHT = 2;

void init(Enemy& e, const Player&)
{
	e.dir = -1;
	e.scratch.origin = { e.x, e.y };
	animPlay(e.anim, TOMBORT_FLY);
}

void detect(Enemy& e, const Player& player)
{
	const bool left = enemyOverlapsPlayer({ e.x - 90.0f, e.y + 63.0f, 43.125f, 35.125f }, player);
	const bool right = enemyOverlapsPlayer({ e.x + 81.0f, e.y + 62.0f, 43.125f, 35.125f }, player);
	const int inside = (left ? DETECT_LEFT : 0) | (right ? DETECT_RIGHT : 0);
	const int entered = inside & ~e.timer3;
	e.timer3 = inside;
	const int forward = e.dir < 0 ? DETECT_LEFT : DETECT_RIGHT;
	if (entered & forward)
	{
		if (e.timer2 == 0)
		{
			animPlay(e.anim, TOMBORT_ATTACK);
			e.vx = 0.0f;
		}
	}
	else if (entered)
		e.flag = true; // dip when the player enters the rear detector
}

bool seesFloor(const Enemy& e)
{
	const int x = (int)std::floor(e.x), y = (int)std::floor(e.y);
	return stageColumnSolid(x, y, y + FLOOR_RAY_LENGTH + 1);
}

void patrol(Enemy& e)
{
	if ((e.x - e.scratch.origin.x) * e.dir >= PATROL_RADIUS)
	{
		e.dir = -e.dir;
		e.vx = 0.0f;
		e.timer1 = TURN_WAIT_TICKS;
		return;
	}
	e.vx += (e.dir * SPEED - e.vx) * 0.1f;
	const float dy = e.y - e.scratch.origin.y;
	if (e.flag && (dy > DIP_DEPTH || seesFloor(e)))
	{
		e.flag = false;
		return;
	}
	const float targetVy = e.flag ? SPEED / 3.0f : dy > 0.0f ? -SPEED / 3.0f : 0.0f;
	e.vy += (targetVy - e.vy) * 0.1f;
}

void update(Enemy& e, const Player& player, float dt)
{
	if (e.timer2 > 0)
		--e.timer2;
	if (e.timer1 > 0)
		--e.timer1;
	detect(e, player);
	if (e.anim.id == TOMBORT_ATTACK)
	{
		if (e.anim.frame == 2 && e.timer2 == 0)
		{
			spawnTombortBolts(e.x - e.dir * 8.0f, e.y + 11.0f, e.dir);
			e.timer2 = SHOT_COOLDOWN;
		}
		else if (e.anim.frame == 6)
			animPlay(e.anim, TOMBORT_FLY);
	}
	else if (e.timer1 == 0)
		patrol(e);
	// The body has collision_mask = 0 in tombort.tscn. Only RayCastFloor probes terrain.
	e.x += e.vx * dt;
	e.y += e.vy * dt;
	advance(e.anim);
}

}

const EnemyDef TOMBORT_DEF = {
	.hp = 4, .contactDamage = 3, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y + 3.0f, 10.0f, 5.0f }; },
	.debris = [](const Enemy& e) { debris(e, tombortDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y, e.dir > 0, c.tint); },
	.drawMargin = 28.0f, .noDrop = true,
};

} }
