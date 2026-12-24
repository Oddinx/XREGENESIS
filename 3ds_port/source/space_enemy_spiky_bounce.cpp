#include <math.h>

#include "audio.h"
#include "props.h"
#include "space_enemy_internal.h"

namespace space::enemies {
namespace {

// spiky_bounce.gd and spiky_bounce.tscn.
constexpr int HP = 4;
constexpr int DAMAGE = 4;
constexpr float SPEED = 200.0f;
constexpr float GRAVITY = 200.0f;
constexpr float MAX_FALL = 1000.0f;
constexpr float RADIUS = 10.0f;

bool rayDown(float x, float y)
{
	const int top = (int)floorf(y + 4.0f);
	const int bottom = (int)ceilf(y + 14.0f);
	return worldColumnSolid((int)floorf(x - 8.0f), top, bottom) ||
	       worldColumnSolid((int)floorf(x + 9.0f), top, bottom);
}

bool rayUp(float x, float y)
{
	const int top = (int)floorf(y - 13.0f);
	const int bottom = (int)ceilf(y - 3.0f);
	return worldColumnSolid((int)floorf(x - 8.0f), top, bottom) ||
	       worldColumnSolid((int)floorf(x + 9.0f), top, bottom);
}

void init(Enemy& e, const Player&)
{
	e.dir = -1;
	e.vx = 0.0f;
	e.vy = 0.0f;
	animPlay(e.anim, SPIKY_BOUNCE_DEFAULT);
}

void update(Enemy& e, const Player&, float dt)
{
	const bool downHit = rayDown(e.x, e.y);
	if (!downHit && e.vy < MAX_FALL)
	{
		e.vy += GRAVITY * dt;
		if (e.vy > MAX_FALL)
			e.vy = MAX_FALL;
	}

	if (e.dir == 1 && downHit)
	{
		e.dir = -1;
		animPlay(e.anim, SPIKY_BOUNCE_BOUNCE);
		if (enemyNearView(e.x, e.y, 48.0f))
			audioPlaySfx(SFX_ENEMY_LAND);
	}
	else if (e.dir == -1 && rayUp(e.x, e.y))
	{
		e.dir = 1;
		animPlay(e.anim, SPIKY_BOUNCE_BOUNCE);
	}

	const float target = (e.anim.id == SPIKY_BOUNCE_DEFAULT ? SPEED : SPEED * 0.5f) * e.dir;
	e.vy += (target - e.vy) * 0.05f;

	const float nextY = e.y + e.vy * dt;
	if (!worldBoxSolid(e.x - RADIUS, nextY - RADIUS, e.x + RADIUS, nextY + RADIUS))
		e.y = nextY;
	else
		e.vy = 0.0f;

	advance(e.anim);
	if (e.anim.id == SPIKY_BOUNCE_BOUNCE && e.anim.frame >= 4)
		animPlay(e.anim, SPIKY_BOUNCE_DEFAULT);
}

} // namespace

const EnemyDef SPIKY_BOUNCE_DEF = {
	.hp = HP, .contactDamage = DAMAGE,
	.init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, RADIUS, RADIUS }; },
	.debris = [](const Enemy& e) { enemySpawnDebrisParts(e.x, e.y, spikyBounceDebris, DEBRIS_SPACE_ENEMIES); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& ctx) {
		drawEnemyClip(e, ctx, e.anim, ctx.x, ctx.y);
	},
	.drawMargin = 32.0f, .fixedFacing = true,
};

}
