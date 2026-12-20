#include <algorithm>
#include <cmath>

#include "game_state.h"
#include "props.h"
#include "water_enemy_internal.h"

namespace water::enemies {
namespace {

constexpr float SPEED = 55.0f, VERTICAL_SPEED = 5.0f;
constexpr float BODY_RADIUS = 15.0f;
constexpr int TURN_TICKS = 24, BUBBLE_TICKS = 12;
constexpr int HURT_HP = 4;

// RayCast2D origins and endpoints in prop_fish.tscn, by facing.
struct Ray { int x0, y0, x1, y1; };
constexpr Ray LEFT[] = { {-18, 2, -43, 2}, {-18, -12, -43, -12}, {-17, -14, -24, -22}, {-16, 5, -24, 12} };
constexpr Ray RIGHT[] = { {19, 2, 44, 2}, {19, -12, 44, -12}, {19, -15, 26, -22}, {17, 4, 24, 12} };
constexpr Ray UP[] = { {14, -15, 14, -36}, {-13, -15, -13, -36} };
constexpr Ray DOWN[] = { {14, 4, 14, 30}, {-13, 4, -13, 30} };

template <size_t N>
bool seesTerrain(const Enemy& e, const Ray (&rays)[N])
{
	for (const Ray& ray : rays)
	{
		const int x = (int)std::floor(e.x), y = (int)std::floor(e.y);
		const int dx = ray.x1 - ray.x0, dy = ray.y1 - ray.y0;
		if (!worldBoxSolid(x + std::min(ray.x0, ray.x1), y + std::min(ray.y0, ray.y1),
		                   x + std::max(ray.x0, ray.x1) + 1, y + std::max(ray.y0, ray.y1) + 1))
			continue;
		if (dx == 0 || dy == 0)
			return true;
		const int length = std::max(std::abs(dx), std::abs(dy));
		for (int i = 0; i <= length; ++i)
			if (worldSolidPixel(x + ray.x0 + dx * i / length, y + ray.y0 + dy * i / length))
				return true;
	}
	return false;
}

bool bodyBlocked(float x, float y)
{
	// The body collider remains at x - 5 when the sprites turn.
	const float cx = x - 5.0f;
	return worldBoxSolid(cx - BODY_RADIUS, y - BODY_RADIUS, cx + BODY_RADIUS, y + BODY_RADIUS);
}

void update(Enemy& e, const Player&, float dt)
{
	if (e.timer1 > 0)
		--e.timer1;
	const bool slowed = e.anim2.frame == 3 || e.anim2.frame == 4;
	const float speed = slowed ? SPEED / 3.0f : SPEED;
	const float blend = dt * 4.0f;
	e.vx += ((e.flag ? 0.0f : speed * e.dir) - e.vx) * blend;
	e.vy = e.flag ? VERTICAL_SPEED : e.vy + (VERTICAL_SPEED * e.state - e.vy) * blend;

	if (e.dir < 0 ? seesTerrain(e, LEFT) : seesTerrain(e, RIGHT))
	{
		e.vx = 0.0f;
		if (e.timer1 == 0)
		{
			e.timer1 = TURN_TICKS;
			e.dir = -e.dir;
		}
	}
	if (e.state < 0 ? seesTerrain(e, UP) : seesTerrain(e, DOWN))
		e.state = -e.state;

	const float x = e.x + e.vx * dt, y = e.y + e.vy * dt;
	if (!bodyBlocked(x, e.y))
		e.x = x;
	if (!bodyBlocked(e.x, y))
		e.y = y;
	if (!e.flag)
	{
		advance(e.anim2);
		if (++e.timer2 == BUBBLE_TICKS)
		{
			e.timer2 = 0;
			spawnBubble(e.x - 17.0f * e.dir, e.y - 3.0f, 50.0f);
		}
	}
	if (!e.flag || ++e.timer3 % 5 == 0)
		advance(e.anim);
}

bool onHit(Enemy& e)
{
	if (!e.flag && e.hp <= HURT_HP && e.hp > 0)
	{
		e.flag = true;
		vfxSpawnExplosion(e.x + 8.0f, e.y + 15.0f, true);
		vfxSpawnDebris(BROKEN_FIN, e.x + 8.0f * e.dir, e.y + 7.0f, -e.dir, DEBRIS_WATER_ENEMIES);
	}
	return false;
}

}

const EnemyDef PROP_FISH_DEF = {
	.hp = 8, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) {
		e.state = 1;
		animPlay(e.anim, PROP_FISH_BODY);
		animPlay(e.anim2, PROP_FISH_FIN);
	},
	.update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, 17.0f, 9.0f }; },
	.onHit = onHit,
	.debris = [](const Enemy& e) { spawnDebris(e, prop_fishDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		SpriteAnim body = e.anim, fin = e.anim2;
		if (gameState.lightsEnabled)
		{
			body.id = PROP_FISH_BODY_LIT;
			fin.id = PROP_FISH_FIN_LIT;
		}
		drawClip(body, c.x, c.y, e.dir > 0, c.tint);
		if (!e.flag)
			drawClip(fin, c.x + 8.0f * e.dir, c.y + 12.0f, e.dir > 0, c.tint);
	},
	.drawMargin = 32.0f,
};

}
