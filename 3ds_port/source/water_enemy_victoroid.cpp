#include <algorithm>

#include "audio.h"
#include "enemy_system.h"
#include "water_enemies.h"
#include "water_enemy_internal.h"
#include "weapons.h"

namespace water::enemies {
namespace {

constexpr WalkerBody BODY = { 18.0f, 46, 20.0f, 0.0f, false, 0 };
constexpr float RANGE = 200.0f;
constexpr float LASER_SPEED = 300.0f;
constexpr float LASER_ANGLE = 35.0f * 3.14159265f / 180.0f;
constexpr int SHOT_COOLDOWN = 30, LASER_LIFE = 90, FADE_TICKS = 42;
constexpr int HURT_HP = 8, DEATH_TICKS = 180, EXPLOSION_INTERVAL = 12;

void fall(Enemy& e, float dt)
{
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, BODY, false, false);
}

void fire(Enemy& e, bool down)
{
	const float muzzleX = down ? 33.0f : 39.0f;
	const float x = e.x + muzzleX * e.dir - 1.0f, y = e.y + (down ? 2.0f : -16.0f);
	if (enemyShotSpawn({ true, SHOT_WATER_VICTOROID, false, x, y, LASER_SPEED * e.dir,
	                     down ? LASER_SPEED * 0.5f : 0.0f, 0, 0, LASER_LIFE, {} }))
		audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
	e.timer1 = SHOT_COOLDOWN;
}

void update(Enemy& e, const Player& player, float dt)
{
	fall(e, dt);
	if (e.timer1 > 0)
		--e.timer1;
	const int idle = e.flag ? VICTOROID_HURT : VICTOROID_IDLE;
	const int straight = e.flag ? VICTOROID_STRAIGHT_HURT : VICTOROID_STRAIGHT;
	const int down = e.flag ? VICTOROID_DOWN_HURT : VICTOROID_DOWN;
	if (playerDistanceSquared(e, player) >= RANGE * RANGE)
		animPlay(e.anim, idle);
	else if (e.anim.id == idle || (e.anim.id == down && e.anim.frame == 4))
		animPlay(e.anim, straight);
	else if (e.anim.id == straight && e.anim.frame == 5)
		animPlay(e.anim, down);

	if (e.timer1 == 0)
	{
		if (e.anim.id == straight && e.anim.frame == 3)
			fire(e, false);
		else if (e.anim.id == down && e.anim.frame == 2)
			fire(e, true);
	}
	advance(e.anim);
}

EnemyHurtBox bodyBox(const Enemy& e)
{
	return { e.x + (e.dir < 0 ? 5.0f : 0.0f), e.y - 4.0f, 18.25f, 23.0f };
}

EnemyHurtBox headBox(const Enemy& e)
{
	return { e.x + (e.dir < 0 ? -21.0f : 23.0f), e.y - 16.0f, 10.0f, 10.0f };
}

void spawnDefeatExplosion(float x, float y, bool flip)
{
	vfxSpawnLitEnemyExplosion(x, y, flip);
	// Victoroid can finish exploding after the camera has moved away.
	if (enemyNearView(x, y, ENEMY_SPAWN_MARGIN))
		audioPlaySfx(SFX_ENEMY_EXPLOSION);
}

bool onHit(Enemy& e)
{
	if (!e.flag && e.hp <= HURT_HP && e.hp > 0)
	{
		e.flag = true;
		animPlay(e.anim, VICTOROID_HURT);
		vfxSpawnExplosion(e.x + 8.0f, e.y, true);
		audioPlaySfx(SFX_ENEMY_EXPLOSION);
		vfxSpawnDebris(BROKEN_ARM, e.x, e.y, 1, DEBRIS_WATER_ENEMIES);
	}
	return false;
}

void updateDying(Enemy& e, float dt)
{
	fall(e, dt);
	if (e.anim.id == VICTOROID_DYING_SABER)
		advance(e.anim);
	if (e.deathTimer % EXPLOSION_INTERVAL == 0)
	{
		const int pulse = e.deathTimer / EXPLOSION_INTERVAL;
		spawnDefeatExplosion(e.x + (pulse * 11 % 37 - 18), e.y + (pulse * 23 % 51 - 40), pulse % 2);
	}
}

void touchLaser(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x + 0.25f, s.y, 4.75f, 1.0f }, *player))
		playerDamage(player, SHOT_DAMAGE, s.x);
}

void drawLaser(const Shot& s, const C2D_Image*, float ox, float oy)
{
	C2D_ImageTint tint;
	const int faded = std::max(0, FADE_TICKS - s.life);
	C2D_PlainImageTint(&tint, C2D_Color32(255, 255, 255, 255 - faded * 255 / 100), 0.0f);
	const float angle = s.vy == 0.0f ? 0.0f : s.vx < 0.0f ? -LASER_ANGLE : LASER_ANGLE;
	drawCentered(debrisImage(LASER_RECT), s.x + ox, s.y + oy, angle, &tint);
}

}

const EnemyDef VICTOROID_DEF = {
	.hp = 24, .contactDamage = 8,
	.init = [](Enemy& e, const Player&) {
		animPlay(e.anim, VICTOROID_IDLE);
		enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
	},
	.update = update, .updateDying = updateDying,
	.hurtBox = bodyBox,
	.extraContact = [](const Enemy& e, const Player& p, int damage) {
		return enemyOverlapsPlayer(headBox(e), p) ? 8 : damage;
	},
	.onHit = onHit,
	.onDefeat = [](Enemy& e) {
		if (weaponsApplyingSaberHit())
			animPlay(e.anim, VICTOROID_DYING_SABER);
		e.deathTimer = DEATH_TICKS;
		spawnDefeatExplosion(e.x, e.y, false);
		return DEFEAT_DEFERRED;
	},
	.debris = [](const Enemy& e) { spawnDebris(e, victoroidDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x, c.y - 9.0f, e.dir > 0, c.tint); },
	.drawMargin = 54.0f, .blinkWhenDying = true, .persistWhileDying = true, .dropAtSpawn = true,
	.traceShotParts = [](const Enemy& e, BusterSweep& sweep, int index) {
		traceBox(sweep, index, bodyBox(e));
		traceBox(sweep, index, headBox(e));
	},
	.weakToSpace = true,
};

const ShotDef VICTOROID_SHOT_DEF = {
	96.0f,
	[](Shot& s, float dt) { s.x += s.vx * dt; s.y += s.vy * dt; },
	touchLaser, drawLaser, nullptr,
};

}
