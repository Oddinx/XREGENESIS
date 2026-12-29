#include "boss_swamp.h"
#include "boss_swamp_internal.h"

#include <math.h>

#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "swamp_stage.h"

namespace swamp::boss {

Encounter bog;

namespace {

constexpr int FINAL_CHECKPOINT = 4;
constexpr float RUN_IN_X = 10460.0f;
constexpr float EXIT_X = 10565.0f;
constexpr float WARNING_X = 11040.0f;
constexpr int DIALOG_DELAY = 90;
constexpr float HURT_RADIUS = 25.352118f * 0.71f;
constexpr float HURT_SEGMENT = (67.60565f * 0.5f - 25.352118f) * 0.71f;
constexpr float HURT_Y = -17.0f;
constexpr float SHELL_HALF_WIDTH = 2.75f;
constexpr float SHELL_HALF_HEIGHT = 21.0f;
uint32_t rng;

void enter(Phase phase)
{
	bog.phase = phase;
	bog.ticks = 0;
}

void appear(float dt)
{
	if (bog.x >= arenaSpawnX() - 100.0f)
		bog.vx = -150.0f;
	else
	{
		bog.vx = 0.0f;
		animPlay(bog.body, SB_IDLE);
	}
	// swamp_boss.gd runs move_and_slide() with gravity every physics tick during appear and intro.
	move(dt);
	advance(bog.body);
	if (bog.ticks >= DIALOG_DELAY)
	{
		if (bog.rematch)
		{
			enter(Phase::Intro);
			audioSetBgm(-1);
			animPlay(bog.body, SB_INTRO);
		}
		else
		{
			enter(Phase::Dialogue);
			dialogStart(swampBossDialog, sizeof(swampBossDialog) / sizeof(swampBossDialog[0]));
		}
	}
}

void updateIntro(float dt)
{
	bog.vx = 0.0f;
	move(dt);
	if (bog.body.id == SB_INTRO)
	{
		advance(bog.body);
		if (!bog.introCry && bog.body.frame == 2)
		{
			bog.introCry = true;
			audioPlaySfx(SFX_SWAMP_CRY);
		}
		if (bog.body.frame >= 12)
			animPlay(bog.body, SB_IDLE);
	}
	else
		advance(bog.body);

	if (bossHud::updateBarFill(bog.ticks, MAX_HP, bog.bar, bog.arena.bgmTrack))
		enter(Phase::Fight);
}

void updateDeath()
{
	if (bossDeathActive())
		return;
	advance(bog.body);
	if (bog.body.frame >= 2)
	{
		clearShots(true);
		bog.flashActive = false;
		bog.action = Action::Idle;
		bossDeathStart(bog.x, bog.y - 24.0f, 330, 48, true, true, !bog.rematch);
	}
}

float capsuleReach(float top, float bottom)
{
	const float cy = bog.y + HURT_Y;
	const float dy = fmaxf(fmaxf(top - cy, cy - bottom), 0.0f);
	return dy < HURT_RADIUS ? HURT_SEGMENT + sqrtf(HURT_RADIUS * HURT_RADIUS - dy * dy) : 0.0f;
}

} // namespace

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, swampBossAnims, swampBossSteps);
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

void reset()
{
	audioStopLoops();
	clearShots(false);
	bindShots();
	bog = {};
	bog.arena = { SPAWN_X, SPAWN_Y, 7 };
	bog.rematch = false;
	bog.x = SPAWN_X;
	bog.y = SPAWN_Y;
	bog.hp = MAX_HP;
	bog.direction = -1;
	bog.shellOffset = 24;
	bog.location = 2;
	bog.firstAction = true;
	bog.body.id = SB_WALK;
	bog.mouth.id = SB_MOUTH;
	rng = (uint32_t)svcGetSystemTick();
}

void startRematch(const RematchArena& arena)
{
	bossDeathReset();
	reset();
	bog.arena = arena;
	bog.rematch = true;
	bog.x = arena.spawnX;
	bog.y = arena.spawnY;
	audioSetBgm(-1);
	enter(Phase::Warning);
}

void clearRematch()
{
	audioStopLoops();
	clearShots(false);
	enemyShotsBindExtra(SHOT_SWAMP_PARACHUTE, nullptr, 0);
	bog = {};
	bog.arena = { SPAWN_X, SPAWN_Y, 7 };
}

bool warningActive()
{
	return bog.phase == Phase::Warning;
}

bool rematchStartedDying()
{
	return bog.rematch && bog.phase == Phase::Dying;
}

bool rematchFinished()
{
	return bog.rematch && bog.phase == Phase::Exit;
}

void overrideInput(PlayerInput& input, const Player& player)
{
	if (bog.phase != Phase::RunIn || player.hp <= 0)
		return;
	input = {};
	input.right = 1;
}

bool locksControls()
{
	return bog.phase >= Phase::Warning && bog.phase != Phase::Fight;
}

bool freezesWorld()
{
	return bog.phase >= Phase::Warning && bog.phase != Phase::Fight &&
	       (bog.phase != Phase::Dying || !bossDeathActive());
}

void updateDialogue()
{
	if (bog.phase != Phase::Dialogue)
		return;
	animPlay(bog.body, SB_IDLE);
	advance(bog.mouth);
	// boss_mouth.gd holds the body on idle frame zero while the mouth is visible.
	if (dialogSpeakerTalking(DLG_BOG))
		bog.body = { SB_IDLE, 0, 0 };
	else
		advance(bog.body);
}

void update(Player& player, int checkpoint, float dt, bool worldFrozen)
{
	if (player.hp <= 0 && bog.phase != Phase::Fight)
		return;
	if (bossDeathFinished() && bog.phase == Phase::Dying)
	{
		if (bog.rematch)
			enter(Phase::Exit);
		else
			gameStateDefeatBoss(MAV_SWAMP);
	}
	++bog.ticks;
	const float x = player.x - PLAYER_GODOT_X_OFFSET;
	switch (bog.phase)
	{
		case Phase::Dormant:
			if (!bog.rematch && !worldFrozen && checkpoint == FINAL_CHECKPOINT && x > RUN_IN_X && player.y > -2250.0f)
				enter(Phase::RunIn);
			break;
		case Phase::RunIn:
			if (worldFrozen)
				break;
			if (gameStateBossDefeated(MAV_SWAMP) && x >= EXIT_X)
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
			if (bossHud::updateWarning(bog.ticks))
			{
				enter(Phase::Appear);
				if (!bog.rematch)
				{
					swamp::closeArena();
					audioSetBgm(9);
				}
			}
			break;
		case Phase::Appear:
			appear(dt);
			break;
		case Phase::Dialogue:
			if (dialogFinished())
			{
				enter(Phase::Intro);
				audioSetBgm(-1);
				animPlay(bog.body, SB_INTRO);
			}
			break;
		case Phase::Intro:
			updateIntro(dt);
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

bool laserTouches(const collision::Rect& target)
{
	if (bog.phase != Phase::Fight || bog.action != Action::LaserFire)
		return false;
	// LaserMain + LaserDamage + LaserCollision transforms from swamp_boss.tscn.
	const float cx = bog.x + (bog.direction < 0 ? -519.441f : 518.559f);
	const float cy = bog.y - 19.75f;
	return collision::overlap(target, { cx - 495.0f, cy - 25.25f, cx + 495.0f, cy + 25.25f });
}

void damagePlayer(Player& player)
{
	if (bog.phase != Phase::Fight || bog.hp <= 0 || player.hp <= 0)
		return;
	const collision::Rect r = collision::playerRect(player);
	const float reach = capsuleReach(r.top, r.bottom);
	if (reach > 0.0f && r.left < bog.x + reach && r.right > bog.x - reach)
		playerDamage(&player, 4, bog.x);
	if (laserTouches(r))
		playerDamage(&player, 8, bog.x);
}

void traceBody(BusterSweep& sweep)
{
	if (bog.phase != Phase::Fight || bog.hp <= 0)
		return;
	const float reach = capsuleReach(sweep.y - sweep.halfH, sweep.y + sweep.halfH);
	if (reach > 0.0f)
		sweep.testBoss(bog.x - reach, bog.y + HURT_Y - HURT_RADIUS, bog.x + reach,
		               bog.y + HURT_Y + HURT_RADIUS, BUSTER_SWAMP_BOSS, 0, false, bog.invuln > 0);
}

void trace(BusterSweep& sweep)
{
	if (bog.phase != Phase::Fight || bog.hp <= 0)
		return;
	// ProtectedArea intercepts projectiles. BossBase handles saber areas
	// only on overlap with the separate Damage capsule.
	if (!sweep.saber)
	{
		const float shell = bog.x + bog.shellOffset;
		sweep.testBoss(shell - SHELL_HALF_WIDTH, bog.y - 22.0f - SHELL_HALF_HEIGHT,
		               shell + SHELL_HALF_WIDTH, bog.y - 22.0f + SHELL_HALF_HEIGHT,
		               BUSTER_SWAMP_BOSS, 0, true, false);
	}
	traceBody(sweep);
	traceShots(sweep);
}

int hp(int index)
{
	return index == 0 ? bog.hp : 1;
}

int shotDamage(int index, const PlayerShot& shot)
{
	if (index != 0)
		return shot.damage;
	return weaponsBossShotDamage(shot, WEAPON_FIRE);
}

void hit(int index, int damage, WeaponId weapon)
{
	if (index != 0)
	{
		hitShot(index - 1);
		return;
	}
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);
	bog.hp = bog.hp > damage ? bog.hp - damage : 0;
	if (!bog.hp)
	{
		enter(Phase::Dying);
		animPlay(bog.body, weaponsApplyingSaberHit() ? SB_DYING_SABER : SB_DYING);
		bog.vx = bog.vy = 0.0f;
		audioStopLoops();
	}
	else
	{
		bog.invuln = INVULN_TICKS;
		bog.weakness = weapon == WEAPON_FIRE;
	}
}

} // namespace swamp::boss
