#include <cmath>

#include "props.h"
#include "water.h"
#include "water_enemy_internal.h"

namespace water::enemies {
namespace {

constexpr float SPEED = 60.0f;
constexpr float RISE_FACTOR[] = { 0.2f, 0.3f, 0.4f, 0.6f, 0.8f, 1.1f };
constexpr float BODY_RADIUS = 7.071068f;

void update(Enemy& e, const Player&, float dt)
{
	const int x = (int)std::floor(e.x), y = (int)std::floor(e.y);
	if (e.flag)
	{
		if (worldColumnSolid(x, y + 7, y + 27))
		{
			e.flag = false;
			e.vy = 0.0f;
			animPlay(e.anim, JELLY_START_RISE);
		}
		else if (e.anim.id == JELLY_START_FALL && e.anim.frame == 4)
		{
			animPlay(e.anim, JELLY_FALL);
			e.vy = SPEED;
		}
	}
	else if (e.anim.id == JELLY_START_RISE)
	{
		if (e.anim.frame == 4)
			animPlay(e.anim, JELLY_RISE);
	}
	else if (water::surfaceRayHits(e.x, e.y - 9.0f, e.y - 28.0f) || worldColumnSolid(x, y - 28, y - 8))
	{
		e.flag = true;
		e.vy = 0.0f;
		animPlay(e.anim, JELLY_START_FALL);
	}
	else
	{
		const int phase = 5 - std::abs(7 - e.anim.frame);
		const float speed = SPEED * RISE_FACTOR[phase > 0 ? phase : 0];
		e.vy += (-speed - e.vy) * 0.2f;
	}
	const float ny = e.y + e.vy * dt;
	// Check the leading edge so narrow passages do not pin a jellyfish on the opposite edge.
	const float edge = ny + (e.vy < 0.0f ? -BODY_RADIUS : BODY_RADIUS);
	if (!worldBoxSolid(e.x - BODY_RADIUS, edge, e.x + BODY_RADIUS, edge + 1.0f))
		e.y = ny;
	else
		e.vy = 0.0f;
	advance(e.anim);
}

}

const EnemyDef JELLY_FISH_DEF = {
	.hp = 4, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) { animPlay(e.anim, JELLY_RISE); },
	.update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x - 1.0f, e.y, 8.0f, 8.0f }; },
	.debris = [](const Enemy& e) { spawnDebris(e, jelly_fishDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawLitEnemyClip(e, c.x, c.y, false, c); },
	.drawMargin = 20.0f,
	.weakToTrain = true,
};

}
