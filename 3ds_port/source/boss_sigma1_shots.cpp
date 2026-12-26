#include "boss_sigma1_internal.h"

#include <cmath>

#include "audio.h"
#include "camera.h"
#include "enemy_common.h"
#include "pickups.h"
#include "stage.h"
#include "vfx.h"

namespace sigma1::boss {
namespace {

constexpr float KILLER_SPEED = 240.0f;
constexpr int KILLER_LIFE = 150;
constexpr int KILLER_DAMAGE = 2;

constexpr float AIMED_SPEED = 370.0f;
constexpr int AIMED_LIFE = 180;
constexpr int AIMED_DAMAGE = 8;

constexpr float BABY_SPEED = 50.0f;
constexpr float BABY_GRAVITY = 230.0f;
constexpr int BABY_MAX_HP = 8;
constexpr int BABY_CONTACT_DAMAGE = 4;
constexpr float BABY_RADIUS = 18.0f;    // sigma_boss1_baby.tscn CircleShape2D radius 18.0278
constexpr float BABY_HURT_HALF = 14.0f; // sigma_boss1_baby.tscn Damage CapsuleShape2D (r=14, h=28)

constexpr float BABY_SPAWN_OFF_X[4] = { 72.0f, 120.0f, 168.0f, 216.0f };

void spawnShot(BossShotKind kind, float x, float y, float tx, float ty, float speed, int life, int damage)
{
	for (BossShot& s : g_boss.shots)
	{
		if (s.active)
			continue;
		s = {};
		s.active = true;
		s.kind = kind;
		s.x = x;
		s.y = y;
		s.life = life;
		s.damage = damage;
		const float dx = tx - x;
		const float dy = ty - y;
		const float len = std::sqrt(dx * dx + dy * dy);
		if (len > 0.001f)
		{
			s.vx = dx / len * speed;
			s.vy = dy / len * speed;
		}
		else
		{
			s.vx = -speed;
			s.vy = 0.0f;
		}
		s.anim = { kind == BossShotKind::Killer ? S1B_KILLER_SHOT : S1B_AIMED_SHOT, 0, 0 };
		return;
	}
}

void killBaby(Baby& b, bool withDebris)
{
	if (!b.active)
		return;
	vfxSpawnExplosion(b.x, b.y);
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	if (withDebris)
	{
		struct Part { int rect, offsetX, offsetY, direction; };
		constexpr Part parts[5] = {
			{ S1B_BABY_PART1_RECT, 0, 0, -1 },
			{ S1B_BABY_PART2_RECT, 0, 0, 1 },
			{ S1B_BABY_PART3_RECT, 0, 0, -1 },
			{ S1B_BABY_PART4_RECT, 0, 0, 1 },
			{ S1B_BABY_PART5_RECT, 0, 0, -1 },
		};
		enemySpawnDebrisParts(b.x, b.y, parts, DEBRIS_SIGMA1_BOSS);
		pickupsTryDrop(b.x, b.y, false);
	}
	b.active = false;
}

bool babyBottomSolidAt(float x, float y)
{
	for (int i = 0; i < 6; ++i)
	{
		const collision::Rect& r = g_boss.solids[i];
		if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom)
			return true;
	}
	return worldSolidPixel(int(std::floor(x)), int(std::floor(y)));
}

bool babyTopSolidAt(float x, float y)
{
	for (int i = 6; i < PISTON_COUNT; ++i)
	{
		const collision::Rect& r = g_boss.solids[i];
		if (x >= r.left && x <= r.right && y >= r.top && y <= r.bottom)
			return true;
	}
	return false;
}

bool babySolidAt(float x, float y)
{
	return babyBottomSolidAt(x, y) || babyTopSolidAt(x, y);
}

} // namespace

void spawnKillerShot(const Player& player)
{
	const float sx = S1B_SPAWN_X + g_boss.eyeX + 5.0f;
	const float sy = S1B_SPAWN_Y + g_boss.eyeY - 10.0f;
	const float tx = (player.x - PLAYER_GODOT_X_OFFSET) + 15.0f;
	const float ty = player.y - 8.0f;
	spawnShot(BossShotKind::Killer, sx, sy, tx, ty, KILLER_SPEED, KILLER_LIFE, KILLER_DAMAGE);
	audioPlaySfx(SFX_ENEMY_SOUND2);
	cameraShake(0.7f);
}

void spawnAimedShots(const Player& player)
{
	const float px = S1B_SPAWN_X + S1B_PISTON_X[5];
	const float py = S1B_SPAWN_Y + g_boss.pistonY[5];
	const float tx = (player.x - PLAYER_GODOT_X_OFFSET) + 15.0f;
	const float ty = player.y;
	spawnShot(BossShotKind::Aimed, px - 16.0f, py - 76.0f, tx, ty, AIMED_SPEED, AIMED_LIFE, AIMED_DAMAGE);
	spawnShot(BossShotKind::Aimed, px + 15.0f, py - 76.0f, tx, ty, AIMED_SPEED, AIMED_LIFE, AIMED_DAMAGE);
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
	cameraShake(1.0f);
}

void spawnBaby(int slot)
{
	if (slot < 0 || slot >= 4)
		slot = 0;
	for (Baby& b : g_boss.babies)
	{
		if (b.active)
			continue;
		b = {};
		b.active = true;
		b.hp = BABY_MAX_HP;
		b.x = S1B_SPAWN_X + BABY_SPAWN_OFF_X[slot];
		b.y = S1B_SPAWN_Y - 240.0f;
		b.anim = { S1B_BABY_PHASE, 0, 0 };
		return;
	}
}

void clearShotsAndBabies(bool explodeBabies)
{
	for (BossShot& s : g_boss.shots)
		s.active = false;
	for (Baby& b : g_boss.babies)
	{
		if (explodeBabies)
			killBaby(b, true);
		else
			b.active = false;
	}
}

void updateShotsAndBabies(const Player&, float dt)
{
	for (BossShot& s : g_boss.shots)
	{
		if (!s.active)
			continue;
		if (s.hit)
		{
			if (advanceClip(s.anim))
				s.active = false;
			continue;
		}
		if (--s.life <= 0)
		{
			s.active = false;
			continue;
		}
		s.x += s.vx * dt;
		s.y += s.vy * dt;
		if (babySolidAt(s.x, s.y))
		{
			if (s.kind == BossShotKind::Killer)
			{
				s.hit = true;
				s.vx = s.vy = 0.0f;
				animPlay(s.anim, S1B_KILLER_SHOT_HIT);
			}
			else if (s.life < AIMED_LIFE - 4)
			{
				s.active = false;
			}
			continue;
		}
		advanceClip(s.anim);
	}

	for (Baby& b : g_boss.babies)
	{
		if (!b.active)
			continue;
		if (b.invuln > 0)
			--b.invuln;

		if (b.anim.id == S1B_BABY_PHASE)
		{
			advanceClip(b.anim);
			if (b.anim.frame >= 31)
			{
				animPlay(b.anim, S1B_BABY_MOVING);
				if (!babySolidAt(b.x, b.y + BABY_RADIUS + 2.0f))
				{
					b.falling = true;
					b.vx = 0.0f;
				}
			}
			continue;
		}

		// Snap onto top of bottom pistons or stage floor (e.g. spike ledge right of PistonBottom6).
		bool onFloor = false;
		const float feet = b.y + BABY_RADIUS;
		for (int i = 0; i < 6; ++i)
		{
			const collision::Rect& r = g_boss.solids[i];
			if (b.x + BABY_HURT_HALF > r.left && b.x - BABY_HURT_HALF < r.right &&
			    feet >= r.top - 3.0f && feet <= r.top + 12.0f)
			{
				b.y = r.top - BABY_RADIUS;
				b.vy = 0.0f;
				onFloor = true;
				break;
			}
		}
		if (!onFloor)
		{
			const int floorY = worldColumnFloor(int(std::floor(b.x)), int(std::floor(feet - 4.0f)));
			if (floorY != STAGE_NO_ROW && feet >= floorY - 2.0f && feet <= floorY + 12.0f)
			{
				b.y = float(floorY) - BABY_RADIUS;
				b.vy = 0.0f;
				onFloor = true;
			}
		}

		if (b.anim.id == S1B_BABY_MOVING)
		{
			if (onFloor)
			{
				if (b.falling)
				{
					animPlay(b.anim, S1B_BABY_LAND);
					b.falling = false;
					b.vx = 0.0f;
				}
				else
				{
					b.vx = BABY_SPEED;
					advanceClip(b.anim);
				}
			}
			else
			{
				b.falling = true;
				b.vx = 0.0f;
			}
		}
		else if (b.anim.id == S1B_BABY_LAND)
		{
			advanceClip(b.anim);
			if (b.anim.frame >= 3)
				animPlay(b.anim, S1B_BABY_MOVING);
		}

		if (b.falling)
			b.vy = BABY_GRAVITY;

		if (b.vx > 0.0f && babySolidAt(b.x + BABY_RADIUS, b.y))
			b.vx = 0.0f;
		b.x += b.vx * dt;
		b.y += b.vy * dt;

		// Depenetrate downward if a top piston descends onto a baby; crush when the gap
		// between top and bottom pistons closes to <= 26 px (RayCastUp -13 + RayCastDown +13).
		bool crushed = false;
		for (int i = 6; i < PISTON_COUNT; ++i)
		{
			const collision::Rect& r = g_boss.solids[i];
			if (b.x + BABY_HURT_HALF > r.left && b.x - BABY_HURT_HALF < r.right &&
			    b.y - BABY_RADIUS < r.bottom && b.y + BABY_RADIUS > r.top)
			{
				if (babyBottomSolidAt(b.x, r.bottom + 26.0f))
				{
					killBaby(b, true);
					crushed = true;
					break;
				}
				b.y = r.bottom + BABY_RADIUS;
			}
		}
		if (crushed)
			continue;
		if (b.x > S1B_SPAWN_X + 410.0f || b.y > S1B_SPAWN_Y + 80.0f)
			b.active = false;
	}
}

void damagePlayerFromShotsAndBabies(Player& player)
{
	for (BossShot& s : g_boss.shots)
	{
		if (!s.active || s.hit)
			continue;
		const float r = s.kind == BossShotKind::Killer ? 4.0f : 5.0f;
		if (collision::playerBodyOverlaps(player, { s.x - r, s.y - r, s.x + r, s.y + r }))
		{
			playerDamage(&player, s.damage, s.x);
			if (s.kind == BossShotKind::Killer)
			{
				s.hit = true;
				s.vx = s.vy = 0.0f;
				animPlay(s.anim, S1B_KILLER_SHOT_HIT);
			}
			else
			{
				s.active = false;
			}
		}
	}

	for (const Baby& b : g_boss.babies)
	{
		if (!b.active || b.anim.id == S1B_BABY_PHASE)
			continue;
		if (collision::playerBodyOverlaps(player, { b.x - BABY_HURT_HALF, b.y - BABY_HURT_HALF,
		                                            b.x + BABY_HURT_HALF, b.y + BABY_HURT_HALF }))
			playerDamage(&player, BABY_CONTACT_DAMAGE, b.x);
	}
}

void traceBabies(BusterSweep& sweep)
{
	for (int i = 0; i < MAX_BABIES; ++i)
	{
		const Baby& b = g_boss.babies[i];
		if (!b.active || b.anim.id == S1B_BABY_PHASE)
			continue;
		sweep.test(b.x - BABY_HURT_HALF, b.y - BABY_HURT_HALF,
		           b.x + BABY_HURT_HALF, b.y + BABY_HURT_HALF,
		           BUSTER_SIGMA1_BOSS, INDEX_BABY_BASE + i, b.invuln > 0);
	}
}

int babyHp(int slot)
{
	if (slot < 0 || slot >= MAX_BABIES || !g_boss.babies[slot].active)
		return 0;
	return g_boss.babies[slot].hp;
}

int babyShotDamage(const PlayerShot& shot)
{
	if (shot.weapon == WEAPON_AIR)
		return (shot.kind == SHOT_AIR_CHARGED || shot.pierces) ? 8 : 6;
	return shot.damage;
}

void hitBaby(int slot, int damage)
{
	if (slot < 0 || slot >= MAX_BABIES)
		return;
	Baby& b = g_boss.babies[slot];
	if (!b.active || b.anim.id == S1B_BABY_PHASE || b.invuln > 0)
		return;
	b.hp -= damage;
	if (b.hp <= 0)
		killBaby(b, true);
	else
	{
		b.invuln = 4;
		audioPlaySfx(SFX_ENEMY_HIT);
	}
}

} // namespace sigma1::boss
