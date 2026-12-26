#include "boss_snow.h"
#include "boss_snow_internal.h"

#include <math.h>

#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "snow_stage.h"

namespace snow::boss {

Encounter tundrion;

namespace {

constexpr int FINAL_CHECKPOINT = 2;
constexpr float RUN_IN_X = 6502.0f;
constexpr float WARNING_X = 6600.0f;
constexpr float EXIT_X = 6670.0f;
constexpr int DIALOG_DELAY = 90;
constexpr float HURT_RADIUS = 26.76f * 0.71f;
constexpr float HURT_SEGMENT = (84.5f * 0.5f - 26.76f) * 0.71f;
constexpr float HURT_Y = -32.0f;
uint32_t rng;

void enter(Phase phase)
{
	tundrion.phase = phase;
	tundrion.ticks = 0;
}

float hurtX()
{
	return tundrion.x + (tundrion.direction < 0 ? 8.0f : -8.0f);
}

// Horizontal half-width of the vertical hurt capsule over a vertical span.
float capsuleReach(float top, float bottom)
{
	const float cy = tundrion.y + HURT_Y;
	const float d = fmaxf(fmaxf(top - cy, cy - bottom), 0.0f);
	if (d <= HURT_SEGMENT)
		return HURT_RADIUS;
	const float e = d - HURT_SEGMENT;
	return e < HURT_RADIUS ? sqrtf(HURT_RADIUS * HURT_RADIUS - e * e) : 0.0f;
}

bool hurtable()
{
	return tundrion.phase == Phase::Fight && tundrion.hp > 0 && tundrion.hurtOn && !tundrion.hidden;
}

void appear()
{
	if (tundrion.body.id == SNB_TURN_FROM_SNOW)
	{
		if (tundrion.body.frame == 3 && !tundrion.soundPlayed)
		{
			tundrion.soundPlayed = true;
			audioPlaySfx(SFX_ICE_BREAK2);
			snowPuff(tundrion.x, tundrion.y);
		}
		if (advance(tundrion.body) || tundrion.body.frame >= 13)
			animPlay(tundrion.body, SNB_IDLE);
	}
	else
		advance(tundrion.body);
	if (tundrion.ticks >= DIALOG_DELAY)
	{
		if (tundrion.rematch)
		{
			enter(Phase::Intro);
			audioSetBgm(-1);
			animPlay(tundrion.body, SNB_INTRO);
		}
		else
		{
			enter(Phase::Dialogue);
			dialogStart(snowBossDialog, sizeof(snowBossDialog) / sizeof(snowBossDialog[0]));
		}
	}
}

void updateIntro()
{
	if (tundrion.body.id == SNB_INTRO && advance(tundrion.body))
		animPlay(tundrion.body, SNB_IDLE);
	else if (tundrion.body.id != SNB_INTRO)
		advance(tundrion.body);

	if (bossHud::updateBarFill(tundrion.ticks, MAX_HP, tundrion.bar, tundrion.arena.bgmTrack))
	{
		enter(Phase::Fight);
		tundrion.action = Action::Idle;
	}
}

void updateDeath()
{
	if (bossDeathActive())
		return;
	advance(tundrion.body);
	if (tundrion.body.frame >= 2)
	{
		clearShots(true);
		breakWalls(false);
		tundrion.flashActive = false;
		bossDeathStart(tundrion.x, tundrion.y - 24.0f, 330, 48, true, true, !tundrion.rematch);
	}
}

} // namespace

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, snowBossAnims, snowBossSteps);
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

void snowPuff(float x, float y)
{
	for (int i = 0; i < 6; ++i)
		vfxSpawnParticle(x + randomFloat(-10.0f, 10.0f), y + randomFloat(-20.0f, 0.0f),
		                 randomFloat(-40.0f, 40.0f), randomFloat(-50.0f, -10.0f), 40.0f, 0.5f,
		                 C2D_Color32(240, 248, 255, 255), C2D_Color32(180, 210, 235, 40));
}

void reset()
{
	audioStopLoops();
	clearShots(false);
	bindShots();
	resetWalls();
	tundrion = {};
	tundrion.arena = { SPAWN_X, SPAWN_Y, 7 };
	tundrion.rematch = false;
	tundrion.x = SPAWN_X;
	tundrion.y = SPAWN_Y;
	tundrion.hp = MAX_HP;
	tundrion.direction = -1;
	tundrion.firstAction = true;
	tundrion.hurtOn = true;
	tundrion.body.id = SNB_IDLE;
	tundrion.mouth.id = SNB_MOUTH;
	rng = (uint32_t)svcGetSystemTick();
}

void startRematch(const RematchArena& arena)
{
	bossDeathReset();
	reset();
	tundrion.arena = arena;
	tundrion.rematch = true;
	tundrion.x = arena.spawnX;
	tundrion.y = arena.spawnY;
	audioSetBgm(-1);
	enter(Phase::Warning);
}

void clearRematch()
{
	audioStopLoops();
	clearShots(false);
	enemyShotsBindExtra(SHOT_SNOW_BLAST, nullptr, 0);
	resetWalls();
	tundrion = {};
	tundrion.arena = { SPAWN_X, SPAWN_Y, 7 };
}

bool warningActive()
{
	return tundrion.phase == Phase::Warning;
}

bool rematchStartedDying()
{
	return tundrion.rematch && tundrion.phase == Phase::Dying;
}

bool rematchFinished()
{
	return tundrion.rematch && tundrion.phase == Phase::Exit;
}

void overrideInput(PlayerInput& input, const Player& player)
{
	if (tundrion.phase != Phase::RunIn || player.hp <= 0)
		return;
	input = {};
	input.right = 1;
}

bool locksControls()
{
	return tundrion.phase >= Phase::Warning && tundrion.phase != Phase::Fight;
}

bool freezesWorld()
{
	return tundrion.phase >= Phase::Warning && tundrion.phase != Phase::Fight &&
	       (tundrion.phase != Phase::Dying || !bossDeathActive());
}

bool newWeaponObtain()
{
	return tundrion.phase >= Phase::Warning;
}

void updateDialogue()
{
	if (tundrion.phase != Phase::Dialogue)
		return;
	animPlay(tundrion.body, SNB_IDLE);
	advance(tundrion.mouth);
	if (dialogSpeakerTalking(DLG_TUNDRION))
		tundrion.body = { SNB_IDLE, 0, 0 };
	else
		advance(tundrion.body);
}

void update(Player& player, int checkpoint, float dt, bool worldFrozen)
{
	Encounter& t = tundrion;
	if (player.hp <= 0)
	{
		clearShots(false);
		return;
	}
	if (bossDeathFinished() && t.phase == Phase::Dying)
	{
		if (t.rematch)
			enter(Phase::Exit);
		else
			gameStateDefeatBoss(MAV_SNOW);
	}
	++t.ticks;
	const float x = player.x - PLAYER_GODOT_X_OFFSET;
	switch (t.phase)
	{
		case Phase::Dormant:
			if (!t.rematch && !worldFrozen && checkpoint == FINAL_CHECKPOINT && x > RUN_IN_X)
				enter(Phase::RunIn);
			break;
		case Phase::RunIn:
			if (worldFrozen)
				break;
			if (gameStateBossDefeated(MAV_SNOW) && x >= EXIT_X)
			{
				enter(Phase::Exit);
				audioStopLoops();
				bossDeathStartExitTeleport();
			}
			else if (x >= WARNING_X)
			{
				enter(Phase::Warning);
				audioSetBgm(-1);
			}
			break;
		case Phase::Warning:
			if (bossHud::updateWarning(t.ticks))
			{
				enter(Phase::Appear);
				animPlay(t.body, SNB_TURN_FROM_SNOW);
				snowPuff(t.x, t.y);
				if (!t.rematch)
				{
					snow::closeArena();
					audioSetBgm(9);
				}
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
				animPlay(t.body, SNB_INTRO);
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
	if (tundrion.phase != Phase::Fight || player.hp <= 0)
		return;
	const collision::Rect r = collision::playerRect(player);
	if (tundrion.hp > 0 && tundrion.hurtOn && !tundrion.hidden)
	{
		const float reach = capsuleReach(r.top, r.bottom);
		const float cx = hurtX();
		if (reach > 0.0f && r.left < cx + reach && r.right > cx - reach)
			playerDamage(&player, 4, tundrion.x);
	}
	wallsDamage(player);
}

void trace(BusterSweep& sweep)
{
	if (tundrion.phase != Phase::Fight)
		return;
	if (hurtable())
	{
		const float reach = capsuleReach(sweep.y - sweep.halfH, sweep.y + sweep.halfH);
		if (reach > 0.0f)
		{
			const float cx = hurtX();
			sweep.test(cx - reach, tundrion.y + HURT_Y - HURT_RADIUS * 1.0f - HURT_SEGMENT, cx + reach,
			           tundrion.y + HURT_Y + HURT_RADIUS + HURT_SEGMENT, BUSTER_SNOW_BOSS, 0,
			           tundrion.armored || tundrion.invuln > 0);
		}
	}
	traceShots(sweep);
}

int hp(int index)
{
	return index == 0 ? tundrion.hp : shotHp(index - 1);
}

int shotDamage(int index, const PlayerShot& shot)
{
	if (index != 0)
		return shot.damage;
	if (shot.weapon == WEAPON_DESERT)
		return shot.pierces ? 8 : 6;
	if (shot.weapon != WEAPON_BUSTER)
		return shot.pierces ? 3 : 2;
	switch (shot.kind)
	{
		case SHOT_CHARGE1: return 3;
		case SHOT_CHARGE2: return gameState.upgradesUnlocked & UPGRADE_BUSTER ? 5 : 4;
		default: return shot.damage > 2 ? 3 : 2;
	}
}

void hit(int index, int damage, WeaponId weapon)
{
	if (index != 0)
	{
		hitShot(index - 1, damage);
		return;
	}
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);
	tundrion.hp = tundrion.hp > damage ? tundrion.hp - damage : 0;
	if (!tundrion.hp)
	{
		enter(Phase::Dying);
		animPlay(tundrion.body, SNB_DYING);
		tundrion.hidden = false;
		tundrion.moveAmount = 0.0f;
		audioStopLoops();
	}
	else
	{
		tundrion.invuln = INVULN_TICKS;
		tundrion.weakness = weapon == WEAPON_DESERT;
	}
}

} // namespace snow::boss
