#include "air_enemy_internal.h"
#include "gameplay_anims.h"
#include "snow_enemy_art.h"
#include "swamp_enemy_art.h"

namespace air::enemies {
namespace {

LitClip phunterClip(int id)
{
	switch (id)
	{
		case PHUNTER_RUN: return LIT_PHUNTER_RUN;
		case PHUNTER_SHOOT: return LIT_PHUNTER_SHOOT;
		case PHUNTER_HURT: return LIT_PHUNTER_HURT;
		case PHUNTER_DYING_SABER: return LIT_PHUNTER_DYING_SABER;
		default: return LIT_PHUNTER_IDLE;
	}
}

LitClip driverClip(int id)
{
	switch (id)
	{
		case swamp::enemies::DRIVER_SHOOT: return LIT_DRIVER_SHOOT;
		case swamp::enemies::DRIVER_DAMAGED: return LIT_DRIVER_DAMAGED;
		default: return LIT_DRIVER_IDLE;
	}
}

}

bool drawReusedEnemy(const Enemy& e, const EnemyDrawCtx& ctx)
{
	const bool mirror = e.dir > 0;
	const bool lights = gameState.lightsEnabled;
	// The permanent Phunter art has Intro's dark palette baked into it.
	if (e.type == ENEMY_PHUNTER)
	{
		drawAppearance(phunterClip(e.anim.id), e.anim.frame, ctx.x, ctx.y, ctx.tint, mirror, lights);
		return true;
	}
	if (!lights)
		return false;

	LitClip clip;
	float y = ctx.y;
	switch (e.type)
	{
		case ENEMY_COPTER:
			clip = LIT_COPTER_IDLE;
			y -= 5.0f;
			break;
		case ENEMY_CANNON_DRIVER:
			clip = driverClip(e.anim.id);
			y += e.flag ? 9.0f : -31.0f;
			break;
		case ENEMY_GROUND_CANNON:
			clip = e.anim.id == swamp::enemies::CANNON_SHOOT ? LIT_GROUND_SHOOT : LIT_GROUND_IDLE;
			y -= 17.0f;
			break;
		case ENEMY_STORK:
			if (!e.flag)
				return true;
			drawAppearance(LIT_STORK_BODY, e.anim.frame, ctx.x, ctx.y, ctx.tint, mirror, true);
			drawAppearance(LIT_STORK_JETS, e.anim2.frame, ctx.x - 22.0f * e.dir, ctx.y + 4.0f,
			               ctx.tint, mirror, true);
			return true;
		case ENEMY_BIRDY:
			clip = e.anim.id == BIRDY_FLY ? LIT_BIRDY_FLY : LIT_BIRDY_IDLE;
			break;
		case ENEMY_PUSHER:
			clip = LIT_PUSHER_WALK;
			break;
		default:
			return false;
	}
	drawAppearance(clip, e.anim.frame, ctx.x, y, ctx.tint, mirror, true);
	return true;
}

}
