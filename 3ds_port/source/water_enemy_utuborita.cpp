#include "audio.h"
#include "camera.h"
#include "collision_rect.h"
#include "water_enemy_internal.h"

namespace water::enemies {
namespace {

constexpr float RANGE = 100.0f;
constexpr int APPEAR_BUFFER_TICKS = 48, BEEP_TICKS = 60;
constexpr int CONTACT_DAMAGE = 6;
constexpr float FRAME_CENTER = 53.0f * 0.5f; // Utuborita's Godot sprite uses centered = false.

void transition(Enemy& e, int clip)
{
	animPlay(e.anim, clip);
	e.timer1 = APPEAR_BUFFER_TICKS;
	audioPlaySfx(SFX_SWAMP_SMASH);
	for (int i = -1; i <= 1; ++i)
		vfxSpawnDebris(utuboritaDebris[1], e.x + 4.0f * i, e.y - 4.0f, i < 0 ? -1 : 1,
		               DEBRIS_WATER_ENEMIES);
	if (clip == UTUBORITA_APPEAR)
		cameraShake(1.0f);
}

bool detectsPlayer(const Enemy& e, const Player& player)
{
	const collision::Rect body = collision::playerRect(player);
	const float rayY = e.y - 25.0f;
	return body.top <= rayY && rayY <= body.bottom &&
	       ((body.left <= e.x - 6.0f && body.right >= e.x - 87.0f) ||
	        (body.left <= e.x + 90.0f && body.right >= e.x + 8.0f));
}

void update(Enemy& e, const Player& player, float)
{
	e.dir = player.x - PLAYER_GODOT_X_OFFSET < e.x ? -1 : 1;
	if (e.timer1 > 0)
		--e.timer1;
	if (e.timer2 > 0)
		--e.timer2;
	if (e.timer1 == 0)
	{
		const bool nearby = playerDistanceSquared(e, player) < RANGE * RANGE;
		if (nearby && e.anim.id == UTUBORITA_HIDE)
			transition(e, UTUBORITA_APPEAR);
		else if (!nearby && e.anim.id != UTUBORITA_HIDE)
			transition(e, UTUBORITA_HIDE);
	}

	if (e.anim.id == UTUBORITA_APPEAR && e.anim.frame >= 3)
		e.flag = true;
	else if (e.anim.id == UTUBORITA_HIDE && e.anim.frame >= 3)
		e.flag = false;
	if (e.anim.id == UTUBORITA_APPEAR && e.anim.frame == 4)
		animPlay(e.anim, UTUBORITA_IDLE);

	if (e.flag && (e.anim.id == UTUBORITA_IDLE || e.anim.id == UTUBORITA_ATTACK))
		animPlay(e.anim, detectsPlayer(e, player) ? UTUBORITA_ATTACK : UTUBORITA_IDLE);
	if (e.anim.id == UTUBORITA_ATTACK && e.anim.frame == 3 && e.timer2 == 0)
	{
		audioPlaySfx(SFX_WATER_LIGHT_BEEP);
		e.timer2 = BEEP_TICKS;
	}
	advance(e.anim);
}

EnemyHurtBox bodyBox(const Enemy& e)
{
	return { e.x, e.y - 10.0f, 9.0f, 9.0f };
}

EnemyHurtBox headBox(const Enemy& e)
{
	return { e.x + 19.0f * e.dir, e.y - 30.0f, 9.0f, 9.0f };
}

}

const EnemyDef UTUBORITA_DEF = {
	.hp = 6, .contactDamage = CONTACT_DAMAGE,
	.init = [](Enemy& e, const Player&) {
		e.dir = -1;
		e.anim = { UTUBORITA_HIDE, clips[UTUBORITA_HIDE].count - 1, 0 };
	},
	.update = update,
	.hurtBox = bodyBox,
	.extraContact = [](const Enemy& e, const Player& p, int damage) {
		return enemyOverlapsPlayer(headBox(e), p) ? CONTACT_DAMAGE : damage;
	},
	.debris = [](const Enemy& e) { spawnDebris(e, utuboritaDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		const float left = c.x - (e.dir < 0 ? 41.0f : 12.0f);
		drawLitEnemyClip(e, left + FRAME_CENTER, c.y - 52.0f + FRAME_CENTER, e.dir > 0, c);
	},
	.drawMargin = 40.0f,
	.traceShotParts = [](const Enemy& e, BusterSweep& sweep, int index) {
		traceBox(sweep, index, bodyBox(e));
		traceBox(sweep, index, headBox(e));
	},
	.isExposed = [](const Enemy& e) { return e.flag; },
};

}
