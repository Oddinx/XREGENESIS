#include "boss_swamp.h"
#include "boss_swamp_internal.h"

#include <algorithm>
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "props.h"
#include "vfx.h"

namespace swamp::boss {
namespace {

constexpr float PARACHUTE_RADIUS = 4.0f;
constexpr float PARACHUTE_X = -1.0f;
constexpr float PARACHUTE_Y = 8.0f;
constexpr int PARACHUTE_LIFE = 420;
constexpr int DEPLOY_TICKS = 90;
constexpr float COPTER_RADIUS = 7.0f;
constexpr float COPTER_SPEED = 200.0f;
constexpr int COPTER_FUSE_TICKS = 120;
constexpr float COPTER_PLAYER_RANGE = 400.0f; // GameManager.MAX_SHOT_DISTANCE_FROM_PLAYER.
constexpr int COPTER_LIFE_TICKS = 5 * 60; // Covers the auto fuse and the full countdown animation.
// lightFlashTimer starts at 0.20 s and shortens each interval by 0.02 s, down to 0.04 s.
constexpr int COPTER_FLASH_TOGGLES[] = { 12, 23, 33, 42, 50, 56, 61, 65 };
constexpr int COPTER_FLASH_FAST_TICKS = 3;
constexpr float SHOT_RADIUS = 5.0990195f;
constexpr float RISE_SPEED = 220.0f * 0.70710678f;
constexpr float HOMING_SPEED = 460.0f;
constexpr int RISE_TICKS = 47; // ceil(120 px / (RISE_SPEED / 60)).
constexpr int HOMING_TICKS = 240;
constexpr int TAIL_SPACING = 2;
constexpr float ARENA_MARGIN = 1200.0f;

bool solid(float x, float y, float radius)
{
	return worldBoxSolid(x - radius, y - radius, x + radius, y + radius);
}

void spawnBombExplosion(float x, float y, bool flip)
{
	vfxSpawnLitEnemyExplosion(x, y, flip);
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	if (enemyNearView(x, y, 30.0f))
		cameraShake(1.2f);
}

void explodeParachute(Shot& s)
{
	spawnBombExplosion(s.x, s.y, true);
	s.active = false;
}

void moveParachute(Shot& s, float dt)
{
	if (++s.motionTicks == DEPLOY_TICKS)
	{
		s.vy *= 0.25f;
		animPlay(s.anim, SB_PARACHUTE);
	}
	// This bomb moves freely and its Damage area triggers after it overlaps.
	s.y += s.vy * dt;
	const float x = s.x + PARACHUTE_X;
	const float y = s.y + PARACHUTE_Y;
	const float r = PARACHUTE_RADIUS;
	if (solid(x, y, r) || laserTouches({ x - r, y - r, x + r, y + r }))
		explodeParachute(s);
	else
		advance(s.anim);
}

void touchParachute(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x + PARACHUTE_X, s.y + PARACHUTE_Y,
	                         PARACHUTE_RADIUS, PARACHUTE_RADIUS }, *player))
	{
		playerDamage(player, 4, s.x);
		explodeParachute(s);
	}
}

void stopHoming(Shot& s)
{
	s.hit = true;
	animPlay(s.anim, SB_SHOT_HIT);
	s.life = 20;
}

void aimHoming(Shot& s)
{
	const float dx = bog.targetX - s.x;
	const float dy = bog.targetY - s.y;
	const float distance = hypotf(dx, dy);
	const float scale = distance > 0.0f ? HOMING_SPEED / distance : 0.0f;
	s.vx = dx * scale;
	s.vy = dy * scale;
	s.life = HOMING_TICKS;
	audioPlaySfx(SFX_FIRE1);
}

void moveHoming(Shot& s, float dt)
{
	if (s.hit)
	{
		advance(s.anim);
		s.active = s.anim.frame < 3;
		return;
	}

	// The Godot shot moves directly in both phases and its Damage area only detects the player.
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	if (++s.motionTicks == RISE_TICKS)
		aimHoming(s);
	advance(s.anim);
}

void touchHoming(Shot& s, Player* player)
{
	if (!s.hit && enemyOverlapsPlayer({ s.x, s.y, SHOT_RADIUS, SHOT_RADIUS }, *player))
	{
		playerDamage(player, 3, bog.x); // Damage scene's normal minimum.
		stopHoming(s);
	}
}

void explodeCopterBomb(Shot& shot)
{
	shot.hit = true;
	shot.vy = 0.0f;
	shot.anim = { SB_COPTER_COUNTDOWN, 3, 0 };
	audioPlaySfx(SFX_SMALL_BOMB);
	spawnBombExplosion(shot.x, shot.y + 18.0f, false);
}

void drawHoming(const Shot& s, const C2D_Image*, float ox, float oy)
{
	constexpr float DT = 1.0f / 60.0f;
	constexpr int TAIL_FLY[] = { SB_TAIL1_FLY, SB_TAIL2_FLY, SB_TAIL3_FLY };
	constexpr int TAIL_HIT[] = { SB_TAIL1_HIT, SB_TAIL2_HIT, SB_TAIL3_HIT };
	for (int i = 2; i >= 0; --i)
	{
		const int delay = (i + 1) * TAIL_SPACING;
		if (s.motionTicks <= delay)
			continue;
		// Piecewise linear history provides the exact 2/4/6 tick offsets without a second pool.
		const int homing = std::min(std::max(s.motionTicks - RISE_TICKS, 0), delay);
		const int rising = delay - homing;
		const float x = s.x - (s.vx * homing + s.targetVx * rising) * DT;
		const float y = s.y - (s.vy * homing - RISE_SPEED * rising) * DT;
		drawSprite({ s.hit ? TAIL_HIT[i] : TAIL_FLY[i], s.anim.frame, s.anim.ticks }, x + ox, y + oy);
	}
	const float angle = s.motionTicks <= RISE_TICKS ? atan2f(-RISE_SPEED, s.targetVx) : atan2f(s.vy, s.vx);
	drawSprite(s.anim, s.x + ox, s.y + oy, false, nullptr, angle);
}

bool fallCopter(Shot& s, float dt)
{
	const float nextY = s.y + s.vy * dt;
	if (!solid(s.x, nextY, COPTER_RADIUS))
	{
		s.y = nextY;
		return false;
	}

	// Recover a bomb dropped partly inside the slope, then settle at first contact.
	float clearY = s.y;
	const float limit = s.y - 2.0f * COPTER_RADIUS;
	while (clearY > limit && solid(s.x, clearY, COPTER_RADIUS))
		clearY -= 1.0f;
	if (clearY > limit)
	{
		float solidY = nextY;
		for (int i = 0; i < 5; ++i)
		{
			const float midY = (clearY + solidY) * 0.5f;
			if (solid(s.x, midY, COPTER_RADIUS))
				solidY = midY;
			else
				clearY = midY;
		}
		s.y = clearY;
	}
	s.vy = 0.0f;
	return true;
}

void moveCopter(Shot& s, float dt)
{
	const bool falling = s.anim.id == SB_COPTER;
	if (falling)
		s.vy += (COPTER_SPEED - s.vy) * 0.8f;
	const bool landed = s.vy > 0.0f && fallCopter(s, dt);
	if (falling && (landed || ++s.motionTicks >= COPTER_FUSE_TICKS))
	{
		animPlay(s.anim, SB_COPTER_COUNTDOWN);
		s.motionTicks = 0;
	}
	else if (!falling && !s.hit)
		++s.motionTicks;
	advance(s.anim);
	if (s.anim.id == SB_COPTER_COUNTDOWN && s.anim.frame == 3 && !s.hit)
		explodeCopterBomb(s);
	if (s.anim.id == SB_COPTER_COUNTDOWN && s.anim.frame >= 4)
		s.active = false;
}

void touchCopter(Shot& s, Player* player)
{
	const float radius = s.hit ? COPTER_RADIUS * 2.0f : COPTER_RADIUS;
	if (enemyOverlapsPlayer({ s.x, s.y, radius, radius }, *player))
		playerDamage(player, 3, bog.x);
}

void drawBomb(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawSprite(s.anim, s.x + ox, s.y + oy);
}

constexpr ShotDef BOSS_SHOTS[] = {
	{ ARENA_MARGIN, moveParachute, touchParachute, drawBomb, explodeParachute },
	{ INFINITY, moveHoming, touchHoming, drawHoming, nullptr },
	{ ARENA_MARGIN, moveCopter, touchCopter, drawBomb, nullptr },
};
static_assert(SHOT_SWAMP_PARACHUTE + sizeof(BOSS_SHOTS) / sizeof(BOSS_SHOTS[0]) == SHOT_KIND_COUNT);

} // namespace

void bindShots()
{
	enemyShotsBindExtra(SHOT_SWAMP_PARACHUTE, BOSS_SHOTS, sizeof(BOSS_SHOTS) / sizeof(BOSS_SHOTS[0]));
}

void clearShots(bool explode)
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		Shot& shot = enemyShotAt(i);
		if (!shot.active || shot.kind < SHOT_SWAMP_PARACHUTE)
			continue;
		if (explode && shot.kind == SHOT_SWAMP_PARACHUTE)
			explodeParachute(shot);
		shot.active = false;
	}
}

void dropParachutes()
{
	for (int i = 0; i < 6; ++i)
	{
		Shot shot = {};
		shot.kind = SHOT_SWAMP_PARACHUTE;
		shot.x = randomFloat(SPAWN_X - 650.0f, SPAWN_X + 250.0f);
		shot.y = SPAWN_Y - 200.0f;
		shot.vy = (float)randomInt(60, 90);
		shot.life = PARACHUTE_LIFE;
		shot.anim.id = SB_BOMB;
		enemyShotSpawn(shot);
	}
}

void dropCopterBomb(float playerX, float playerY)
{
	const float dx = bog.x - playerX;
	const float dy = bog.y - playerY;
	if (dx * dx + dy * dy > COPTER_PLAYER_RANGE * COPTER_PLAYER_RANGE)
		return;

	Shot shot = {};
	shot.kind = SHOT_SWAMP_COPTER_BOMB;
	shot.x = bog.x;
	shot.y = bog.y;
	shot.life = COPTER_LIFE_TICKS;
	shot.anim.id = SB_COPTER;
	enemyShotSpawn(shot);
}

float copterGlowEnergy(const Shot& shot)
{
	if (shot.hit)
		return 0.0f;
	constexpr float IDLE_ENERGY = 0.10f + 0.25f; // GlowLight plus Swamp's ambient level.
	if (shot.anim.id == SB_COPTER || shot.motionTicks < COPTER_FLASH_TOGGLES[0])
		return IDLE_ENERGY;

	int flips = 0;
	for (int tick : COPTER_FLASH_TOGGLES)
	{
		if (shot.motionTicks < tick)
			break;
		++flips;
	}
	constexpr int LAST_SLOW_TOGGLE = COPTER_FLASH_TOGGLES[sizeof(COPTER_FLASH_TOGGLES) / sizeof(int) - 1];
	if (shot.motionTicks >= LAST_SLOW_TOGGLE)
		flips += (shot.motionTicks - LAST_SLOW_TOGGLE) / COPTER_FLASH_FAST_TICKS;
	return flips % 2 ? 0.7f : 0.0f;
}

void traceShots(BusterSweep& sweep)
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (!shot.active || shot.hit)
			continue;
		const bool parachute = shot.kind == SHOT_SWAMP_PARACHUTE;
		if (!parachute && shot.kind != SHOT_SWAMP_COPTER_BOMB)
			continue;
		const float x = shot.x + (parachute ? PARACHUTE_X : 0.0f);
		const float y = shot.y + (parachute ? PARACHUTE_Y : 0.0f);
		const float radius = parachute ? PARACHUTE_RADIUS : COPTER_RADIUS;
		sweep.test(x - radius, y - radius, x + radius, y + radius, BUSTER_SWAMP_BOSS, i + 1, false);
	}
}

void hitShot(int slot)
{
	Shot& shot = enemyShotAt(slot);
	if (shot.kind == SHOT_SWAMP_PARACHUTE)
		explodeParachute(shot);
	else
		explodeCopterBomb(shot);
}

void fireHomingShot()
{
	Shot shot = {};
	shot.kind = SHOT_SWAMP_HOMING;
	shot.x = bog.x + bog.direction * 30.0f;
	shot.y = bog.y - 15.0f;
	shot.vx = shot.targetVx = bog.direction * RISE_SPEED;
	shot.vy = -RISE_SPEED;
	shot.life = RISE_TICKS + 1;
	shot.anim.id = SB_SHOT_FLY;
	if (!enemyShotSpawn(shot))
		return;
	bog.flash = { SB_FLASH, 0, 0 };
	bog.flashX = shot.x;
	bog.flashY = shot.y;
	bog.flashActive = true;
	audioPlaySfx(SFX_SWAMP_SHOT);
	cameraShake(1.0f);
}

} // namespace swamp::boss
