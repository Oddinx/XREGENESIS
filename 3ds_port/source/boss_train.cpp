#include "boss_train.h"
#include "boss_train_internal.h"

#include <math.h>

#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "train_gimmicks.h"
#include "train_progression.h"
#include "train_stage.h"
#include "vfx.h"

namespace train::boss {

Encounter boss;

namespace {

constexpr int FINAL_CHECKPOINT = 2;
constexpr int IDLE_TICKS = 12;
constexpr int JUMP_TIMER_TICKS = 9;
constexpr int DIALOG_DELAY_TICKS = 90;
constexpr int HEALTH_PIP_TICKS = 3; // SceneTreeTimer(0.04) expires on the third 60 Hz frame.
constexpr int BAR_SETTLE_TICKS = 30; // HealthBarBoss/StartFightTimer (0.5 s).
constexpr int FIGHT_START_TICKS = 66; // WarningLabel/startFightTimer (1.1 s).
constexpr int CONTACT_DAMAGE = 4;
constexpr float GRAVITY = 1200.0f;
constexpr float MAX_FALL_SPEED = 500.0f;
constexpr float WALK_SPEED = 250.0f;
constexpr float JUMP_SPEED_Y = -445.0f;
constexpr float JUMP_FLIGHT_TIME = -2.0f * JUMP_SPEED_Y / GRAVITY;
constexpr float LEFT_LANDING_OFFSET = -325.0f * JUMP_FLIGHT_TIME;
// train_boss.tscn Damage/CollisionShape2D, scaled capsule.
constexpr float HURT_RADIUS = 26.760563f * 0.71f;
constexpr float HURT_STEM = 84.507f * 0.71f * 0.5f - HURT_RADIUS;
constexpr float HURT_Y = -30.0f;
constexpr WalkerBody BODY = { TRB_BODY_HALF_W, (int)TRB_BODY_HEIGHT, TRB_BODY_FEET, 0.0f, false, 0 };

uint32_t rng;

void enter(Phase phase)
{
	boss.phase = phase;
	boss.ticks = 0;
}

void spawn()
{
	boss.x = boss.arena.spawnX;
	boss.y = boss.arena.spawnY;
	boss.body = { TRB_IN_AIR, 0, 0 };
	enter(Phase::Appear);
	if (!boss.rematch)
	{
		train::closeArena();
		train::gimmicks::dropPlatforms();
	}
	if (!boss.dialogSeen && !boss.rematch)
		audioSetBgm(9); // PreBossBattleSong
}

void move(float dt)
{
	float center = boss.x + TRB_BODY_X;
	// In Godot the boss collides with World. Its scrap walls are on the Objects layer.
	setWallSolids(false);
	enemyMoveWalker(center, boss.y, boss.vy, boss.grounded, boss.direction, boss.vx, dt, BODY,
	                false, false, GRAVITY, MAX_FALL_SPEED);
	setWallSolids(true);
	boss.x = center - TRB_BODY_X;
}

void land(bool arrival)
{
	boss.vx = 0.0f;
	boss.action = Action::Idle;
	animPlay(boss.body, TRB_LAND);
	cameraShake(4.0f);
	if (arrival)
		audioPlaySfx(SFX_ENEMY_SOUND1);
}

void advanceArrivalPose()
{
	if (boss.body.id == TRB_LAND && boss.body.frame >= 4)
		animPlay(boss.body, TRB_IDLE);
	advance(boss.body);
}

void appear(float dt)
{
	if (!boss.grounded)
	{
		move(dt);
		if (boss.grounded)
			land(true);
	}
	advanceArrivalPose();

	if (boss.ticks < DIALOG_DELAY_TICKS || !boss.grounded)
		return;
	if (boss.dialogSeen)
	{
		enter(Phase::Intro);
		audioSetBgm(-1);
		return;
	}
	enter(Phase::Dialogue);
	dialogStart(trainBossDialog, sizeof(trainBossDialog) / sizeof(*trainBossDialog));
}

void facePlayer(const Player& player)
{
	const float playerX = player.x - TRAIN_PLAYER_ORIGIN_X;
	const int direction = playerX < boss.x ? -1 : playerX > boss.x ? 1 : boss.direction;
	if (direction == boss.direction)
		return;
	boss.direction = direction;
	boss.spriteX = direction > 0 ? TRB_FACING_RIGHT_X : TRB_FACING_LEFT_X;
}

void chooseAction()
{
	// train_boss.tscn overrides first_action with shootScrap.
	if (boss.previousAction == Action::Idle)
	{
		boss.action = boss.previousAction = Action::ShootScrap;
		return;
	}
	constexpr Action options[] = {
		Action::ShootScrap, Action::Jump, Action::ShootLow, Action::ShootLow,
		Action::ShootHigh, Action::ShootHigh, Action::BuildWall
	};
	constexpr int count = sizeof(options) / sizeof(*options);
	// Godot Array.erase removes the first match, leaving one copy of the weighted attacks.
	int skip = 0;
	while (skip < count && options[skip] != boss.previousAction)
		++skip;
	const int choice = (int)(randomUnit(rng) * (count - (skip < count)));
	boss.action = boss.previousAction = options[choice + (choice >= skip)];
}

void idle(const Player& player)
{
	if (boss.body.id == TRB_INTRO)
	{
		if (boss.body.frame == 20)
			animPlay(boss.body, TRB_IDLE);
		return;
	}
	if (boss.body.id != TRB_LAND || boss.body.frame >= 4)
		animPlay(boss.body, TRB_IDLE);
	facePlayer(player);
	if (!boss.idleTicks)
		boss.idleTicks = IDLE_TICKS;
}

void intro()
{
	advance(boss.body);
	const int elapsed = boss.ticks - 1;
	constexpr int musicTick = MAX_HP * HEALTH_PIP_TICKS + BAR_SETTLE_TICKS;
	if (boss.bar < MAX_HP && elapsed % HEALTH_PIP_TICKS == 0)
	{
		++boss.bar;
		audioPlaySfx(SFX_BAR_TICK);
	}
	if (elapsed == musicTick)
		audioSetBgm(boss.arena.bgmTrack);
	if (elapsed == musicTick + FIGHT_START_TICKS)
		enter(Phase::Fight);
}

void shoot(int clip, int finalFrame)
{
	animPlay(boss.body, clip);
	const int frame = boss.body.frame;
	// Sample the event once, on the first tick of its animation frame.
	if (boss.body.ticks < TRB_TICK_UNITS)
	{
		if (clip == TRB_SHOOT_SCRAP && frame >= 3 && frame <= 21 && (frame - 3) % 6 == 0)
			fireShot((frame - 3) / 3);
		else if (clip == TRB_SHOOT_LOW && frame == 7)
			fireShot(8);
		else if (clip == TRB_SHOOT_HIGH && frame == 8)
			fireShot(8, true);
	}
	if (frame == finalFrame)
		boss.action = Action::Idle;
}

void jump(float dt)
{
	if (boss.body.id != TRB_IN_AIR)
		animPlay(boss.body, TRB_START_JUMP);
	// train_boss.gd keeps its jumping latch set after the first takeoff.
	if (!boss.jumpTicks && (boss.jumped || boss.body.frame == 6))
	{
		boss.jumped = true;
		const bool landOnRight = boss.x < boss.arena.spawnX - 80.0f;
		const float target = boss.arena.spawnX + (landOnRight ? 0.0f : LEFT_LANDING_OFFSET);
		boss.vx = (target - boss.x) / JUMP_FLIGHT_TIME;
		// Godot sets takeoff speed after gravity. The walker adds gravity before moving.
		boss.vy = JUMP_SPEED_Y - GRAVITY * dt;
		boss.grounded = false;
		animPlay(boss.body, TRB_IN_AIR);
		boss.jumpTicks = JUMP_TIMER_TICKS;
	}
	else if (boss.jumpTicks && --boss.jumpTicks == 0)
		boss.action = Action::Falling;
}

void buildWall()
{
	if (boss.body.id != TRB_BUILD_WALL && wallsFull())
	{
		boss.action = Action::Idle;
		return;
	}
	animPlay(boss.body, TRB_BUILD_WALL);
	if (boss.body.frame == 0 && !boss.wallCreated)
	{
		spawnWall();
		boss.wallCreated = true;
	}
	else if (boss.body.frame == 10)
	{
		boss.wallCreated = false;
		boss.action = Action::Idle;
	}
}

void returnToSpawn()
{
	const float dx = boss.arena.spawnX - boss.x;
	if (fabsf(dx) < 5.0f)
	{
		boss.action = Action::Idle;
		boss.vx = 0.0f;
	}
	else
		boss.vx += 0.8f * (copysignf(WALK_SPEED, dx) - boss.vx);
}

void fight(const Player& player, float dt)
{
	if (boss.invuln > 0 && --boss.invuln == 0 && boss.action == Action::Hurt)
		boss.action = Action::Idle;
	if (boss.flashOn && advance(boss.flash))
		boss.flashOn = false;
	updateWalls();

	switch (boss.action)
	{
		case Action::Idle: idle(player); break;
		case Action::Hurt: animPlay(boss.body, TRB_HURT); break;
		case Action::ReturnToSpawn: returnToSpawn(); break;
		case Action::ShootScrap: shoot(TRB_SHOOT_SCRAP, 25); break;
		case Action::ShootLow: shoot(TRB_SHOOT_LOW, 14); break;
		case Action::ShootHigh: shoot(TRB_SHOOT_HIGH, 16); break;
		case Action::Jump: jump(dt); break;
		case Action::Falling:
			if (boss.grounded)
				land(false);
			break;
		case Action::BuildWall: buildWall(); break;
	}
	advance(boss.body);
	move(dt);
	// Godot's one-shot idleTimer keeps running through an interruption by Swamp.
	if (boss.idleTicks && --boss.idleTicks == 0 && boss.action == Action::Idle)
		chooseAction();
}

void updateDeath(float dt)
{
	updateWalls();
	if (boss.flashOn && advance(boss.flash))
		boss.flashOn = false;
	if (bossDeathFinished())
	{
		if (!boss.rematch)
			gameStateDefeatBoss(MAV_TRAIN, false); // Phase 4 grants the weapon.
		enter(Phase::Exit);
		return;
	}
	if (bossDeathActive())
		return;
	advance(boss.body);
	if (boss.body.frame < 2)
	{
		move(dt);
		return;
	}

	const bool right = boss.direction > 0;
	vfxSpawnDebris(right ? TRB_ARM_LEFT_RECT : TRB_ARM_RIGHT_RECT,
	               boss.x + (right ? -25.0f : 25.0f), boss.y - 25.0f,
	               right ? -1 : 1, DEBRIS_TRAIN_BOSS);
	bossDeathStart(boss.x, boss.y - 20.0f, 330, 48, true, true, !boss.rematch);
}

float capsuleHalfWidth(float top, float bottom)
{
	const float cy = boss.y + HURT_Y;
	const float dy = fmaxf(0.0f, fmaxf(top - (cy + HURT_STEM), (cy - HURT_STEM) - bottom));
	return dy < HURT_RADIUS ? sqrtf(HURT_RADIUS * HURT_RADIUS - dy * dy) : 0.0f;
}

} // namespace

void reset()
{
	clearShots();
	clearWalls();
	bindShots();
	const bool seen = boss.dialogSeen;
	boss = {};
	boss.arena = { TRB_SPAWN_X, TRB_SPAWN_Y, 8, 7 };
	boss.dialogSeen = seen;
	boss.hp = MAX_HP;
	boss.direction = TRB_BODY_POSE.flip ? 1 : -1;
	boss.spriteX = TRB_BODY_POSE.x;
	boss.mouth = { TRB_MOUTH, 0, 0 };
	rng = (uint32_t)svcGetSystemTick();
}

void startRematch(const RematchArena& arena)
{
	bossDeathReset();
	reset();
	boss.arena = arena;
	boss.rematch = true;
	boss.dialogSeen = true;
	audioStopLoops();
	audioSetBgm(-1);
	enter(Phase::Warning);
}

void clearRematch()
{
	audioStopLoops();
	clearShots();
	clearWalls();
	enemyShotsBindExtra(SHOT_TRAIN_SCRAP, nullptr, 0);
	boss = {};
	boss.arena = { TRB_SPAWN_X, TRB_SPAWN_Y, 8, 7 };
}

bool rematchStartedDying() { return boss.rematch && boss.phase == Phase::Dying; }
bool rematchFinished() { return boss.rematch && boss.phase == Phase::Exit; }

void overrideInput(PlayerInput& input, const Player& player)
{
	if (boss.phase == Phase::RunIn && player.hp > 0)
	{
		input = {};
		input.right = 1;
	}
}

bool locksControls()
{
	return boss.phase >= Phase::Warning && boss.phase != Phase::Fight;
}

bool freezesWorld()
{
	return warningActive() || boss.phase == Phase::Dialogue;
}

bool warningActive()
{
	return boss.phase == Phase::Warning;
}

bool newWeaponObtain()
{
	return boss.newWeapon;
}

void updateDialogue()
{
	if (boss.phase == Phase::Dialogue)
	{
		if (dialogSpeakerTalking(DLG_RAIL_RACCOON))
		{
			// boss_mouth.gd holds the first body frame while the boss speaks.
			boss.body = { boss.body.id, 0, 0 };
			advance(boss.mouth);
			return;
		}
		advanceArrivalPose();
	}
	boss.mouth = { TRB_MOUTH, 0, 0 };
}

void update(Player& player, int checkpoint, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		clearShots();
		clearWalls();
		boss.flashOn = false;
		enter(Phase::Dormant);
		return;
	}
	++boss.ticks;
	const float x = player.x - TRAIN_PLAYER_ORIGIN_X;
	switch (boss.phase)
	{
		case Phase::Dormant:
			if (!boss.rematch && !worldFrozen && checkpoint == FINAL_CHECKPOINT && x > TRB_RUN_IN_X)
			{
				train::enterArena();
				enter(Phase::RunIn);
			}
			break;
		case Phase::RunIn:
			if (worldFrozen)
				break;
			if (gameStateBossDefeated(MAV_TRAIN))
			{
				if (x >= TRB_EXIT_X && player.onGround)
				{
					enter(Phase::Exit);
					audioStopLoops();
					bossDeathStartExitTeleport();
				}
			}
			else if (x >= TRB_WARNING_X)
			{
				boss.newWeapon = true;
				enter(Phase::Warning);
				audioSetBgm(-1);
			}
			break;
		case Phase::Warning:
			if (bossHud::updateWarning(boss.ticks))
				spawn();
			break;
		case Phase::Appear: appear(dt); break;
		case Phase::Dialogue:
			if (dialogFinished())
			{
				boss.dialogSeen = true;
				enter(Phase::Intro);
				animPlay(boss.body, TRB_INTRO);
				audioSetBgm(-1);
			}
			break;
		case Phase::Intro: intro(); break;
		case Phase::Fight:
			if (!worldFrozen)
				fight(player, dt);
			break;
		case Phase::Dying: updateDeath(dt); break;
		case Phase::Exit: updateWalls(); break;
	}
}

void damagePlayer(Player& player)
{
	if (boss.phase != Phase::Fight || player.hp <= 0)
		return;
	const collision::Rect r = collision::playerRect(player);
	const float halfW = capsuleHalfWidth(r.top, r.bottom);
	if (halfW > 0.0f && collision::playerBodyOverlaps(
	        player, { boss.x - halfW, boss.y + HURT_Y - HURT_STEM - HURT_RADIUS,
	                  boss.x + halfW, boss.y + HURT_Y + HURT_STEM + HURT_RADIUS }))
		playerDamage(&player, CONTACT_DAMAGE, boss.x);
}

void trace(BusterSweep& sweep)
{
	if (boss.phase == Phase::Fight && !(sweep.trainBossHits & 1u))
	{
		const float halfW = capsuleHalfWidth(sweep.y - sweep.halfH, sweep.y + sweep.halfH);
		if (halfW > 0.0f)
		{
			const float cy = boss.y + HURT_Y, halfH = HURT_STEM + HURT_RADIUS;
			sweep.test(boss.x - halfW, cy - halfH, boss.x + halfW, cy + halfH,
			           BUSTER_TRAIN_BOSS, BOSS_INDEX, boss.invuln > 0);
		}
	}
	if (boss.phase >= Phase::Fight)
		traceWalls(sweep);
	traceShots(sweep);
}

int hp(int index)
{
	if (index == BOSS_INDEX)
		return boss.hp;
	return index < SHOT_INDEX_BASE ? wallHp(index - 1) : scrapHp(index - SHOT_INDEX_BASE);
}

int shotDamage(int index, const PlayerShot& shot)
{
	if (index != BOSS_INDEX)
	{
		// The scrap wall recognizes standard specials, including the 12 HP Desert shot.
		switch (shot.kind)
		{
			case SHOT_FIRE_MAIN: case SHOT_SNOW: return 4;
			case SHOT_SWAMP: return 6;
			case SHOT_DESERT: return 12;
			case SHOT_LEMON: return 2;
			default: return shot.damage;
		}
	}
	const bool charged = shot.kind == SHOT_FIRE_CHARGED || shot.kind == SHOT_SWAMP_SHIELD ||
	                     shot.kind == SHOT_SNOW_CHARGED || shot.kind == SHOT_DESERT_CHARGED;
	if (shot.weapon == WEAPON_SWAMP)
		return charged ? 8 : 6;
	if (shot.weapon != WEAPON_BUSTER)
		return charged ? 3 : 2;
	if (shot.kind == SHOT_CHARGE2)
		return (gameState.upgradesUnlocked & UPGRADE_BUSTER) ? 5 : 4;
	return shot.kind == SHOT_CHARGE1 || shot.damage > 2 ? 3 : 2;
}

void hit(int index, int damage, WeaponId weapon)
{
	if (index != BOSS_INDEX)
	{
		if (index < SHOT_INDEX_BASE)
			hitWall(index - 1, damage);
		else
			hitScrap(index - SHOT_INDEX_BASE);
		return;
	}
	if (boss.phase != Phase::Fight || boss.invuln > 0)
		return;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);
	boss.hp = boss.hp > damage ? boss.hp - damage : 0;
	if (!boss.hp)
	{
		enter(Phase::Dying);
		animPlay(boss.body, TRB_DYING);
		boss.vx = boss.vy = 0.0f;
		audioStopLoops();
		return;
	}
	boss.invuln = INVULN_TICKS;
	boss.weakness = weapon == WEAPON_SWAMP;
	if (boss.weakness && boss.grounded && (boss.body.id == TRB_IDLE || boss.body.id == TRB_BUILD_WALL))
	{
		boss.wallCreated = false;
		boss.action = Action::Hurt;
		boss.vx = boss.vy = 0.0f;
	}
}

} // namespace train::boss
