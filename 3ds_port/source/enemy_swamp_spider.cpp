#include <math.h>

#include "audio.h"
#include "camera.h"
#include "props.h"
#include "swamp_enemy_internal.h"
#include "swamp_enemy_spawns.h"
#include "swamp_gimmicks.h"
#include "weapons.h"

namespace swamp { namespace enemies {
namespace {

constexpr float SPEED = 80.0f;
constexpr float GRAVITY = 1300.0f;
constexpr float MOTOR_RANGE = 900.0f;
constexpr int MOTOR_TICKS = 77; // bulldozer.wav, 1.277 s
constexpr int LAND_TICKS = 120;
constexpr int DYING_TICKS = 150;
constexpr int DYING_FX_TICKS = 18;
constexpr int DYING_SMOKE_TICKS = 12;
constexpr WalkerBody BODY = { 33.0f, 20, 25.0f, 3.0f };

void init(Enemy& e, const Player&)
{
	animPlay(e.anim, SPIDER_FALL);
}

void stepBody(Enemy& e, float dt)
{
	// swamp_spider.tscn keeps the default mask (layer 1): the jet platforms and boxes are not solid to it.
	worldIgnoreStageSolids(true);
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, e.vx, dt,
	                BODY, false, false, GRAVITY, 1000.0f);
	worldIgnoreStageSolids(false);
}

void crushPump(const Enemy& e)
{
	// PumpDetect is a 20x20 area centered at (47, 7) and only sees pumps.
	static_assert(SWAMP_PUMP_COUNT <= 8, "pump indices exceed the Swamp hit mask");
	BusterSweep probe = {};
	probe.fromX = probe.toX = e.x + 47.0f;
	probe.y = e.y + 7.0f;
	probe.halfW = probe.halfH = 10.0f;
	probe.index = -1;
	probe.swampHits = (uint8_t)~((1u << SWAMP_PUMP_COUNT) - 1u);
	gimmicks::trace(probe);
	if (probe.index >= 0)
		gimmicks::hit(probe.index, 99);
}

void motor(Enemy& e, const Player& player)
{
	if (e.timer2 > 0)
		--e.timer2;
	const float distance = hypotf(e.x - player.x, e.y - player.y);
	if (e.timer2 == 0 && distance < MOTOR_RANGE)
	{
		audioPlaySfxAtVolume(SFX_BULLDOZER, 1.0f - distance / MOTOR_RANGE);
		e.timer2 = MOTOR_TICKS;
	}
}

void update(Enemy& e, const Player& player, float dt)
{
	crushPump(e);
	stepBody(e, dt);
	if (e.grounded && !e.flag)
	{
		e.flag = true;
		e.vx = 0.0f;
		e.timer1 = LAND_TICKS;
		animPlay(e.anim, SPIDER_LAND);
		audioPlaySfx(SFX_HEAVY_MACHINE);
		cameraShake(6.0f);
	}
	else if (!e.grounded && e.flag && e.vy > 350.0f)
	{
		e.flag = false;
		animPlay(e.anim, SPIDER_FALL);
	}
	if (e.timer1 > 0 && --e.timer1 == 0)
	{
		animPlay(e.anim, SPIDER_WALK);
		e.vx = SPEED * e.dir;
	}
	advance(e.anim);
	motor(e, player);
}

void dyingExplosions(const Enemy& e)
{
	const int phase = e.deathTimer / DYING_FX_TICKS;
	vfxSpawnExplosion(e.x - 25.0f + (phase * 13) % 71, e.y - 25.0f + (phase * 23) % 76, true);
	vfxSpawnExplosion(e.x + 45.0f - (phase * 17) % 71, e.y + 50.0f - (phase * 29) % 76);
}

DefeatResult defeat(Enemy& e)
{
	e.deathTimer = DYING_TICKS;
	e.vx = 0.0f;
	animPlay(e.anim, SPIDER_DYING);
	dyingExplosions(e);
	return DEFEAT_DEFERRED;
}

void updateDying(Enemy& e, float dt)
{
	stepBody(e, dt);
	const int elapsed = DYING_TICKS - e.deathTimer;
	if (elapsed % DYING_FX_TICKS == 0)
		dyingExplosions(e);
	if (elapsed % DYING_SMOKE_TICKS == 0)
	{
		smoke(e.x - 27.0f + elapsed % 50, e.y - 10.0f);
		smoke(e.x + 31.0f - elapsed % 55, e.y + 9.0f, true);
	}
}

}

const EnemyDef SPIDER_DEF = {
	.hp = 64, .contactDamage = 15, .init = init, .update = update, .updateDying = updateDying,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x - 6.0f, e.y, 37.0f, 11.0f }; },
	.onDefeat = defeat, .debris = [](const Enemy& e) { debris(e, swamp_spiderDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y, e.dir < 0, c.tint); },
	.drawMargin = 54.0f, .blinkWhenDying = true, .persistWhileDying = true,
	.despawnDistance = 2400.0f, .noDrop = true,
};

} }
