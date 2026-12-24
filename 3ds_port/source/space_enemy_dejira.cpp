#include <math.h>

#include "audio.h"
#include "space_enemy_internal.h"

namespace space::enemies {
namespace {

// dejira.gd and dejira.tscn.
constexpr int HP = 2;
constexpr int DAMAGE = 4;
constexpr float SPEED = 120.0f;
constexpr float STARTING_DISTANCE = 75.0f;

void init(Enemy& e, const Player&)
{
	e.scratch.origin = { e.x, e.y };
	e.vx = 0.0f;
	e.vy = 0.0f;
	e.flag = false;  // turning
	e.flag2 = true;  // can_sound
	animPlay(e.anim, DEJIRA_DEFAULT);
	animPlay(e.anim2, DEJIRA_JETS);
}

void update(Enemy& e, const Player&, float dt)
{
	if (!e.flag)
	{
		const float offset = e.x - e.scratch.origin.x;
		const bool pastLimit = (e.dir == 1 && offset > STARTING_DISTANCE) ||
		                       (e.dir == -1 && offset < -STARTING_DISTANCE);
		if (pastLimit)
		{
			if (e.vx > -10.0f && e.vx < 10.0f)
			{
				e.vx = 0.0f;
				animPlay(e.anim, DEJIRA_TURN);
				e.flag = true;
			}
			else
				e.vx *= 0.5f;
		}
		else
		{
			e.vx += (SPEED * e.dir - e.vx) * 0.02f;
			animPlay(e.anim, DEJIRA_DEFAULT);
		}
	}
	else if (e.anim.frame >= 8)
	{
		e.dir = -e.dir;
		e.flag2 = true;
		animPlay(e.anim, DEJIRA_DEFAULT);
		e.flag = false;
		e.x += e.dir * 5.0f;
	}

	if (!e.flag)
	{
		advance(e.anim2);
		if (e.anim2.frame == 1)
		{
			if (e.flag2)
			{
				e.flag2 = false;
				if (enemyNearView(e.x, e.y, 48.0f))
					audioPlaySfx(SFX_ENEMY_SOUND13);
			}
		}
		else
			e.flag2 = true;
	}

	e.x += e.vx * dt;
	advance(e.anim);
}

void drawDejira(const Enemy& e, const EnemyDrawCtx& ctx)
{
	const bool flip = e.dir > 0;
	drawEnemyClip(e, ctx, e.anim, ctx.x, ctx.y - 1.0f, flip);
	if (!e.flag)
	{
		const float jetsX = ctx.x + (flip ? -25.0f : 26.0f);
		drawEnemyClip(e, ctx, e.anim2, jetsX, ctx.y - 1.0f, flip, 0.875f);

		const ArtClip& frontClip = clips[DEJIRA_FRONT_FX];
		int totalTicks = 0;
		for (int i = 0; i < frontClip.count; ++i)
			totalTicks += steps[frontClip.start + i].ticks;
		if (totalTicks > 0)
		{
			int phase = (int)(ctx.tick % (unsigned)totalTicks);
			int frame = 0;
			while (frame + 1 < frontClip.count && phase >= steps[frontClip.start + frame].ticks)
			{
				phase -= steps[frontClip.start + frame].ticks;
				++frame;
			}
			const SpriteAnim frontAnim = { DEJIRA_FRONT_FX, frame, 0 };
			const float fxX = jetsX + (flip ? 33.0f : -33.0f);
			drawEnemyClip(e, ctx, frontAnim, fxX, ctx.y - 1.0f, !flip, 0.682f);
		}
	}
}

} // namespace

const EnemyDef DEJIRA_DEF = {
	.hp = HP, .contactDamage = DAMAGE,
	.init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, 9.0f, 9.0f }; },
	.debris = [](const Enemy& e) { enemySpawnDebrisParts(e.x, e.y, dejiraDebris, DEBRIS_SPACE_ENEMIES); },
	.draw = drawDejira,
	.drawMargin = 48.0f, .fixedFacing = true,
};

}
