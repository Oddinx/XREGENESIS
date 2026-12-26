#include "boss_desert.h"
#include "boss_desert_internal.h"

#include <math.h>
#include <algorithm>

#include "audio.h"
#include "camera.h"
#include "desert_gimmicks.h"
#include "vfx.h"

namespace desert::boss {
namespace {

constexpr int IDLE_TICKS = 6;   // idleTimer = 0.1 s
constexpr int CRUSH_TICKS = 90; // crushTimer = 1.5 s
constexpr float CLOSE_RANGE_SQ = 100.0f * 100.0f;
constexpr float BABY_RANGE_SQ = 140.0f * 140.0f;
constexpr float BABY_HALF_W = 7.0f;
constexpr float BABY_HALF_H = 13.0f;
constexpr float BABY_CENTER_Y = -16.0f;
constexpr int BABY_CHECK_TICKS = 15;
constexpr int BABY_CONTACT_DAMAGE = 2;

struct BabyPos { float dx, dy; };
constexpr BabyPos BABY_OFFSETS[MAX_BABIES] = {
	{ -265.0f, 40.0f },
	{ -233.0f, 71.0f },
	{ -201.0f, 105.0f },
	{ -107.0f, 104.0f },
	{ -74.0f,  71.0f },
	{ -42.0f,  39.0f },
};

void flipDirection()
{
	subterra.direction = -subterra.direction;
}

void facePlayer(const Player& player)
{
	const float px = (player.x - PLAYER_GODOT_X_OFFSET) + 19.0f;
	if (px > subterra.x && subterra.direction == -1)
		flipDirection();
	else if (px < subterra.x && subterra.direction == 1)
		flipDirection();
}

void triggerShakeAndSound()
{
	if (!subterra.canShake)
		return;
	cameraShake(2.0f);
	audioPlaySfx(SFX_ENEMY_SOUND3);
	subterra.canShake = false;
}

void pickNextAction(const Player& player)
{
	Encounter& b = subterra;
	const bool inBottom = playerInBottomArea(player);
	const bool onLedge = b.pos != BossPos::Center;
	const float dx = b.x - (player.x - PLAYER_GODOT_X_OFFSET);
	const float dy = b.y - player.y;
	const bool inBlastRange = onLedge ? dx * dx + dy * dy < CLOSE_RANGE_SQ : inBottom;
	if (inBlastRange && b.previous == Action::StartBlast)
	{
		// Use the same retreat as the floor attack if X waits within range on a step.
		b.action = b.previous = Action::Move;
		return;
	}
	if (inBlastRange)
	{
		b.action = Action::StartBlast;
		b.previous = b.action;
		audioPlaySfx(SFX_DESERT_CHARGE_UP);
		return;
	}

	if (onLedge && inBottom)
	{
		b.action = Action::Move;
		b.moveToCenter = true;
		b.previous = b.action;
		return;
	}

	if (b.crushTimer > 0)
		return;

	// desert_boss.tscn chooses the six-shot volley on its first random selection.
	if (!b.firstActionDone)
	{
		b.firstActionDone = true;
		if (b.pos != BossPos::Center)
		{
			b.action = b.previous = Action::StartShot;
			return;
		}
	}

	Action pool[] = { Action::Move, Action::Move, Action::StartShotBig, Action::CreateBaby,
	                  Action::StartShot, Action::StartShot };
	Action* end = pool + (b.pos == BossPos::Center ? 4 : 6);
	Action* previous = std::find(pool, end, b.previous);
	if (previous != end)
		*previous = *--end; // Godot removes only one occurrence of the previous action.
	b.action = b.previous = pool[randomInt(0, (int)(end - pool) - 1)];
}

void updateIdle(const Player& player)
{
	Encounter& b = subterra;
	if (b.body.id == DSB_INTRO)
	{
		if (advance(b.body) || b.body.frame >= 11)
			animPlay(b.body, DSB_IDLE);
		return;
	}
	advance(b.body);
	if ((b.x < arenaSpawnX() - 250.0f && b.direction == -1) || (b.x >= arenaSpawnX() && b.direction == 1))
		flipDirection();
	if (b.idleTimer > 0)
	{
		--b.idleTimer;
		if (b.idleTimer == 0)
			pickNextAction(player);
	}
	else
	{
		b.idleTimer = IDLE_TICKS;
	}
}

void updateMove(const Player& player)
{
	Encounter& b = subterra;
	const float px = player.x - PLAYER_GODOT_X_OFFSET;
	if (b.body.id != DSB_BURY)
	{
		if (b.pos == BossPos::Center)
		{
			b.pos = (px < arenaCenterX()) ? BossPos::Left : BossPos::Right;
			animPlay(b.body, DSB_BURY);
			b.hurtOn = false;
			triggerShakeAndSound();
		}
		else if (((px < arenaCenterX() && b.pos == BossPos::Left) || (px > arenaCenterX() && b.pos == BossPos::Right)) && !b.moveToCenter)
		{
			animPlay(b.body, DSB_BURY);
			b.hurtOn = false;
			triggerShakeAndSound();
		}
		else if ((b.pos == BossPos::Right && px < arenaLeftX() + 35.0f) ||
		         (b.pos == BossPos::Left && px > arenaRightX() - 35.0f) || b.moveToCenter)
		{
			b.moveToCenter = true;
			animPlay(b.body, DSB_BURY);
			b.hurtOn = false;
			triggerShakeAndSound();
		}
		else
		{
			b.action = Action::Idle;
			b.canShake = true;
		}
		return;
	}

	const bool done = advance(b.body);
	if (b.body.frame > 2 && b.body.frame < 6)
	{
		if ((b.ticks % 3) == 0)
			sandPuff(b.x, b.y, 2);
	}
	if (done || b.body.frame >= 8)
	{
		b.action = Action::Unbury;
		b.canShake = true;
	}
}

void updateUnbury(const Player& player)
{
	Encounter& b = subterra;
	const float px = player.x - PLAYER_GODOT_X_OFFSET;
	if (b.body.id != DSB_UNBURY)
	{
		if (b.moveToCenter)
		{
			b.x = (px < arenaCenterX()) ? (arenaCenterX() + 40.0f) : (arenaCenterX() - 40.0f);
			b.y = arenaCenterY();
			facePlayer(player);
			b.moveToCenter = false;
			b.pos = BossPos::Center;
			if (!playerInBottomArea(player))
			{
				if (b.arena.onCrush)
					b.arena.onCrush();
				b.crushTimer = CRUSH_TICKS;
			}
		}
		else
		{
			if (b.pos == BossPos::Right)
			{
				b.pos = BossPos::Left;
				b.x = arenaLeftX();
				b.y = arenaSpawnY();
			}
			else
			{
				b.pos = BossPos::Right;
				b.x = arenaRightX();
				b.y = arenaSpawnY();
			}
			flipDirection();
		}
		animPlay(b.body, DSB_UNBURY);
		triggerShakeAndSound();
		sandPuff(b.x, b.y, 4);
		return;
	}

	const bool done = advance(b.body);
	if (b.body.frame < 3 && (b.ticks % 3) == 0)
		sandPuff(b.x, b.y, 2);
	if (done || b.body.frame >= 6)
	{
		b.hurtOn = true;
		b.action = Action::Idle;
		b.idleTimer = IDLE_TICKS;
		b.canShake = true;
	}
}

void updateTailShot()
{
	Encounter& b = subterra;
	animPlay(b.body, DSB_TAIL_ATTACK);
	advance(b.body);
	if (b.shotCount >= 6)
	{
		b.action = Action::Idle;
		b.idleTimer = IDLE_TICKS;
		b.shotCount = 0;
		b.canShoot = true;
		animPlay(b.body, DSB_IDLE);
		return;
	}
	if (b.body.frame == 3 && b.canShoot)
	{
		fireTailShot(b.shotCount, b.direction);
		++b.shotCount;
		b.canShoot = false;
	}
	else if (b.body.frame == 5)
	{
		b.canShoot = true;
	}
}

void updateBigShot(const Player& player)
{
	Encounter& b = subterra;
	facePlayer(player);
	animPlay(b.body, DSB_TAIL_ATTACK_BIG);
	advance(b.body);
	if (b.shotCount >= 2)
	{
		b.action = Action::Idle;
		b.idleTimer = IDLE_TICKS;
		b.shotCount = 0;
		b.canShoot = true;
		animPlay(b.body, DSB_IDLE);
		return;
	}
	if (b.body.frame == 2 && b.canShoot)
	{
		fireBigShot(player, b.direction);
		++b.shotCount;
		b.canShoot = false;
	}
	else if (b.body.frame == 5)
	{
		b.canShoot = true;
	}
}

void updateBlast(const Player& player)
{
	Encounter& b = subterra;
	facePlayer(player);
	animPlay(b.body, DSB_BLAST_ATTACK);
	const bool done = advance(b.body);
	if (b.body.frame == 3 && b.canShoot)
	{
		b.canShoot = false;
		b.blastOn = true;
		audioPlaySfx(SFX_DESERT_BOSS_BLAST);
		cameraShake(4.0f);
		startBlast(b.x, b.y, b.direction);
	}
	else if (b.body.frame >= 5 || done)
	{
		b.blastOn = false;
		b.canShoot = true;
		b.action = Action::Idle;
		b.idleTimer = IDLE_TICKS;
		animPlay(b.body, DSB_IDLE);
	}
}

void killBaby(int i, bool withDebris)
{
	Baby& baby = subterra.babies[i];
	if (!baby.active)
		return;
	vfxSpawnExplosion(baby.x, baby.y - 16.0f);
	if (withDebris)
	{
		vfxSpawnDebris(DSB_BABY_PART1_RECT, baby.x, baby.y - 16.0f, -1, DEBRIS_DESERT_BOSS);
		vfxSpawnDebris(DSB_BABY_PART2_RECT, baby.x, baby.y - 16.0f, 1, DEBRIS_DESERT_BOSS);
		vfxSpawnDebris(DSB_BABY_PART3_RECT, baby.x, baby.y - 16.0f, -1, DEBRIS_DESERT_BOSS);
		vfxSpawnDebris(DSB_BABY_PART4_RECT, baby.x, baby.y - 16.0f, 1, DEBRIS_DESERT_BOSS);
	}
	baby.active = false;
	if (subterra.babyCount > 0)
		--subterra.babyCount;
}

} // namespace

void resetBabies()
{
	subterra.babyCount = 0;
	for (Baby& baby : subterra.babies)
		baby = {};
}

void spawnBaby(const Player& player)
{
	if (subterra.babyCount >= 2)
		return;
	int idx = -1;
	if (!subterra.babies[0].active && subterra.x < arenaCenterX())
		idx = 0;
	else if (!subterra.babies[5].active && subterra.x > arenaCenterX())
		idx = 5;
	else if (!subterra.babies[0].active)
		idx = 0;
	else if (!subterra.babies[5].active)
		idx = 5;
	else
	{
		for (int attempt = 0; attempt < 16; ++attempt)
		{
			const int cand = randomInt(0, MAX_BABIES - 1);
			if (!subterra.babies[cand].active)
			{
				idx = cand;
				break;
			}
		}
	}
	if (idx < 0)
		return;

	Baby& baby = subterra.babies[idx];
	baby = {};
	baby.active = true;
	baby.emerging = true;
	baby.hp = BABY_MAX_HP;
	baby.x = arenaSpawnX() + BABY_OFFSETS[idx].dx;
	baby.y = arenaSpawnY() + BABY_OFFSETS[idx].dy;
	baby.direction = ((player.x - PLAYER_GODOT_X_OFFSET) + 13.0f < baby.x) ? -1 : 1;
	baby.anim = { DSB_BABY_UNBURY, 0, 0 };
	++subterra.babyCount;
}

void updateBabies(const Player& player)
{
	const float px = (player.x - PLAYER_GODOT_X_OFFSET) + 15.0f;
	const float py = player.y;
	for (int i = 0; i < MAX_BABIES; ++i)
	{
		Baby& baby = subterra.babies[i];
		if (!baby.active)
			continue;
		if (baby.invuln > 0)
			--baby.invuln;
		if (baby.emerging)
		{
			if (advance(baby.anim) || baby.anim.frame >= 29)
			{
				baby.emerging = false;
				animPlay(baby.anim, DSB_BABY_IDLE);
			}
			else if ((subterra.ticks % 6) == 0)
			{
				sandPuff(baby.x, baby.y - 6.0f, 1);
			}
			continue;
		}
		if (++baby.checkTimer >= BABY_CHECK_TICKS)
		{
			baby.checkTimer = 0;
			const float dx = baby.x - px;
			const float dy = baby.y - py;
			baby.attack = (dx * dx + dy * dy) < BABY_RANGE_SQ;
		}
		animPlay(baby.anim, baby.attack ? DSB_BABY_ATTACK : DSB_BABY_IDLE);
		advance(baby.anim);
	}
}

void clearBabies(bool explode)
{
	for (int i = 0; i < MAX_BABIES; ++i)
	{
		if (explode)
			killBaby(i, true);
		else
			subterra.babies[i].active = false;
	}
	subterra.babyCount = 0;
}

void babiesDamagePlayer(Player& player)
{
	for (const Baby& baby : subterra.babies)
	{
		if (!baby.active || baby.emerging)
			continue;
		if (enemyOverlapsPlayer({ baby.x, baby.y + BABY_CENTER_Y, BABY_HALF_W, BABY_HALF_H }, player))
			playerDamage(&player, BABY_CONTACT_DAMAGE, baby.x);
	}
}

void traceBabies(BusterSweep& sweep)
{
	for (int i = 0; i < MAX_BABIES; ++i)
	{
		const Baby& baby = subterra.babies[i];
		if (!baby.active || baby.emerging)
			continue;
		const float cy = baby.y + BABY_CENTER_Y;
		sweep.test(baby.x - BABY_HALF_W, cy - BABY_HALF_H, baby.x + BABY_HALF_W, cy + BABY_HALF_H,
		           BUSTER_DESERT_BOSS, INDEX_BABY_BASE + i, baby.invuln > 0);
	}
}

int babyHp(int index)
{
	if (index < 0 || index >= MAX_BABIES || !subterra.babies[index].active)
		return 0;
	return subterra.babies[index].hp;
}

void hitBaby(int index, int damage)
{
	if (index < 0 || index >= MAX_BABIES || !subterra.babies[index].active)
		return;
	Baby& baby = subterra.babies[index];
	audioPlaySfx(SFX_ENEMY_HIT);
	baby.hp -= damage;
	if (baby.hp <= 0)
		killBaby(index, true);
	else
		baby.invuln = 6;
}

void fight(const Player& player, float dt)
{
	Encounter& b = subterra;
	if (b.invuln > 0)
		--b.invuln;
	if (b.crushTimer > 0)
		--b.crushTimer;
	if (b.flashActive && advance(b.flash))
		b.flashActive = false;
	updateBlastVisuals(dt);

	updateBabies(player);

	switch (b.action)
	{
		case Action::Idle:         updateIdle(player); break;
		case Action::Move:         updateMove(player); break;
		case Action::Unbury:       updateUnbury(player); break;
		case Action::StartShot:    updateTailShot(); break;
		case Action::StartShotBig: updateBigShot(player); break;
		case Action::StartBlast:   updateBlast(player); break;
		case Action::CreateBaby:
			spawnBaby(player);
			b.action = Action::Idle;
			b.idleTimer = IDLE_TICKS;
			break;
	}
}

} // namespace desert::boss
