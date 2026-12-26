#include "boss_air.h"
#include "boss_air_internal.h"

#include <math.h>

#include "air_gimmicks.h"
#include "air_progression.h"
#include "air_stage.h"
#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "props.h"

namespace air::boss {

Encounter boss;

namespace {

constexpr int FINAL_CHECKPOINT = 4;
constexpr int DIALOG_DELAY = 90;
constexpr int IDLE_TICKS = 30;
constexpr int TURN_TICKS = 30;
constexpr int SPIN_TICKS = 240;
constexpr int SPIN_COOLDOWN = 480;
constexpr int FLY_COUNTDOWN = 30;
constexpr int CONTACT_DAMAGE = 4;
constexpr int CONTACT_COOLDOWN = 48;
constexpr int HITBOX_DISABLED_TICKS = 12; // BossBase modTimer, 0.2 s.
constexpr float GRAVITY = 2000.0f;
constexpr float MAX_FALL_SPEED = 3300.0f;
constexpr float JUMP_VELOCITY = -900.0f;
constexpr float FLIGHT_SPEED = 650.0f;
constexpr float FLIGHT_DISTANCE = 650.0f;
constexpr float HEIGHT_LIMIT = 1000.0f;
constexpr float WIND_PUSH_SPEED = 183.0f;
constexpr WalkerBody BODY = { AB_BODY.halfW, (int)(2 * AB_BODY.halfH), AB_BODY.y + AB_BODY.halfH, 0.0f };
// air_boss.gd changes enemySound12's pitch for each combination of altitude and side.
constexpr SfxId FLY_SOUNDS[] = { SFX_AIR_BOSS_FLY_LOW_RIGHT, SFX_AIR_BOSS_FLY_LOW_LEFT,
                                SFX_AIR_BOSS_FLY_HIGH_RIGHT, SFX_AIR_BOSS_FLY_HIGH_LEFT };

float floorOrigin()
{
	return boss.arena.floorY - AB_BODY.y - AB_BODY.halfH;
}

uint32_t rng;

unsigned randomBelow(unsigned count)
{
	rng = rng * 1664525u + 1013904223u;
	return (rng >> 8) % count;
}

void enter(Phase phase)
{
	boss.phase = phase;
	boss.ticks = 0;
}

void act(Action action)
{
	boss.action = action;
	boss.actionTicks = 0;
}

void fall(float dt, float gravity = GRAVITY)
{
	enemyMoveWalker(boss.x, boss.y, boss.vy, boss.grounded, boss.direction, 0.0f, dt, BODY,
	                false, false, gravity, MAX_FALL_SPEED);
}

void spawn()
{
	boss.x = boss.arena.spawnX;
	boss.y = boss.arena.spawnY;
	boss.body = { AB_FALLING, 0, 0 };
	enter(Phase::Arrival);
	if (!boss.rematch)
		air::gimmicks::dropPlatforms();
	if (!boss.dialogSeen && !boss.rematch)
		audioSetBgm(9); // PreBossBattleSong.
}

void arrivalPose()
{
	if (boss.body.id == AB_LANDING && boss.body.frame == 4)
		animPlay(boss.body, AB_IDLE);
	advance(boss.body);
}

void arrive(float dt)
{
	if (!boss.grounded)
	{
		fall(dt);
		if (boss.grounded)
		{
			boss.body = { AB_LANDING, 1, 0 };
			cameraShake(4.0f);
			audioPlaySfx(SFX_AIR_BOSS_LAND);
		}
	}
	arrivalPose();
	if (boss.ticks < DIALOG_DELAY || !boss.grounded)
		return;
	if (boss.dialogSeen)
	{
		audioSetBgm(-1);
		enter(Phase::Intro);
		return;
	}
	dialogStart(airBossDialog, sizeof(airBossDialog) / sizeof(*airBossDialog));
	enter(Phase::Dialogue);
}

void intro()
{
	if (boss.body.id == AB_INTRO && boss.body.frame == 7)
		animPlay(boss.body, AB_IDLE);
	advance(boss.body);
	if (bossHud::updateBarFill(boss.ticks, MAX_HP, boss.bar, boss.arena.bgmTrack))
		enter(Phase::Fight);
}

void enterAirIdle(const Player& player)
{
	const float target = player.x - AIR_PLAYER_ORIGIN_X + 14.0f;
	boss.x = target > boss.arena.spawnX + 10.0f ? boss.arena.spawnX : fmaxf(target, boss.arena.spawnX - 255.0f);
	boss.vy = 0.0f;
	boss.grounded = false;
	act(Action::IdleInAir);
}

void chooseGroundAction()
{
	// first_action in air_boss.tscn. The weighted list removes only one copy of the previous action.
	if (boss.previous == Action::Idle)
	{
		act(Action::HighSwing);
		boss.previous = boss.action;
		return;
	}
	constexpr Action choices[] = {
		Action::HighSwing, Action::HighSwing, Action::StartSpin, Action::StartJump, Action::StartJump
	};
	Action available[sizeof(choices) / sizeof(*choices)];
	unsigned count = 0;
	bool skippedPrevious = false;
	for (Action choice : choices)
	{
		if (choice == Action::StartSpin && boss.spinCooldown)
			continue;
		if (!skippedPrevious && choice == boss.previous)
		{
			skippedPrevious = true;
			continue;
		}
		available[count++] = choice;
	}
	act(available[randomBelow(count)]);
	boss.previous = boss.action;
	if (boss.action == Action::StartSpin)
		boss.spinCooldown = SPIN_COOLDOWN;
}

void updateFacing(const Player& player)
{
	const float dx = player.x - AIR_PLAYER_ORIGIN_X - boss.x;
	if (boss.turnTicks && --boss.turnTicks == 0 && dx * boss.direction < 0.0f)
		boss.direction = -boss.direction;
	if (boss.action == Action::Idle && !boss.turnTicks && dx * boss.direction < 0.0f)
		boss.turnTicks = TURN_TICKS;
}

void idle()
{
	animPlay(boss.body, AB_IDLE);
	if (boss.actionTicks >= IDLE_TICKS && boss.grounded)
		chooseGroundAction();
}

bool firstTickOfFrame(int frame)
{
	return boss.body.frame == frame && boss.body.ticks < AB_TICK_UNITS;
}

void swing(bool high)
{
	animPlay(boss.body, high ? AB_HIGH_SWING : AB_LOW_SWING);
	if (firstTickOfFrame(high ? 4 : 6))
		swordSwing(high);
	if (boss.body.frame == (high ? 7 : 9))
		act(high ? Action::LowSwing : Action::Idle);
}

void spinSmoke()
{
	constexpr int FIRST_SMOKE = 36, SMOKE_DELAY = 12;
	const int tick = boss.actionTicks % FIRST_SMOKE;
	if (boss.smokeAnim < 0 || boss.actionTicks < FIRST_SMOKE || (tick != 0 && tick != SMOKE_DELAY))
		return;
	struct Puff { int x, speed; };
	constexpr Puff first[] = { { 70, 120 }, { 120, 110 }, { 170, 94 }, { 245, 105 }, { 295, 125 } };
	constexpr Puff second[] = { { 75, 180 }, { 125, 165 }, { 200, 210 }, { 250, 190 } };
	const Puff* puffs = tick == 0 ? first : second;
	const int count = tick == 0 ? 5 : 4;
	for (int i = 0; i < count; ++i)
	{
		const Puff& p = puffs[i];
		vfxSpawn(boss.smokeAnim, boss.x + p.x * boss.direction, boss.y + 29.0f,
		         p.speed * boss.direction, 0.0f, boss.direction > 0, vfxAnimLength(boss.smokeAnim));
	}
}

void startSpin()
{
	animPlay(boss.body, AB_START_SPIN);
	if (boss.body.frame == 10)
	{
		act(Action::Spin);
		audioPlaySfx(SFX_AIR_BOSS_WIND);
	}
}

void startJump(float dt)
{
	animPlay(boss.body, AB_START_JUMP);
	if (boss.body.frame < 3)
		return;
	act(Action::Rise);
	audioPlaySfx(SFX_AIR_BOSS_LEAP);
	boss.vy += (JUMP_VELOCITY - boss.vy) * 0.8f;
	fall(dt, 0.0f);
}

void rise(const Player& player, float dt)
{
	animPlay(boss.body, AB_IN_AIR_JUMP);
	boss.vy += (JUMP_VELOCITY - boss.vy) * 0.8f;
	fall(dt, 0.0f);
	if (floorOrigin() - boss.y > HEIGHT_LIMIT)
		enterAirIdle(player);
}

void chooseAirAction()
{
	const bool land = boss.previous == Action::StartFly ||
	                  (boss.previous != Action::Land && randomBelow(2) == 0);
	act(land ? Action::Land : Action::StartFly);
	boss.previous = boss.action;
	if (land)
	{
		boss.flyingHurtbox = false;
		boss.beam = Beam::Landing;
		boss.beamTicks = 0;
	}
}

void land(const Player& player, float dt)
{
	fall(dt);
	if (!boss.grounded && floorOrigin() - boss.y > 50.0f)
	{
		animPlay(boss.body, AB_FALLING);
		return;
	}
	animPlay(boss.body, AB_LANDING);
	if (boss.grounded && boss.body.frame == 0)
		boss.body = { AB_LANDING, 1, 0 };
	if (firstTickOfFrame(1))
	{
		landAttack(player);
		audioPlaySfx(SFX_HEAVY_MACHINE);
		cameraShake(4.0f);
	}
	if (boss.body.frame == 4)
		act(Action::Idle);
}

void startFly()
{
	const unsigned course = randomBelow(4);
	const bool fromRight = course % 2 == 0;
	boss.x = boss.arena.spawnX + (fromRight ? 200.0f : -500.0f);
	boss.y = floorOrigin() + (course < 2 ? 15.0f : -10.0f);
	boss.direction = fromRight ? -1 : 1;
	boss.flyingHurtbox = true;
	boss.beam = Beam::Flying;
	boss.beamTicks = 0;
	animPlay(boss.body, AB_FLYING);
	audioPlaySfx(FLY_SOUNDS[course]);
	act(Action::WaitForFly);
}

void fly(const Player& player, float dt)
{
	boss.x += FLIGHT_SPEED * boss.direction * dt;
	if (boss.actionTicks % 3 == 0 && enemyNearView(boss.x, boss.y, 20.0f))
		vfxSpawnParticle(boss.x - 10.0f * boss.direction, boss.y + 6.0f,
		                 -150.0f * boss.direction, 0.0f, 0.0f, 0.18f,
		                 C2D_Color32(216, 250, 255, 155), C2D_Color32(216, 250, 255, 0));
	if (fabsf(boss.x - boss.flyStartX) > FLIGHT_DISTANCE)
	{
		boss.y = floorOrigin() - HEIGHT_LIMIT;
		enterAirIdle(player);
	}
}

void fight(const Player& player, float dt)
{
	if (boss.invuln)
		--boss.invuln;
	if (boss.contactCooldown)
		--boss.contactCooldown;
	if (boss.spinCooldown)
		--boss.spinCooldown;
	if (boss.beam != Beam::None && ++boss.beamTicks >= BEAM_HIDDEN_TICK)
		boss.beam = Beam::None;
	updateFacing(player);
	++boss.actionTicks;
	switch (boss.action)
	{
		case Action::Idle: idle(); break;
		case Action::HighSwing: swing(true); break;
		case Action::LowSwing: swing(false); break;
		case Action::StartSpin: startSpin(); break;
		case Action::Spin:
			animPlay(boss.body, AB_SPIN);
			spinSmoke();
			if (boss.actionTicks >= SPIN_TICKS)
				act(Action::EndSpin);
			break;
		case Action::EndSpin:
			animPlay(boss.body, AB_END_SPIN);
			if (boss.body.frame == 8)
				act(Action::Idle);
			break;
		case Action::StartJump: startJump(dt); break;
		case Action::Rise: rise(player, dt); break;
		case Action::IdleInAir: chooseAirAction(); break;
		case Action::Land: land(player, dt); break;
		case Action::StartFly: startFly(); break;
		case Action::WaitForFly:
			if (boss.actionTicks >= FLY_COUNTDOWN)
			{
				boss.flyStartX = boss.x;
				act(Action::Fly);
			}
			break;
		case Action::Fly: fly(player, dt); break;
	}
	advance(boss.body);
}

void runIn(const Player& player)
{
	const float x = player.x - AIR_PLAYER_ORIGIN_X;
	if (gameStateBossDefeated(MAV_AIR))
	{
		if (x >= AB_EXIT_X && player.onGround)
		{
			enter(Phase::Exit);
			audioStopLoops();
			bossDeathStartExitTeleport();
		}
		return;
	}
	if (x >= AB_WARNING_X)
	{
		boss.newWeapon = true;
		air::closeArena();
		air::startBossPlatform();
		audioSetBgm(-1);
		audioPlaySfx(SFX_AIR_JET_START);
		enter(Phase::Warning);
	}
}

void updateDeath()
{
	if (bossDeathFinished())
	{
		if (!boss.rematch)
			gameStateDefeatBoss(MAV_AIR, false);
		enter(Phase::Exit);
		return;
	}
	if (bossDeathActive())
		return;
	advance(boss.body);
	if (firstTickOfFrame(1))
	{
		vfxSpawnDebris(AB_SWORD_LEFT_RECT, boss.x - 26.0f, boss.y + 9.0f, -1, DEBRIS_AIR_BOSS);
		vfxSpawnDebris(AB_SWORD_RIGHT_RECT, boss.x + 26.0f, boss.y + 9.0f, 1, DEBRIS_AIR_BOSS);
	}
	if (boss.body.frame == 2)
		bossDeathStart(boss.x, boss.y, 330, 48, true, true, !boss.rematch);
}

collision::Rect bounds(const AirBossBox& box, float localX)
{
	const float x = boss.x + localX;
	const float y = boss.y + box.y;
	return { x - box.halfW, y - box.halfH, x + box.halfW, y + box.halfH };
}

collision::Rect hurtBounds()
{
	const AirBossBox& box = boss.flyingHurtbox ? AB_FLYING_HURT : AB_HURT;
	return bounds(box, box.x);
}

} // namespace

void reset()
{
	clearShots();
	bindShots();
	const bool dialogSeen = boss.dialogSeen;
	boss = {};
	boss.arena = { AB_SPAWN_X, AB_SPAWN_Y, AB_FLOOR_Y, 7 };
	boss.dialogSeen = dialogSeen;
	boss.hp = MAX_HP;
	boss.direction = AB_BODY_POSE.flip ? 1 : -1;
	boss.mouth = { AB_MOUTH, 0, 0 };
	boss.smokeAnim = vfxFindAnim("dashSmoke");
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
	enemyShotsBindExtra(SHOT_AIR_SWORD, nullptr, 0);
	boss = {};
	boss.arena = { AB_SPAWN_X, AB_SPAWN_Y, AB_FLOOR_Y, 7 };
}

bool rematchSpawned() { return boss.rematch && boss.phase >= Phase::Arrival && boss.phase < Phase::Dying; }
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

bool locksControls() { return boss.phase >= Phase::Warning && boss.phase != Phase::Fight; }
bool warningActive() { return boss.phase == Phase::Warning; }
bool freezesWorld() { return warningActive() || boss.phase == Phase::Dialogue; }
bool newWeaponObtain() { return boss.newWeapon; }

void updateDialogue()
{
	if (boss.phase != Phase::Dialogue)
		return;
	if (dialogSpeakerTalking(DLG_SKYBLADE))
	{
		boss.body = { boss.body.id, 0, 0 };
		advance(boss.mouth);
		return;
	}
	boss.mouth = { AB_MOUTH, 0, 0 };
	arrivalPose();
}

void update(Player& player, int checkpoint, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		clearShots();
		boss.windDirection = 0;
		enter(Phase::Dormant);
		return;
	}
	++boss.ticks;
	switch (boss.phase)
	{
		case Phase::Dormant:
			if (!boss.rematch && !worldFrozen && checkpoint == FINAL_CHECKPOINT && player.x - AIR_PLAYER_ORIGIN_X > AB_RUN_IN_X)
			{
				if (player.x - AIR_PLAYER_ORIGIN_X < AB_WARNING_X)
				{
					air::enterArena();
					enter(Phase::RunIn);
				}
				else
					runIn(player);
			}
			break;
		case Phase::RunIn:
			if (!worldFrozen)
				runIn(player);
			break;
		case Phase::Warning:
			if (bossHud::updateWarning(boss.ticks))
				spawn();
			break;
		case Phase::Arrival: arrive(dt); break;
		case Phase::Dialogue:
			if (dialogFinished())
			{
				boss.dialogSeen = true;
				animPlay(boss.body, AB_INTRO);
				audioSetBgm(-1);
				enter(Phase::Intro);
			}
			break;
		case Phase::Intro: intro(); break;
		case Phase::Fight:
			if (!worldFrozen)
				fight(player, dt);
			break;
		case Phase::Dying: updateDeath(); break;
		case Phase::Exit: break;
	}
}

void damagePlayer(Player& player)
{
	if (boss.phase != Phase::Fight || player.hp <= 0 || boss.contactCooldown)
		return;
	if (!boss.flyingHurtbox && boss.invuln > INVULN_TICKS - HITBOX_DISABLED_TICKS)
		return;
	if (collision::playerBodyOverlaps(player, hurtBounds()))
	{
		const int previousHp = player.hp;
		playerDamage(&player, CONTACT_DAMAGE, boss.x);
		if (player.hp < previousHp)
			boss.contactCooldown = CONTACT_COOLDOWN;
	}
}

void pushPlayer(Player& player, float dt)
{
	if (boss.phase != Phase::Fight || player.hp <= 0)
		return;
	if (boss.windDirection && !windActive())
		boss.windDirection = 0;
	int direction = boss.windDirection;
	if (boss.action == Action::Spin)
		direction = (player.x - AIR_PLAYER_ORIGIN_X - boss.x) * boss.direction > 0.0f ? boss.direction : 0;
	if (!direction)
		return;

	const collision::Rect body = collision::playerRect(player);
	const float edge = direction > 0 ? body.right : body.left;
	const float target = edge + direction * WIND_PUSH_SPEED * dt;
	const int start = direction > 0 ? (int)ceilf(edge) : (int)floorf(edge) - 1;
	const int end = direction > 0 ? (int)ceilf(target) : (int)floorf(target) - 1;
	for (int column = start; column != end; column += direction)
	{
		if (worldColumnSolid(column, (int)floorf(body.top), (int)ceilf(body.bottom)))
		{
			player.x += (direction > 0 ? column : column + 1) - edge;
			return;
		}
	}
	player.x += target - edge;
}

void trace(BusterSweep& sweep)
{
	if (boss.phase != Phase::Fight || sweep.airBossHit)
		return;
	if (boss.action == Action::Spin)
	{
		const collision::Rect guard = bounds(AB_GUARD, fabsf(AB_GUARD.x) * boss.direction);
		sweep.test(guard.left, guard.top, guard.right, guard.bottom, BUSTER_AIR_BOSS, 0, true);
	}
	if (!boss.flyingHurtbox && boss.invuln > INVULN_TICKS - HITBOX_DISABLED_TICKS)
		return;
	const collision::Rect hurt = hurtBounds();
	sweep.test(hurt.left, hurt.top, hurt.right, hurt.bottom, BUSTER_AIR_BOSS, 0, boss.invuln > 0);
}

int hp(int) { return boss.hp; }

int shotDamage(int, const PlayerShot& shot)
{
	switch (shot.kind)
	{
		case SHOT_CHARGE1: return 3;
		case SHOT_CHARGE2: return (gameState.upgradesUnlocked & UPGRADE_BUSTER) ? 5 : 4;
		case SHOT_FIRE_CHARGED: case SHOT_SWAMP_SHIELD: case SHOT_SNOW_CHARGED:
		case SHOT_DESERT_CHARGED: case SHOT_TRAIN_CHARGED:
			return shot.weapon == WEAPON_SPACE ? 8 : 3;
		default:
			if (shot.weapon == WEAPON_BUSTER)
				return shot.damage > 2 ? 3 : 2; // BossBase's dash lemon adds 1.
			return shot.weapon == WEAPON_SPACE ? 6 : 2;
	}
}

void hit(int, int damage, WeaponId weapon)
{
	if (boss.phase != Phase::Fight || boss.invuln)
		return;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);
	boss.hp = boss.hp > damage ? boss.hp - damage : 0;
	boss.invuln = INVULN_TICKS;
	boss.weakness = weapon == WEAPON_SPACE;
	if (!boss.hp)
	{
		clearShots();
		boss.windDirection = 0;
		boss.beam = Beam::None;
		boss.vy = 0.0f;
		animPlay(boss.body, AB_DYING);
		audioStopLoops();
		enter(Phase::Dying);
	}
}

} // namespace air::boss
