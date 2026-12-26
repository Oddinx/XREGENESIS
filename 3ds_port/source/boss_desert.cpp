#include "boss_desert.h"
#include "boss_desert_internal.h"

#include <math.h>

#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "desert_gimmicks.h"
#include "dialog.h"
#include "game_state.h"
#include "vfx.h"

namespace desert::boss {

Encounter subterra;

namespace {

constexpr int FINAL_CHECKPOINT = 4;
constexpr float RUN_IN_X = 7665.0f;
constexpr float WARNING_X = 7860.0f;
constexpr float EXIT_X = 7860.0f;

// Damage/CollisionShape2D: position (0, -18), scale (0.71, 0.71), radius 25.35 -> ~18 px circle.
constexpr float HURT_RADIUS = 25.352114f * 0.71f;
constexpr float HURT_Y = -18.0f;
constexpr int CONTACT_DAMAGE = 6;
constexpr int BLAST_DAMAGE = 8;
constexpr float LOW_HEALTH_PULSE_PERIOD = 1.2f;
constexpr float LOW_HEALTH_MAX_ALPHA = 0.17f;
constexpr float FULL_TURN = 6.2831853f;

uint32_t rng;

void enter(Phase phase)
{
	subterra.phase = phase;
	subterra.ticks = 0;
}

bool hurtable()
{
	return subterra.phase == Phase::Fight && subterra.hp > 0 && subterra.hurtOn;
}

void appear()
{
	if (subterra.body.id == DSB_UNBURY)
	{
		if (subterra.body.frame < 3)
		{
			if ((subterra.ticks % 4) == 0)
				sandPuff(subterra.x, subterra.y, 2);
			if (subterra.canShake)
			{
				audioPlaySfx(SFX_ENEMY_SOUND3);
				cameraShake(2.0f);
				subterra.canShake = false;
			}
		}
		if (advance(subterra.body) || subterra.body.frame >= 6)
		{
			animPlay(subterra.body, DSB_IDLE);
			subterra.canShake = true;
			if (subterra.rematch)
			{
				enter(Phase::Intro);
				audioSetBgm(-1);
				animPlay(subterra.body, DSB_INTRO);
			}
			else
			{
				enter(Phase::Dialogue);
				dialogStart(desertBossDialog, sizeof(desertBossDialog) / sizeof(desertBossDialog[0]));
			}
		}
	}
	else
	{
		if (subterra.rematch)
		{
			enter(Phase::Intro);
			audioSetBgm(-1);
			animPlay(subterra.body, DSB_INTRO);
		}
		else
		{
			enter(Phase::Dialogue);
			dialogStart(desertBossDialog, sizeof(desertBossDialog) / sizeof(desertBossDialog[0]));
		}
	}
}

void updateIntro()
{
	if (subterra.body.id == DSB_INTRO)
	{
		if (advance(subterra.body) || subterra.body.frame >= 11)
			animPlay(subterra.body, DSB_IDLE);
	}
	else
	{
		advance(subterra.body);
	}

	if (bossHud::updateBarFill(subterra.ticks, MAX_HP, subterra.bar, subterra.arena.bgmTrack))
	{
		enter(Phase::Fight);
		subterra.action = Action::Idle;
		subterra.hurtOn = true;
		subterra.canShake = true;
		subterra.idleTimer = 6;
	}
}

void updateDeath()
{
	if (bossDeathActive())
		return;
	advance(subterra.body);
	if (subterra.body.frame >= 2)
	{
		clearShots(true);
		clearBabies(true);
		clearBlast();
		subterra.flashActive = false;
		if (subterra.direction > 0)
			vfxSpawnDebris(DSB_TAIL_RIGHT_RECT, subterra.x - 15.0f, subterra.y - 40.0f, -1, DEBRIS_DESERT_BOSS);
		else
			vfxSpawnDebris(DSB_TAIL_LEFT_RECT, subterra.x + 15.0f, subterra.y - 40.0f, 1, DEBRIS_DESERT_BOSS);
		bossDeathStart(subterra.x, subterra.y - 24.0f, 330, 48, true, true, !subterra.rematch);
	}
}

bool blastHitsPlayer(const Player& player)
{
	if (!subterra.blastOn)
		return false;
	collision::Rect r = collision::playerRect(player);
	r.left -= subterra.blastX;
	r.right -= subterra.blastX;
	r.top -= subterra.blastY;
	r.bottom -= subterra.blastY;
	const DesertBossBlast& blast = desertBossBlasts[subterra.blastDir > 0];
	if (!collision::overlap(r, blast.bounds))
		return false;
	// Even the rectangle's nearest corner must be inside each of the blast's edge planes.
	for (const DesertBossBlastEdge& edge : blast.edges)
	{
		const float x = edge.nx < 0.0f ? r.right : r.left;
		const float y = edge.ny < 0.0f ? r.bottom : r.top;
		if (edge.nx * x + edge.ny * y > edge.limit)
			return false;
	}
	return true;
}

void updateLowHealthPulse(const Player& player, float dt)
{
	Encounter& b = subterra;
	if (usesArenaHud() && player.hp == 1)
	{
		b.lowHealthTime = fmodf(b.lowHealthTime + dt, LOW_HEALTH_PULSE_PERIOD);
		b.lowHealthAlpha = LOW_HEALTH_MAX_ALPHA * (0.5f - 0.5f * cosf(b.lowHealthTime * FULL_TURN / LOW_HEALTH_PULSE_PERIOD));
	}
	else if (b.lowHealthAlpha > 0.0f)
	{
		b.lowHealthTime = 0.0f;
		b.lowHealthAlpha *= expf(-6.0f * dt);
		if (b.lowHealthAlpha < 0.005f)
			b.lowHealthAlpha = 0.0f;
	}
}

} // namespace

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, desertBossAnims, desertBossSteps);
}

float randomFloat(float lo, float hi)
{
	rng = rng * 1664525u + 1013904223u;
	return lo + (hi - lo) * (float)(rng >> 8) / 16777216.0f;
}

int randomInt(int lo, int hi)
{
	return (int)randomFloat((float)lo, (float)(hi + 1));
}

void sandPuff(float x, float y, int count)
{
	for (int i = 0; i < count; ++i)
		vfxSpawnParticle(x + randomFloat(-16.0f, 16.0f), y + randomFloat(-4.0f, 2.0f),
		                 randomFloat(-48.0f, 48.0f), randomFloat(-95.0f, -40.0f), 300.0f, 0.42f,
		                 C2D_Color32(254, 238, 206, 255), C2D_Color32(215, 143, 41, 40));
}

bool playerInBottomArea(const Player& player)
{
	const float px = (player.x - PLAYER_GODOT_X_OFFSET) + 19.0f;
	const float py = player.y - 8.0f;
	return px > arenaCenterX() - 40.0f && px < arenaCenterX() + 40.0f && py > arenaSpawnY() + 50.0f;
}

void reset()
{
	audioStopLoops();
	clearShots(false);
	bindShots();
	resetBabies();
	subterra = {};
	subterra.arena = { SPAWN_X, SPAWN_Y, 7, gimmicks::startCrushers };
	subterra.rematch = false;
	subterra.x = SPAWN_X;
	subterra.y = SPAWN_Y;
	subterra.pos = BossPos::Right;
	subterra.hp = MAX_HP;
	subterra.direction = -1;
	subterra.canShoot = true;
	subterra.canShake = true;
	subterra.hurtOn = false;
	subterra.body.id = DSB_UNBURY;
	subterra.mouth.id = DSB_MOUTH;
	rng = (uint32_t)svcGetSystemTick();
}

void startRematch(const RematchArena& arena)
{
	reset();
	subterra.arena = arena;
	subterra.rematch = true;
	subterra.x = arena.spawnX;
	subterra.y = arena.spawnY;
	audioSetBgm(-1);
	enter(Phase::Warning);
}

void clearRematch()
{
	clearBlast();
	clearShots(false);
	resetBabies();
	subterra = {};
	subterra.arena = { SPAWN_X, SPAWN_Y, 7, gimmicks::startCrushers };
}

bool active()
{
	return subterra.phase != Phase::Dormant && subterra.phase != Phase::Exit;
}

bool warningActive()
{
	return subterra.phase == Phase::Warning;
}

bool rematchStartedDying()
{
	return subterra.rematch && subterra.phase == Phase::Dying;
}

bool rematchFinished()
{
	return subterra.rematch && subterra.phase == Phase::Exit;
}

void overrideInput(PlayerInput& input, const Player& player)
{
	if (subterra.phase != Phase::RunIn || player.hp <= 0)
		return;
	input = {};
	input.right = 1;
}

bool locksControls()
{
	return subterra.phase >= Phase::Warning && subterra.phase != Phase::Fight;
}

bool freezesWorld()
{
	return subterra.phase >= Phase::Warning && subterra.phase != Phase::Fight &&
	       (subterra.phase != Phase::Dying || !bossDeathActive());
}

bool newWeaponObtain()
{
	return subterra.phase >= Phase::Warning;
}

bool usesArenaHud()
{
	return subterra.phase >= Phase::RunIn && subterra.phase != Phase::Exit && !bossDeathFinished();
}

void updateDialogue()
{
	if (subterra.phase != Phase::Dialogue)
		return;
	animPlay(subterra.body, DSB_IDLE);
	advance(subterra.mouth);
	if (dialogSpeakerTalking(DLG_SUBTERRA))
		subterra.body = { DSB_IDLE, 0, 0 };
	else
		advance(subterra.body);
}

void update(Player& player, int checkpoint, float dt, bool worldFrozen)
{
	Encounter& b = subterra;
	if (player.hp <= 0)
	{
		b.lowHealthTime = b.lowHealthAlpha = 0.0f;
		clearBlast();
		clearShots(false);
		clearBabies(false);
		return;
	}
	updateLowHealthPulse(player, dt);
	if (bossDeathFinished() && b.phase == Phase::Dying)
	{
		if (b.rematch)
			enter(Phase::Exit);
		else
			gameStateDefeatBoss(MAV_DESERT);
	}

	++b.ticks;
	const float x = player.x - PLAYER_GODOT_X_OFFSET;
	switch (b.phase)
	{
		case Phase::Dormant:
			if (!b.rematch && !worldFrozen && checkpoint == FINAL_CHECKPOINT && x > RUN_IN_X)
				enter(Phase::RunIn);
			break;
		case Phase::RunIn:
			if (worldFrozen)
				break;
			if (gameStateBossDefeated(MAV_DESERT) && x >= EXIT_X)
			{
				enter(Phase::Exit);
				audioStopLoops();
				bossDeathStartExitTeleport();
			}
			else if (x >= WARNING_X)
			{
				enter(Phase::Warning);
				b.newWeapon = true;
				audioSetBgm(-1);
			}
			break;
		case Phase::Warning:
			if (bossHud::updateWarning(b.ticks))
			{
				enter(Phase::Appear);
				animPlay(b.body, DSB_UNBURY);
				b.canShake = true;
				sandPuff(b.x, b.y, 6);
				if (!b.rematch)
					audioSetBgm(9);
			}
			break;
		case Phase::Appear:
			appear();
			break;
		case Phase::Dialogue:
			if (dialogFinished())
			{
				enter(Phase::Intro);
				audioSetBgm(-1);
				animPlay(b.body, DSB_INTRO);
			}
			break;
		case Phase::Intro:
			updateIntro();
			break;
		case Phase::Fight:
			if (!worldFrozen)
				fight(player, dt);
			break;
		case Phase::Dying:
			updateDeath();
			break;
		case Phase::Exit:
			break;
	}
}

void damagePlayer(Player& player)
{
	if (subterra.phase != Phase::Fight || player.hp <= 0)
		return;
	if (subterra.hp > 0 && subterra.hurtOn)
	{
		const collision::Rect r = collision::playerRect(player);
		const float cy = subterra.y + HURT_Y;
		if (r.left < subterra.x + HURT_RADIUS && r.right > subterra.x - HURT_RADIUS &&
		    r.top < cy + HURT_RADIUS && r.bottom > cy - HURT_RADIUS)
			playerDamage(&player, CONTACT_DAMAGE, subterra.x);
	}
	if (blastHitsPlayer(player))
		playerDamage(&player, BLAST_DAMAGE, subterra.x);
	babiesDamagePlayer(player);
}

void trace(BusterSweep& sweep)
{
	if (subterra.phase != Phase::Fight)
		return;
	if (hurtable())
	{
		const float cy = subterra.y + HURT_Y;
		sweep.test(subterra.x - HURT_RADIUS, cy - HURT_RADIUS,
		           subterra.x + HURT_RADIUS, cy + HURT_RADIUS,
		           BUSTER_DESERT_BOSS, INDEX_BOSS, subterra.invuln > 0);
	}
	traceBabies(sweep);
	traceShots(sweep);
}

int hp(int index)
{
	if (index == INDEX_BOSS)
		return subterra.hp;
	if (index < INDEX_SHOT_BASE)
		return babyHp(index - INDEX_BABY_BASE);
	return shotHp(index - INDEX_SHOT_BASE);
}

int shotDamage(int index, const PlayerShot& shot)
{
	if (index >= INDEX_SHOT_BASE)
		return shot.kind == SHOT_CHARGE1 || shot.kind == SHOT_CHARGE2 || shot.pierces ? 2 : 1;
	if (index != INDEX_BOSS)
		return shot.damage;
	// desert_boss.gd: weakness_to_air = true (future-proof when WEAPON_AIR is implemented).
	if (shot.weapon == WEAPON_AIR)
		return shot.pierces ? 8 : 6;
	// Non-weakness special weapons (WEAPON_FIRE, WEAPON_SWAMP, WEAPON_SNOW):
	// boss_base.gd normal: standard_special_shot_damage = 2, charged_special_shot_damage = 3.
	if (shot.weapon != WEAPON_BUSTER)
		return shot.pierces ? 3 : 2;
	switch (shot.kind)
	{
		case SHOT_CHARGE1: return 3;
		case SHOT_CHARGE2: return (gameState.upgradesUnlocked & UPGRADE_BUSTER) ? 5 : 4;
		default: return shot.damage > 2 ? 3 : 2;
	}
}

void hit(int index, int damage, WeaponId weapon)
{
	if (index != INDEX_BOSS)
	{
		if (index < INDEX_SHOT_BASE)
			hitBaby(index - INDEX_BABY_BASE, damage);
		else
			hitShot(index - INDEX_SHOT_BASE, damage);
		return;
	}
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);
	subterra.hp = subterra.hp > damage ? subterra.hp - damage : 0;
	if (!subterra.hp)
	{
		enter(Phase::Dying);
		animPlay(subterra.body, DSB_DYING);
		subterra.hurtOn = false;
		clearBlast();
		subterra.flashActive = false;
		audioStopLoops();
	}
	else
	{
		subterra.invuln = INVULN_TICKS;
		subterra.weakness = weapon == WEAPON_AIR;
	}
}

} // namespace desert::boss
