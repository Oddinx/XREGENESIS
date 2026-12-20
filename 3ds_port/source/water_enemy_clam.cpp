#include <cmath>

#include "audio.h"
#include "fire_entities.h"
#include "fire_entities_data.h"
#include "water_enemy_internal.h"

namespace water::enemies {
namespace {

constexpr float RANGE = 120.0f;
constexpr float BOLT_SPEED = 145.0f;
constexpr float BOLT_ROTATION_PER_TICK = 400.0f / 60.0f;
constexpr int BOLT_LIFE = 90;
constexpr int CHECK_TICKS = 60; // playerCheckTimer uses Godot's default wait time.
constexpr int ARM_TICKS = 42;
constexpr int CLOSE_TICKS = 48;

void bubbles(const Enemy& e)
{
	spawnBubble(e.x + 12.0f * e.dir, e.y + 18.0f, 50.0f);
}

void open(Enemy& e)
{
	animPlay(e.anim, CLAM_OPEN);
	bubbles(e);
}

void fire(const Enemy& e, const Player& player)
{
	const float dx = player.x - PLAYER_GODOT_X_OFFSET + 15.0f - e.x;
	const float dy = player.y - e.y;
	const float length = std::hypot(dx, dy);
	const float scale = length > 0.0f ? BOLT_SPEED / length : 0.0f;
	const float x = e.x + 23.0f * e.dir, y = e.y - (e.dir < 0 ? 5.0f : 6.0f);
	if (enemyShotSpawn({ true, SHOT_WATER_CLAM, false, x, y, 0, 0, dx * scale, dy * scale,
	                     BOLT_LIFE, { FE_SHOT_METALL, 0, 0 } }))
		audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
}

void update(Enemy& e, const Player& player, float)
{
	const bool nearby = playerDistanceSquared(e, player) < RANGE * RANGE;
	if (--e.timer1 == 0)
	{
		e.timer1 = ARM_TICKS;
		e.flag |= nearby;
	}
	if (nearby && e.timer2 == 0)
		e.timer2 = CHECK_TICKS;
	if (e.timer2 > 0 && --e.timer2 == 0)
	{
		if (nearby && e.anim.id == CLAM_IDLE)
			open(e);
		else if (e.anim.id == CLAM_OPEN && !e.flag)
			animPlay(e.anim, CLAM_CLOSE);
	}
	if (++e.timer3 == CHECK_TICKS)
	{
		e.timer3 = 0;
		if (e.anim.id == CLAM_IDLE)
			bubbles(e);
	}

	if (e.state && --e.state == 0)
	{
		e.flag = false;
		animPlay(e.anim, CLAM_CLOSE);
	}
	if (e.anim.id == CLAM_CLOSE && e.anim.frame == 6)
		animPlay(e.anim, CLAM_IDLE);
	else if (e.anim.id == CLAM_OPEN && e.anim.frame == 5 && e.flag)
		animPlay(e.anim, CLAM_ATTACK);
	else if (e.anim.id == CLAM_ATTACK && e.anim.frame == 1 && !e.state)
	{
		fire(e, player);
		e.state = CLOSE_TICKS;
	}
	advance(e.anim);
}

bool armored(const Enemy& e)
{
	return (e.anim.id != CLAM_OPEN || e.anim.frame <= 1) && e.anim.id != CLAM_ATTACK;
}

void updateBolt(Shot& s, float dt)
{
	s.vx += 0.8f * (s.targetVx - s.vx);
	s.vy += 0.8f * (s.targetVy - s.vy);
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	animAdvance(s.anim, feAnims, feSteps);
}

void touchBolt(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x, s.y - 1.0f, 3.0f, 3.0f }, *player))
		playerDamage(player, SHOT_DAMAGE, s.x);
}

void drawBolt(const Shot& s, const C2D_Image*, float ox, float oy)
{
	const FeStep& frame = feSteps[feAnims[s.anim.id].start + s.anim.frame];
	drawCentered(feImage(frame.rect), s.x + ox, s.y + oy, (BOLT_LIFE - s.life) * BOLT_ROTATION_PER_TICK, nullptr);
}

}

const EnemyDef CLAM_DEF = {
	.hp = 4, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) { animPlay(e.anim, CLAM_IDLE); e.timer1 = ARM_TICKS; },
	.update = update,
	.hurtBox = [](const Enemy& e) {
		const bool closed = armored(e);
		return EnemyHurtBox{ e.x + (closed ? 11.0f : 15.0f) * e.dir, e.y + (closed ? 1.0f : -6.0f),
		                     10.0f, 13.0f };
	},
	.bodyArmored = armored,
	.onArmorHit = [](Enemy& e, BusterCharge) { if (e.anim.id == CLAM_IDLE) open(e); },
	.debris = [](const Enemy& e) { spawnDebris(e, clamDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		drawClip(e.anim, c.x + 31.0f * e.dir, c.y - 21.0f, e.dir < 0, c.tint);
	},
	.drawMargin = 40.0f, .dropAtSpawn = true,
};

const ShotDef CLAM_SHOT_DEF = { 96.0f, updateBolt, touchBolt, drawBolt, nullptr };

}
