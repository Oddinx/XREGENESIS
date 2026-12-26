#include "boss_sigma2_internal.h"

#include <cmath>

#include "audio.h"
#include "camera.h"
#include "enemy_common.h"
#include "pickups.h"
#include "stage.h"
#include "vfx.h"

namespace sigma2::boss {
namespace {

constexpr float KILLER_SPEED = 240.0f;    // killer_shot.gd: SET_SPEED * 3 = 80 * 3
constexpr int KILLER_LIFE = 150;          // killer_shot.tscn Timer: 2.5 s
constexpr int KILLER_DAMAGE = 2;          // killer_shot.gd: enemy_collision_damage = 2
constexpr int BABY_CONTACT_DAMAGE = 4;    // EnemyBase normal difficulty
constexpr int LASER_DAMAGE = 4;           // Damage normal difficulty
constexpr float BABY_HURT_OFF_X = -1.0f;  // Damage (-4,-2) + CollisionShape (3,2)
constexpr float BABY_HURT_RADIUS = 7.0f;  // CircleShape2D radius 7

WeaponId weaknessForBaby(int slot)
{
	switch (S2B_BABY_TYPES[slot])
	{
		case 0: return WEAPON_AIR;
		case 1: return WEAPON_FIRE;
		case 2: return WEAPON_TRAIN;
		case 3: return WEAPON_WATER;
		case 4: return WEAPON_SNOW;
		case 5: return WEAPON_DESERT;
		case 6: return WEAPON_SPACE;
		case 7: return WEAPON_SWAMP;
		default: return WEAPON_BUSTER;
	}
}

bool isChargedSpecial(const PlayerShot& shot)
{
	switch (shot.kind)
	{
		case SHOT_FIRE_CHARGED:
		case SHOT_SWAMP_SHIELD:
		case SHOT_SNOW_CHARGED:
		case SHOT_DESERT_CHARGED:
		case SHOT_TRAIN_CHARGED:
		case SHOT_AIR_CHARGED:
		case SHOT_WATER_CHARGED:
		case SHOT_SPACE_SHIELD:
			return true;
		default:
			return shot.pierces;
	}
}

void killBaby(Baby& b, bool dropPickup)
{
	if (!b.alive)
		return;
	const float wx = S2B_SPAWN_X + b.x;
	const float wy = S2B_SPAWN_Y + b.y;
	vfxSpawnExplosion(wx, wy);
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	struct Part { int rect, offsetX, offsetY, direction; };
	constexpr Part parts[6] = {
		{ S2B_BABY_PART1_RECT, 0, 0, -1 },
		{ S2B_BABY_PART1_RECT, 0, 0, 1 },
		{ S2B_BABY_PART1_RECT, 0, 0, -1 },
		{ S2B_BABY_PART2_RECT, 0, 0, 1 },
		{ S2B_BABY_PART3_RECT, 0, 0, -1 },
		{ S2B_BABY_PART4_RECT, 0, 0, 1 },
	};
	enemySpawnDebrisParts(wx, wy, parts, DEBRIS_SIGMA2_BOSS);
	if (dropPickup)
		pickupsTryDrop(wx, wy, false);
	b.alive = false;
	b.visible = false;
	b.deathDelay = 0;
}

} // namespace

void spawnPhaseFx(float worldX, float worldY)
{
	for (PhaseFx& fx : g_boss.phaseFx)
	{
		if (fx.active)
			continue;
		fx = {};
		fx.active = true;
		fx.x = worldX;
		fx.y = worldY;
		fx.anim = { S2B_PHASE_FX, 0, 0 };
		return;
	}
}

void spawnKillerShot(const Player& player)
{
	const float sx = S2B_SPAWN_X + g_boss.bodyX + (g_boss.bodyFlip ? 9.0f : -9.0f);
	const float sy = S2B_SPAWN_Y + g_boss.bodyY + 5.0f;
	const float tx = (player.x - PLAYER_GODOT_X_OFFSET) + 15.0f;
	const float ty = player.y - 8.0f;

	for (KillerShot& s : g_boss.shots)
	{
		if (s.active)
			continue;
		s = {};
		s.active = true;
		s.x = sx;
		s.y = sy;
		s.life = KILLER_LIFE;
		const float dx = tx - sx;
		const float dy = ty - sy;
		const float len = std::sqrt(dx * dx + dy * dy);
		if (len > 0.001f)
		{
			s.targetVx = dx / len * KILLER_SPEED;
			s.targetVy = dy / len * KILLER_SPEED;
		}
		else
		{
			s.targetVx = -KILLER_SPEED;
			s.targetVy = 0.0f;
		}
		s.anim = { S2B_KILLER_SHOT, 0, 0 };
		// sigma_boss_2.gd: particleTimer (0.06 s = 4 ticks) turns on ShotLight + muzzle sparks.
		g_boss.shotLightTimer = 4;
		const float mx = S2B_SPAWN_X + g_boss.bodyX + (g_boss.bodyFlip ? 7.0f : -7.0f);
		const float my = S2B_SPAWN_Y + g_boss.bodyY + 7.38f;
		for (int i = 0; i < 3; ++i)
		{
			const float ang = static_cast<float>(randomBelow(360)) * 0.0174533f;
			const float spd = 30.0f + static_cast<float>(randomBelow(45));
			vfxSpawnParticle(mx, my, std::cos(ang) * spd, std::sin(ang) * spd, 0.0f, 0.16f,
			                 C2D_Color32(255, 255, 255, 250), C2D_Color32(243, 0, 84, 160));
		}
		audioPlaySfx(SFX_ENEMY_SOUND2);
		cameraShake(0.7f);
		return;
	}
}

void clearShots()
{
	for (KillerShot& s : g_boss.shots)
		s.active = false;
}

void scheduleBabiesDeath()
{
	for (Baby& b : g_boss.babies)
	{
		if (!b.alive)
			continue;
		b.deathDelay = 1 + static_cast<int>(randomBelow(21)); // 0..0.35 s
	}
}

void updateDyingBabies()
{
	for (Baby& b : g_boss.babies)
	{
		if (!b.alive || b.deathDelay <= 0)
			continue;
		if (--b.deathDelay == 0)
			killBaby(b, false);
	}
}

void updateShotsAndFx(const Player&, float dt)
{
	for (KillerShot& s : g_boss.shots)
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
			s.hit = true;
			s.vx = s.vy = 0.0f;
			animPlay(s.anim, S2B_KILLER_SHOT_HIT);
			continue;
		}
		s.vx += (s.targetVx - s.vx) * 0.8f;
		s.vy += (s.targetVy - s.vy) * 0.8f;
		s.x += s.vx * dt;
		s.y += s.vy * dt;
		if (worldBoxSolid(s.x - 4.0f, s.y - 4.0f, s.x + 4.0f, s.y + 4.0f))
		{
			s.hit = true;
			s.vx = s.vy = 0.0f;
			animPlay(s.anim, S2B_KILLER_SHOT_HIT);
			continue;
		}
		// killer_shot.tscn GPUParticles2D: red-to-white spark trail while flying.
		if ((s.life & 1) == 0)
		{
			const float rx = static_cast<float>(static_cast<int>(randomBelow(11)) - 5);
			const float ry = static_cast<float>(static_cast<int>(randomBelow(11)) - 5);
			vfxSpawnParticle(s.x + rx, s.y + ry, rx * 12.0f, ry * 12.0f, 0.0f, 0.18f,
			                 C2D_Color32(255, 255, 255, 235), C2D_Color32(222, 0, 11, 140));
		}
		advanceClip(s.anim);
	}

	// sigma_boss2_baby.tscn GPUParticles2D + sigma_boss2_laser_particles.gd endpoint sparks.
	if (g_boss.phase == Phase::Fight || g_boss.phase == Phase::BarFill)
	{
		if ((g_boss.ticks % 4) == 0)
		{
			const int pick = static_cast<int>((g_boss.ticks / 4) % S2B_BABY_COUNT);
			const Baby& b = g_boss.babies[pick];
			if (b.alive && b.visible)
			{
				const float rx = static_cast<float>(static_cast<int>(randomBelow(9)) - 4);
				const float ry = static_cast<float>(static_cast<int>(randomBelow(9)) - 4);
				vfxSpawnParticle(S2B_SPAWN_X + b.x + rx, S2B_SPAWN_Y + b.y + ry,
				                 0.0f, 0.0f, 0.0f, 0.16f,
				                 C2D_Color32(249, 234, 115, 210), C2D_Color32(224, 33, 42, 140));
			}
		}
		if (g_boss.vertLasersActive && (g_boss.ticks & 1) == 0)
		{
			for (int i = 0; i < 5; ++i)
			{
				const Baby& b = g_boss.babies[i];
				if (!b.alive || !b.visible)
					continue;
				const float bx = S2B_SPAWN_X + b.x;
				const float by = S2B_SPAWN_Y + b.y;
				const float ang = static_cast<float>(randomBelow(360)) * 0.0174533f;
				const float spd = 38.0f + static_cast<float>(randomBelow(46));
				const float ey = (g_boss.ticks & 2) ? (by + 9.0f) : (by + 196.0f);
				vfxSpawnParticle(bx, ey, std::cos(ang) * spd, std::sin(ang) * spd, 2.0f, 0.30f,
				                 C2D_Color32(255, 255, 255, 240), C2D_Color32(230, 43, 58, 120));
			}
		}
		if (g_boss.horizLaserState == HorizLaserState::Active && (g_boss.ticks & 1) == 0)
		{
			for (int i = 5; i < 8; ++i)
			{
				const Baby& b = g_boss.babies[i];
				if (!b.alive || !b.visible)
					continue;
				const float bx = S2B_SPAWN_X + b.x;
				const float by = S2B_SPAWN_Y + b.y + 1.0f;
				const float ang = static_cast<float>(randomBelow(360)) * 0.0174533f;
				const float spd = 38.0f + static_cast<float>(randomBelow(46));
				const float ex = (g_boss.ticks & 2) ? (bx + 9.0f) : (bx + 424.0f);
				vfxSpawnParticle(ex, by, std::cos(ang) * spd, std::sin(ang) * spd, 2.0f, 0.30f,
				                 C2D_Color32(255, 255, 255, 240), C2D_Color32(230, 43, 58, 120));
			}
		}
	}

	for (PhaseFx& fx : g_boss.phaseFx)
	{
		if (!fx.active)
			continue;
		if (advanceClip(fx.anim))
			fx.active = false;
	}
}

void damagePlayerFromShotsAndBabies(Player& player)
{
	for (KillerShot& s : g_boss.shots)
	{
		if (!s.active || s.hit)
			continue;
		if (collision::playerBodyOverlaps(player, { s.x - 4.0f, s.y - 4.0f, s.x + 4.0f, s.y + 4.0f }))
		{
			playerDamage(&player, KILLER_DAMAGE, s.x);
			s.hit = true;
			s.vx = s.vy = 0.0f;
			animPlay(s.anim, S2B_KILLER_SHOT_HIT);
		}
	}

	for (int i = 0; i < S2B_BABY_COUNT; ++i)
	{
		const Baby& b = g_boss.babies[i];
		if (!b.alive || !b.visible)
			continue;
		const float bx = S2B_SPAWN_X + b.x;
		const float by = S2B_SPAWN_Y + b.y;
		if (collision::playerBodyOverlaps(player, { bx + BABY_HURT_OFF_X - BABY_HURT_RADIUS,
		                                            by - BABY_HURT_RADIUS,
		                                            bx + BABY_HURT_OFF_X + BABY_HURT_RADIUS,
		                                            by + BABY_HURT_RADIUS }))
		{
			playerDamage(&player, BABY_CONTACT_DAMAGE, bx);
		}

		// Vertical lasers on babies 0..4: sprite at (0, 102), Damage shape (4, 187) at (0, 0.5).
		if (i < 5 && g_boss.vertLasersActive)
		{
			if (collision::playerBodyOverlaps(player, { bx - 2.0f, by + 9.0f, bx + 2.0f, by + 196.0f }))
				playerDamage(&player, LASER_DAMAGE, bx);
		}

		// Horizontal lasers on babies 5..7: sprite at (216, 0), Damage shape (415, 4) at (0.5, 1).
		if (i >= 5 && g_boss.horizLaserState == HorizLaserState::Active)
		{
			if (collision::playerBodyOverlaps(player, { bx + 9.0f, by - 1.0f, bx + 424.0f, by + 3.0f }))
				playerDamage(&player, LASER_DAMAGE, bx);
		}
	}
}

void traceBabies(BusterSweep& sweep)
{
	for (int i = 0; i < S2B_BABY_COUNT; ++i)
	{
		const Baby& b = g_boss.babies[i];
		if (!b.alive || !b.visible)
			continue;
		const float bx = S2B_SPAWN_X + b.x + BABY_HURT_OFF_X;
		const float by = S2B_SPAWN_Y + b.y;
		sweep.test(bx - BABY_HURT_RADIUS, by - BABY_HURT_RADIUS,
		           bx + BABY_HURT_RADIUS, by + BABY_HURT_RADIUS,
		           BUSTER_SIGMA2_BOSS, INDEX_BABY_BASE + i, b.invuln > 0);
	}
}

int babyHp(int slot)
{
	if (slot < 0 || slot >= S2B_BABY_COUNT || !g_boss.babies[slot].alive)
		return 0;
	return g_boss.babies[slot].hp;
}

int babyShotDamage(int slot, const PlayerShot& shot)
{
	if (slot < 0 || slot >= S2B_BABY_COUNT)
		return shot.damage;
	if (shot.kind == SHOT_HADOUKEN)
		return 99;
	if (shot.weapon == WEAPON_BUSTER)
	{
		switch (shot.kind)
		{
			case SHOT_LEMON: return 1;
			case SHOT_CHARGE1: return 2;
			case SHOT_CHARGE2:
			case SHOT_CHARGE_BEAM: return 3;
			default: return shot.damage;
		}
	}
	const bool weak = shot.weapon == weaknessForBaby(slot);
	if (isChargedSpecial(shot))
		return weak ? 14 : 3;
	if (weak && shot.weapon == WEAPON_FIRE)
		return 12; // sigma_boss_2_baby.gd line 104: StandardFire weakness -> 12
	return weak ? 8 : 1;
}

void hitBaby(int slot, int damage)
{
	if (slot < 0 || slot >= S2B_BABY_COUNT)
		return;
	Baby& b = g_boss.babies[slot];
	if (!b.alive || !b.visible || b.invuln > 0)
		return;
	b.hp -= damage;
	if (b.hp <= 0)
	{
		killBaby(b, true);
	}
	else
	{
		b.invuln = BABY_INVULN_TICKS;
		audioPlaySfx(SFX_ENEMY_HIT);
	}
}

} // namespace sigma2::boss
