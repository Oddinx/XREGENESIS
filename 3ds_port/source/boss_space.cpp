#include "boss_space.h"
#include "boss_space_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "game_state.h"
#include "space_progression.h"
#include "space_stage.h"

namespace space::boss {

Encounter boss;

namespace {

constexpr int FINAL_CHECKPOINT = sizeof(spaceCheckpointLimits) / sizeof(*spaceCheckpointLimits);
constexpr int IDLE_TICKS = 24;          // idleTimer: 0.4 s
constexpr int SHOT_TICKS = 12;          // shotTimer: 0.2 s
constexpr int IN_AIR_ATTACK_TICKS = 24; // inAirTimer: 0.4 s
constexpr int KICK_PAUSE_TICKS = 5;     // inAirTimer: 0.08 s
constexpr int CONTACT_DAMAGE = 4;       // BossBase normal difficulty
constexpr int CONTACT_COOLDOWN = 48;    // contactDamageTimer: 0.8 s
constexpr float JUMP_X_SPEED = 300.0f;
constexpr float JUMP_Y_SPEED = -560.0f;
constexpr float KICK_X_SPEED = 550.0f;
constexpr float KICK_Y_SPEED = -400.0f;
constexpr float GRAVITY = 1200.0f;
constexpr float MAX_GRAVITY_SPEED = 1200.0f;
constexpr float RAY_WALL_LEN = 37.0f;
constexpr float RAY_DOWN_REACH = 7.0f;  // RayCast2D pos (0,-6) + target (0,13)
constexpr float SPAWN_DROP_OFFSET = 320.0f;

u32 s_rng;

void setPhase(Phase next)
{
	boss.phase = next;
	boss.ticks = 0;
}

void setAction(Action next)
{
	boss.action = next;
	boss.actionTicks = 0;
}

void setProtected(bool on)
{
	boss.protectedBody = on;
}

bool rayDownColliding()
{
	return boss.collisionEnabled && boss.y + RAY_DOWN_REACH >= boss.arena.floorY;
}

bool rayLeftColliding()
{
	return boss.x - RAY_WALL_LEN <= boss.arena.wallLeft;
}

bool rayRightColliding()
{
	return boss.x + RAY_WALL_LEN >= boss.arena.wallRight;
}

void moveBody(float dt)
{
	const float prevY = boss.y;
	boss.x += boss.vx * dt;
	boss.y += boss.vy * dt;

	if (boss.collisionEnabled)
	{
		const float minX = boss.arena.wallLeft + SB_BODY.halfW - SB_BODY.x;
		const float maxX = boss.arena.wallRight - SB_BODY.halfW - SB_BODY.x;
		if (boss.x < minX)
		{
			boss.x = minX;
			boss.vx = 0.0f;
		}
		else if (boss.x > maxX)
		{
			boss.x = maxX;
			boss.vx = 0.0f;
		}

		const float minY = boss.arena.ceilingY + 1.0f + SB_BODY.halfH - SB_BODY.y;
		if (boss.y < minY)
		{
			boss.y = minY;
			if (boss.vy < 0.0f)
				boss.vy = 0.0f;
		}
		if (boss.y >= boss.arena.floorY)
		{
			boss.y = boss.arena.floorY;
			if (boss.vy > 0.0f)
				boss.vy = 0.0f;
			boss.onGround = true;
		}
		else
			boss.onGround = false;
	}
	else
		boss.onGround = false;

	boss.realVy = dt > 0.0f ? (boss.y - prevY) / dt : 0.0f;
}

void applyGravity(float dt)
{
	if (!rayDownColliding() && boss.inAirTimer == 0 && boss.vy < MAX_GRAVITY_SPEED)
		boss.vy = std::min(boss.vy + GRAVITY * dt, MAX_GRAVITY_SPEED);
}

void spawn()
{
	boss.x = boss.arena.spawnX;
	boss.y = boss.arena.spawnY - SPAWN_DROP_OFFSET;
	boss.vx = boss.vy = boss.realVy = 0.0f;
	boss.direction = -1;
	boss.onGround = false;
	boss.collisionEnabled = false;
	boss.protectedBody = false;
	boss.arrivalDone = false;
	boss.canShoot = true;
	boss.canShakeFloor = true;
	animPlay(boss.body, SB_FALL);
	if (!boss.dialogSeen && !boss.rematch)
		audioSetBgm(9); // PreBossBattleSong
	setPhase(Phase::Arrival);
}

bool doorActive()
{
	int direction;
	bool walking;
	return space::doorActive(&direction, &walking);
}

void runIn(const Player& player)
{
	const float x = player.x - SPACE_PLAYER_ORIGIN_X;
	if (gameStateBossDefeated(MAV_SPACE))
	{
		if (x >= SB_EXIT_X && player.onGround)
		{
			audioStopLoops();
			audioSetBgm(-1);
			setPhase(Phase::Exit);
			bossDeathStartExitTeleport();
		}
		return;
	}
	if (x >= SB_WARNING_X)
	{
		boss.newWeapon = true;
		audioStopLoops();
		audioSetBgm(-1);
		setPhase(Phase::Warning);
	}
}

void updateArrival(float dt)
{
	if (!boss.collisionEnabled && std::fabs(boss.y - boss.arena.spawnY) < 70.0f)
		boss.collisionEnabled = true;

	applyGravity(dt);
	moveBody(dt);

	if (boss.onGround)
	{
		if (boss.body.id == SB_FALL)
		{
			animPlay(boss.body, SB_LAND);
			boss.vx = boss.vy = 0.0f;
			cameraShake(3.0f);
			audioPlaySfx(SFX_ENEMY_SOUND3);
		}
		else if (boss.body.id == SB_LAND && boss.body.frame == 6)
		{
			animPlay(boss.body, SB_IDLE);
			boss.arrivalDone = true;
		}
	}

	const bool speaking = boss.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_STELLAR);
	if (speaking)
		advance(boss.mouth);
	else
	{
		boss.mouth = { SB_MOUTH, 0, 0 };
		advance(boss.body);
	}

	if (!boss.dialogSeen && boss.phase == Phase::Arrival && boss.arrivalDone &&
	    boss.ticks >= SB_DIALOG_DELAY_TICKS)
	{
		dialogStart(spaceBossDialog, sizeof(spaceBossDialog) / sizeof(*spaceBossDialog));
		setPhase(Phase::Dialogue);
	}
	if (boss.phase == Phase::Dialogue && dialogFinished())
	{
		boss.dialogSeen = true;
		audioSetBgm(-1);
		animPlay(boss.body, SB_INTRO);
		setPhase(Phase::Intro);
	}
	else if (boss.dialogSeen && boss.phase == Phase::Arrival && boss.arrivalDone)
	{
		audioSetBgm(-1);
		animPlay(boss.body, SB_INTRO);
		setPhase(Phase::Intro);
	}
}

void updateIntro()
{
	if (boss.body.id == SB_INTRO && boss.body.frame == 20)
		animPlay(boss.body, SB_IDLE);
	advance(boss.body);
	if (bossHud::updateBarFill(boss.ticks, MAX_HP, boss.shownHp, boss.arena.bgmTrack))
	{
		setAction(Action::Idle);
		setPhase(Phase::Fight);
	}
}

void chooseRandomAction(const Player& player)
{
	// first_action = "startJump" in space_boss.tscn.
	if (boss.previous == Action::None)
	{
		boss.canShoot = true;
		boss.previous = Action::StartJump;
		setAction(Action::StartJump);
		return;
	}

	Action choices[5];
	int count = 0;
	auto push = [&](Action candidate) {
		if (candidate != boss.previous)
			choices[count++] = candidate;
	};
	push(Action::StartLaserShots);
	push(Action::StartJump);
	push(Action::StartBallShot);
	push(Action::StartKick);

	const bool electAlive = (boss.direction == 1 && boss.elect[1].alive) ||
	                        (boss.direction == -1 && boss.elect[0].alive);
	if (!electAlive)
		push(Action::SpawnElect);

	const Action picked = choices[randomBelow(count)];
	boss.canShoot = true;
	boss.previous = picked;
	setAction(picked);

	if (picked == Action::StartLaserShots)
	{
		boss.shootType = (player.y + 20.0f < boss.y) ? 1 : 0;
		boss.shotCount = 0;
		boss.shotTimer = 0;
	}
}

void fireLaserStep()
{
	++boss.shotCount;
	if (boss.shotCount > 8)
	{
		boss.shotCount = 0;
		setAction(Action::Idle);
		return;
	}
	spawnLaserShot(boss.shotCount, boss.direction, boss.shootType,
	               boss.x + 20.0f * boss.direction, boss.y - 27.0f);
}

void emitKickSmoke()
{
	if (boss.smokeAnim < 0 || boss.actionTicks % 3 != 0)
		return;
	// KickSmoke child of AnimatedSprite2D(0, -26) at (±20, 19) -> world (±20, -7).
	const float sx = boss.x + 20.0f * boss.direction + float(int(randomBelow(11)) - 5);
	const float sy = boss.y - 7.0f + float(int(randomBelow(17)) - 8);
	vfxSpawn(boss.smokeAnim, sx, sy, 0.0f, -10.0f, false, vfxAnimLength(boss.smokeAnim));
}

void updateIdle(const Player& player)
{
	if (boss.body.id == SB_INTRO)
	{
		if (boss.body.frame == 20)
			animPlay(boss.body, SB_IDLE);
		return;
	}
	animPlay(boss.body, SB_IDLE);
	boss.vx = 0.0f;
	setProtected(false);

	const float playerX = player.x - SPACE_PLAYER_ORIGIN_X;
	if ((playerX + 13.0f < boss.x && boss.direction == 1) ||
	    (playerX + 13.0f > boss.x && boss.direction == -1))
		boss.direction = -boss.direction;

	if (boss.actionTicks >= IDLE_TICKS)
		chooseRandomAction(player);
}

void updateLandingOrKick(bool isKick)
{
	setProtected(isKick);
	if (!boss.onGround && (isKick ? boss.vy >= 0.0f : boss.realVy >= 0.0f))
	{
		if (isKick)
		{
			animPlay(boss.body, SB_KICK);
			boss.vy = -KICK_Y_SPEED;
			boss.vx = KICK_X_SPEED * boss.direction;
			emitKickSmoke();
		}
		else
		{
			animPlay(boss.body, SB_FALL);
			boss.vx = JUMP_X_SPEED * boss.direction;
		}
		return;
	}
	if (!rayDownColliding())
		return;

	if (boss.canShakeFloor)
	{
		cameraShake(isKick ? 4.0f : 2.0f);
		audioPlaySfx(SFX_ENEMY_SOUND3);
		boss.canShakeFloor = false;
	}
	animPlay(boss.body, SB_LAND);
	boss.vx = boss.vy = 0.0f;
	if (boss.body.frame == 6)
	{
		if ((boss.direction == 1 && rayRightColliding()) ||
		    (boss.direction == -1 && rayLeftColliding()))
		{
			boss.direction = -boss.direction;
			setAction(isKick ? Action::StartKick : Action::StartJump);
		}
		else
			setAction(Action::Idle);
		boss.canShakeFloor = true;
	}
}

void updateFightAction(const Player& player)
{
	switch (boss.action)
	{
		case Action::Idle: updateIdle(player); break;

		case Action::Hurt:
			if (boss.body.id != SB_HURT)
			{
				animPlay(boss.body, SB_HURT);
				boss.vx = -boss.direction * 10.0f;
				boss.vy = 0.0f;
			}
			break;

		case Action::StartLaserShots:
			animPlay(boss.body, boss.shootType == 0 ? SB_SHOOT_MULTI_UP : SB_SHOOT_MULTI_DOWN);
			if (boss.shotTimer == 0)
			{
				fireLaserStep();
				if (boss.action == Action::StartLaserShots)
					boss.shotTimer = SHOT_TICKS;
			}
			break;

		case Action::StartBallShot:
			animPlay(boss.body, SB_SHOOT_SINGLE);
			if (boss.body.frame == 1 && boss.canShoot)
			{
				boss.canShoot = false;
				spawnBallShot(boss.direction, boss.x + 23.0f * boss.direction, boss.y - 24.0f);
			}
			else if (boss.body.frame == 3)
			{
				boss.canShoot = true;
				setAction(Action::Idle);
			}
			break;

		case Action::StartJump:
			animPlay(boss.body, SB_START_JUMP);
			if (boss.body.frame == 2)
			{
				setAction(Action::Jumping);
				animPlay(boss.body, SB_JUMP);
				setProtected(true);
				boss.vx = JUMP_X_SPEED * boss.direction;
				boss.vy = JUMP_Y_SPEED;
			}
			break;

		case Action::Jumping:
			if (boss.realVy > 0.0f && boss.inAirTimer == 0)
			{
				boss.vx = boss.vy = 0.0f;
				boss.inAirTimer = IN_AIR_ATTACK_TICKS;
				boss.canShoot = true;
				setAction(Action::InAirAttack);
			}
			break;

		case Action::InAirAttack:
			setProtected(true);
			animPlay(boss.body, SB_IN_AIR_ATTACK);
			if (boss.body.frame == 3 && boss.canShoot)
			{
				boss.canShoot = false;
				spawnInAirBalls(boss.x, boss.y - 20.0f);
			}
			else if (boss.body.frame == 4)
			{
				boss.canShoot = true;
				setAction(Action::InAirAttacking);
			}
			break;

		case Action::InAirAttacking:
			break;

		case Action::Landing:
			updateLandingOrKick(false);
			break;

		case Action::SpawnElect:
			setProtected(true);
			animPlay(boss.body, SB_SPAWN_ELECT);
			if (boss.body.frame == 2 && boss.canShoot)
			{
				if (boss.direction == -1 && !boss.elect[0].alive)
				{
					spawnElectricity(0);
					boss.canShoot = false;
				}
				else if (boss.direction == 1 && !boss.elect[1].alive)
				{
					spawnElectricity(1);
					boss.canShoot = false;
				}
			}
			else if (boss.body.frame == 13)
			{
				boss.canShoot = true;
				setAction(Action::Idle);
			}
			break;

		case Action::StartKick:
			animPlay(boss.body, SB_START_JUMP);
			boss.vx = 0.0f;
			if (boss.body.frame == 2)
			{
				setAction(Action::KickJumping);
				animPlay(boss.body, SB_JUMP);
				setProtected(true);
				boss.vy = JUMP_Y_SPEED;
			}
			break;

		case Action::KickJumping:
			if (boss.realVy >= 0.0f && boss.inAirTimer == 0)
				boss.inAirTimer = KICK_PAUSE_TICKS;
			break;

		case Action::Kick:
			updateLandingOrKick(true);
			break;

		default:
			break;
	}
}

void updateFight(const Player& player, float dt)
{
	if (boss.invuln && --boss.invuln == 0)
	{
		if (boss.action == Action::Hurt)
			setAction(Action::Idle);
	}
	if (boss.contactCooldown)
		--boss.contactCooldown;
	if (boss.shotTimer)
		--boss.shotTimer;
	if (boss.inAirTimer && --boss.inAirTimer == 0)
	{
		if (boss.action == Action::KickJumping)
			setAction(Action::Kick);
		else
		{
			setAction(Action::Landing);
			animPlay(boss.body, SB_FALL);
		}
	}

	applyGravity(dt);
	++boss.actionTicks;
	updateFightAction(player);
	moveBody(dt);
	advance(boss.body);
	advance(boss.shieldFront);
	boss.shieldBack.frame = boss.shieldFront.frame;
	boss.shieldBack.ticks = boss.shieldFront.ticks;
	updateElectDrones(dt);
}

void updateDeath()
{
	if (bossDeathFinished())
	{
		if (!boss.rematch)
			gameStateDefeatBoss(MAV_SPACE, false);
		setPhase(Phase::Exit);
		return;
	}
	if (bossDeathActive())
		return;
	advance(boss.body);
	if (boss.body.frame >= 2)
		bossDeathStart(boss.x, boss.y - 20.0f, 330, 48, true, true, !boss.rematch);
}

} // namespace

unsigned randomBelow(unsigned count)
{
	s_rng = s_rng * 1664525u + 1013904223u;
	return (s_rng >> 8) % count;
}

void reset()
{
	const bool seen = boss.dialogSeen;
	boss = {};
	boss.dialogSeen = seen;
	boss.arena = { SB_SPAWN_X, SB_SPAWN_Y, SB_FLOOR_Y, SB_CEILING_Y, SB_WALL_LEFT, SB_WALL_RIGHT, 7 };
	boss.rematch = false;
	boss.hp = MAX_HP;
	boss.direction = -1;
	boss.mouth = { SB_MOUTH, 0, 0 };
	boss.shieldFront = { SB_SHIELD_FRONT, 0, 0 };
	boss.shieldBack = { SB_SHIELD_BACK, 0, 0 };
	boss.smokeAnim = vfxFindAnim("smallSmoke");
	s_rng = (u32)svcGetSystemTick();
	clearShots();
	bindShots();
}

void startRematch(const RematchArena& arena)
{
	reset();
	boss.arena = arena;
	boss.rematch = true;
	boss.dialogSeen = true;
	audioStopLoops();
	audioSetBgm(-1);
	setPhase(Phase::Warning);
}

void clearRematch()
{
	clearShots();
	boss = {};
	boss.arena = { SB_SPAWN_X, SB_SPAWN_Y, SB_FLOOR_Y, SB_CEILING_Y, SB_WALL_LEFT, SB_WALL_RIGHT, 7 };
}

bool active()
{
	return boss.phase != Phase::Dormant && boss.phase != Phase::Exit;
}

bool rematchStartedDying()
{
	return boss.rematch && boss.phase == Phase::Dying;
}

bool rematchFinished()
{
	return boss.rematch && boss.phase == Phase::Exit;
}

void overrideInput(PlayerInput& input, const Player& player)
{
	if (boss.phase == Phase::RunIn && player.hp > 0)
	{
		input = {};
		input.right = 1;
	}
	else if (locksControls())
		input = {};
}

bool locksControls()
{
	return boss.phase >= Phase::Warning && boss.phase != Phase::Fight;
}

bool warningActive()
{
	return boss.phase == Phase::Warning;
}

bool freezesWorld()
{
	return boss.phase == Phase::Warning || boss.phase == Phase::Dialogue;
}

bool newWeaponObtain()
{
	return boss.newWeapon;
}

void update(Player& player, int checkpoint, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		if (boss.phase != Phase::Dormant)
		{
			clearShots();
			setPhase(Phase::Dormant);
		}
		return;
	}
	if (boss.phase == Phase::Fight && worldFrozen)
		return;

	++boss.ticks;
	switch (boss.phase)
	{
		case Phase::Dormant:
			if (!boss.rematch && !worldFrozen && checkpoint == FINAL_CHECKPOINT && !doorActive() &&
			    player.x - SPACE_PLAYER_ORIGIN_X > SB_RUN_IN_X)
			{
				setPhase(Phase::RunIn);
				runIn(player);
			}
			break;
		case Phase::RunIn:
			if (!worldFrozen && !doorActive())
				runIn(player);
			break;
		case Phase::Warning:
			if (bossHud::updateWarning(boss.ticks))
				spawn();
			break;
		case Phase::Arrival:
		case Phase::Dialogue:
			updateArrival(dt);
			break;
		case Phase::Intro:
			updateIntro();
			break;
		case Phase::Fight:
			updateFight(player, dt);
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
	if (boss.phase != Phase::Fight || player.hp <= 0)
		return;
	damagePlayerFromElect(player);
	if (!boss.contactCooldown && collision::playerBodyOverlaps(player, bounds(SB_HURT_BOX, boss.x, boss.y)))
	{
		const int hpBefore = player.hp;
		playerDamage(&player, CONTACT_DAMAGE, boss.x);
		if (player.hp < hpBefore)
			boss.contactCooldown = CONTACT_COOLDOWN;
	}
}

void trace(BusterSweep& sweep)
{
	if (boss.phase != Phase::Fight)
		return;
	if (!(sweep.spaceBossHits & 1u))
	{
		const auto r = bounds(SB_HURT_BOX, boss.x, boss.y);
		sweep.test(r.left, r.top, r.right, r.bottom, BUSTER_SPACE_BOSS, 0, boss.protectedBody);
	}
	traceElectDrones(sweep);
}

int hp(int index)
{
	if (index == 0)
		return boss.hp;
	const int slot = index - 1;
	return slot >= 0 && slot < ELECT_COUNT && boss.elect[slot].alive && !boss.elect[slot].dying
	           ? boss.elect[slot].hp : 0;
}

int shotDamage(int index, const PlayerShot& shot)
{
	if (index > 0)
		return shot.damage;
	switch (shot.kind)
	{
		case SHOT_CHARGE1: return 3;
		case SHOT_CHARGE2: return (gameState.upgradesUnlocked & UPGRADE_BUSTER) ? 5 : 4;
		case SHOT_CHARGE_BEAM: return 5;
		case SHOT_FIRE_CHARGED:
		case SHOT_SWAMP_SHIELD:
		case SHOT_SNOW_CHARGED:
		case SHOT_DESERT_CHARGED:
		case SHOT_TRAIN_CHARGED:
		case SHOT_AIR_CHARGED:
		case SHOT_WATER_CHARGED:
			return shot.weapon == WEAPON_SNOW ? 8 : 3;
		default:
			if (shot.weapon == WEAPON_BUSTER)
				return shot.damage > 2 ? 3 : 2;
			return shot.weapon == WEAPON_SNOW ? 6 : 2;
	}
}

void hit(int index, int damage, WeaponId weapon)
{
	if (boss.phase != Phase::Fight)
		return;
	if (index > 0)
	{
		hitElectDrone(index - 1, damage);
		return;
	}
	if (boss.protectedBody || boss.invuln)
		return;

	boss.hp = boss.hp > damage ? boss.hp - damage : 0;
	boss.invuln = INVULN_TICKS;
	boss.weakHit = weapon == WEAPON_SNOW;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);

	if (!boss.hp)
	{
		clearShots();
		boss.vx = boss.vy = 0.0f;
		setProtected(false);
		setAction(Action::None);
		animPlay(boss.body, boss.onGround ? SB_DYING : SB_DYING_IN_AIR);
		audioStopLoops();
		setPhase(Phase::Dying);
		return;
	}

	if (boss.weakHit && boss.onGround)
	{
		// _special_weakness_hit() in space_boss.gd
		boss.vx = boss.vy = 0.0f;
		setAction(Action::Hurt);
		boss.inAirTimer = 0;
		boss.shotTimer = 0;
		boss.shotCount = 0;
		boss.canShakeFloor = true;
		boss.canShoot = true;
	}
}

} // namespace space::boss
