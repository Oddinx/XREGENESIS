#include "boss_water.h"
#include "boss_water_internal.h"

#include <cmath>

#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "game_state.h"
#include "props.h"
#include "water_progression.h"
#include "water_stage.h"

namespace water::boss {

Encounter boss;

namespace {

constexpr int FINAL_CHECKPOINT = 4;
constexpr int IDLE_TICKS = 6;
constexpr int IDLE_HOVER_TICKS = 18;
constexpr int SLAM_TICKS = 60;
constexpr int PINK_FLASH_TICKS = 9;
constexpr int VOLLEY_INTERVAL = 6;
constexpr int CONTACT_DAMAGE = 4;
constexpr int CONTACT_COOLDOWN = 48;
constexpr float DASH_SPEED = 380.0f;
constexpr float HOVER_SPEED = 40.0f;
constexpr float DIVE_SPEED = 500.0f;
constexpr float PLATFORM_GAP = 194.0f;
constexpr float PLATFORM_STEP = 112.0f;
constexpr float HOVER_RANGE = 25.0f;
constexpr float ARRIVE_RADIUS = 20.0f;

u32 rng;

float platformX(int platform)
{
	return boss.arena.spawnX + (platform >= 4 ? PLATFORM_GAP : 0.0f);
}

float platformY(int platform)
{
	return boss.arena.platform1TopY + (1 - platform % 4) * PLATFORM_STEP - WB_FEET_Y;
}

RematchArena defaultArena()
{
	RematchArena a = {
		WB_SPAWN_X, WB_SPAWN_Y, WB_FLOOR_Y, WB_SPAWN_Y + WB_PLATFORM_TOP_OFFSET, 7, {}
	};
	for (int i = 0; i < 3; ++i)
	{
		const auto& e = waterBossSlamEmitters[i];
		a.slamEmitters[i] = { e.x, e.y, e.halfW, e.halfH, e.gravity, e.lifetime, e.amount };
	}
	return a;
}

void phase(Phase next)
{
	boss.phase = next;
	boss.ticks = 0;
}

void act(Action action, WaterBossClip clip)
{
	boss.action = action;
	boss.actionTicks = 0;
	animPlay(boss.body, clip);
}

void faceArena()
{
	boss.direction = boss.platform < 4 ? 1 : -1;
}

void startDash(int target)
{
	boss.nextPlatform = target;
	act(Action::PreDash, WB_PRE_DASH);
}

void spawn()
{
	// Godot stores spawnPos at platform 1, then places the body on platform 3 in _ready().
	boss.platform = 3;
	boss.x = boss.arena.spawnX;
	boss.y = platformY(boss.platform);
	faceArena();
	startDash(6);
	if (!boss.dialogSeen && !boss.rematch)
		audioSetBgm(9);
	phase(Phase::Arrival);
}

void easeTowards(float x, float y, float dt)
{
	const float dx = x - boss.x, dy = y - boss.y;
	const float length = std::sqrt(dx * dx + dy * dy);
	const float speed = length > 0.0f ? DASH_SPEED / length : 0.0f;
	boss.vx += (dx * speed - boss.vx) * dt * 3.0f;
	boss.vy += (dy * speed - boss.vy) * dt * 3.0f;
}

void dashBubbles()
{
	if (boss.actionTicks % 5 == 0 && enemyNearView(boss.x, boss.y, 20.0f))
		vfxSpawnParticle(boss.x - 12.0f * boss.direction, boss.y - 12.0f,
		                 -34.0f * boss.direction, -55.0f, -20.0f, 0.65f, 0, 0,
		                 VfxParticleStyle::WaterBubble, { 0.6f, 1.0f });
}

void moveToPlatform(float dt)
{
	const float x = platformX(boss.nextPlatform), y = platformY(boss.nextPlatform);
	const float dx = x - boss.x, dy = y - boss.y;
	if (dx * dx + dy * dy < ARRIVE_RADIUS * ARRIVE_RADIUS ||
	    (boss.action == Action::ReturnToPlatform && dx * boss.direction <= 0.0f))
	{
		boss.x = x;
		boss.y = y;
		boss.vx = boss.vy = 0.0f;
		boss.platform = boss.nextPlatform;
		act(Action::EndDash, WB_END_DASH);
		return;
	}
	if (boss.action == Action::ReturnToPlatform)
		boss.vx += (DASH_SPEED * boss.direction - boss.vx) * 0.5f;
	else
		easeTowards(x, y - 7.0f, dt);
	dashBubbles();
}

void updateDash(float dt, bool arrival)
{
	switch (boss.action)
	{
		case Action::PreDash:
			if (boss.body.frame == 3)
			{
				act(Action::Dash, WB_DASH);
				playDashSound();
			}
			break;
		case Action::Dash:
		case Action::ReturnToPlatform:
			moveToPlatform(dt);
			break;
		case Action::EndDash:
			if (boss.body.frame != 1)
				break;
			faceArena();
			if (arrival && boss.platform == 6)
				startDash(1);
			else
			{
				act(Action::Idle, WB_IDLE);
				boss.arrivalDone = arrival;
			}
			break;
		default: break;
	}
}

int nextDashPlatform()
{
	if (!boss.firstDash)
	{
		boss.firstDash = true;
		return boss.platform < 4 ? (boss.platform == 0 ? 4 : boss.platform + 3) :
		       (boss.platform <= 5 ? 0 : boss.platform - 5);
	}
	constexpr int first[] = {4, 4, 5, 6, 0, 0, 1, 2};
	constexpr int count[] = {2, 3, 3, 2, 2, 3, 3, 2};
	return first[boss.platform] + randomBelow(count[boss.platform]);
}

Action chooseAction(const Action* choices, int count)
{
	Action allowed[7];
	int size = 0;
	bool removed = false;
	for (int i = 0; i < count; ++i)
	{
		if (!removed && choices[i] == boss.previous)
			removed = true;
		else
			allowed[size++] = choices[i];
	}
	boss.previous = allowed[randomBelow(size)];
	return boss.previous;
}

void idle(const Player& player)
{
	if (boss.actionTicks < IDLE_TICKS)
		return;
	// first_action is consumed by the first idle timeout in water_boss.tscn.
	if (boss.previous == Action::None)
	{
		boss.previous = Action::PreDash;
		startDash(nextDashPlatform());
		return;
	}
	constexpr Action options[] = { Action::PreDash, Action::PreDash, Action::PreDash, Action::Stomp,
	                               Action::StandingShot, Action::StandingShot, Action::PreHover };
	const int count = boss.platform % 4 == 0 ? 6 : 7;
	switch (chooseAction(options, count))
	{
		case Action::PreDash: startDash(nextDashPlatform()); break;
		case Action::Stomp: act(Action::Stomp, WB_STOMP); break;
		case Action::StandingShot:
			if ((player.x - WATER_PLAYER_ORIGIN_X + 10.0f - boss.x) * boss.direction < 0.0f)
				boss.direction = -boss.direction;
			act(Action::StandingShot, WB_STANDING_SHOT);
			break;
		case Action::PreHover: act(Action::PreHover, WB_PRE_DASH); break;
		default: break;
	}
}

void moveToHover(float dt)
{
	const float target = boss.arena.spawnX + (boss.direction > 0 ? 85.0f : 110.0f);
	if ((boss.x - target) * boss.direction < 0.0f)
	{
		easeTowards(boss.arena.spawnX + 95.0f, boss.y - 7.0f, dt);
		return;
	}
	boss.vx = boss.vy = 0.0f;
	boss.hoverCenter = boss.y;
	act(Action::Hover, WB_HOVER);
}

void hover()
{
	if (boss.y <= boss.hoverCenter - HOVER_RANGE + 5.0f)
		boss.hoverUp = false;
	else if (boss.y >= boss.hoverCenter + HOVER_RANGE - 5.0f)
		boss.hoverUp = true;
	boss.vy += ((boss.hoverUp ? -HOVER_SPEED : HOVER_SPEED) - boss.vy) * 0.5f;
	if (boss.actionTicks < IDLE_HOVER_TICKS)
		return;
	constexpr Action options[] = { Action::StartSlam, Action::Shoot };
	if (chooseAction(options, 2) == Action::StartSlam)
	{
		act(Action::StartSlam, WB_START_SLAM);
		playDashSound();
	}
	else
	{
		act(Action::Shoot, WB_HOVER_ATTACK);
		boss.vy = 0.0f;
		spawnVolley(0);
		boss.volley = 1;
	}
}

void shoot()
{
	if (boss.volley == VOLLEY_PAIRS)
		act(Action::Hover, WB_HOVER);
	else if (boss.actionTicks % VOLLEY_INTERVAL == 0)
		spawnVolley(boss.volley++);
}

void dive(float dt)
{
	boss.vy += (DIVE_SPEED - boss.vy) * 0.5f;
	if (boss.y + boss.vy * dt < boss.arena.floorY - WB_FEET_Y)
		return;
	boss.y = boss.arena.floorY - WB_FEET_Y;
	boss.vy = 0.0f;
	boss.pinkFlash = false;
	boss.slamParticleTicks = 1;
	boss.slamParticleSeed = boss.pinkFlashClock;
	act(Action::Slam, WB_SLAM);
	spawnSlam();
	cameraShake(6.0f);
}

bool enteredFrame(int frame)
{
	return boss.body.frame == frame && boss.body.ticks < WB_TICK_UNITS;
}

void updateFightAction(const Player& player, float dt)
{
	switch (boss.action)
	{
		case Action::Idle: idle(player); break;
		case Action::PreDash: case Action::Dash: case Action::EndDash: case Action::ReturnToPlatform:
			updateDash(dt, false);
			break;
		case Action::Stomp:
			if (enteredFrame(3) || enteredFrame(8) || enteredFrame(13))
				spawnStomp(boss.body.frame == 3, boss.body.frame == 13);
			if (boss.body.frame == 15)
				act(Action::Idle, WB_IDLE);
			break;
		case Action::StandingShot:
			if (enteredFrame(2))
				spawnStandingShot(player);
			if (boss.body.frame == 4)
			{
				faceArena();
				act(Action::Idle, WB_IDLE);
			}
			break;
		case Action::PreHover:
			if (boss.body.frame == 3)
			{
				act(Action::MoveToHover, WB_DASH);
				playDashSound();
			}
			break;
		case Action::MoveToHover: moveToHover(dt); break;
		case Action::Hover: hover(); break;
		case Action::Shoot: shoot(); break;
		case Action::StartSlam:
			if (boss.body.frame == 4)
				act(Action::Dive, WB_SLAM);
			break;
		case Action::Dive: dive(dt); break;
		case Action::Slam:
			if (boss.actionTicks >= SLAM_TICKS)
			{
				boss.nextPlatform = boss.direction > 0 ? 4 : 0;
				act(Action::ReturnToPlatform, WB_DASH);
				playDashSound();
			}
			break;
		default: break;
	}
}

void updateArrival(float dt)
{
	++boss.pinkFlashClock;
	if (!boss.arrivalDone)
	{
		++boss.actionTicks;
		updateDash(dt, true);
		boss.x += boss.vx * dt;
		boss.y += boss.vy * dt;
	}
	const bool speaking = boss.phase == Phase::Dialogue && dialogSpeakerTalking(DLG_HYDRO);
	if (speaking)
		advance(boss.mouth);
	else
	{
		boss.mouth = { WB_MOUTH, 0, 0 };
		advance(boss.body);
	}
	if (!boss.dialogSeen && boss.phase == Phase::Arrival && boss.arrivalDone && boss.ticks >= WB_DIALOG_DELAY_TICKS)
	{
		dialogStart(waterBossDialog, sizeof(waterBossDialog) / sizeof(*waterBossDialog));
		phase(Phase::Dialogue);
	}
	if (boss.phase == Phase::Dialogue && dialogFinished())
	{
		boss.dialogSeen = true;
		phase(Phase::Arrival);
	}
	if (boss.arrivalDone && boss.dialogSeen)
	{
		audioSetBgm(-1);
		animPlay(boss.body, WB_INTRO);
		phase(Phase::Intro);
	}
}

void updateIntro()
{
	++boss.pinkFlashClock;
	if (boss.body.id == WB_INTRO && boss.body.frame >= 8)
		animPlay(boss.body, WB_IDLE);
	advance(boss.body);
	if (bossHud::updateBarFill(boss.ticks, MAX_HP, boss.shownHp, boss.arena.bgmTrack))
	{
		act(Action::Idle, WB_IDLE);
		phase(Phase::Fight);
	}
}

void updateSlamParticles()
{
	if (boss.slamParticleTicks && ++boss.slamParticleTicks > WB_SLAM_PARTICLE_TOTAL_TICKS)
		boss.slamParticleTicks = 0;
}

bool doorActive()
{
	int direction;
	bool walking;
	return waterstage::doorActive(&direction, &walking);
}

void enterArena(Player& player)
{
	if (!player.onGround || doorActive())
		return;
	audioStopLoops();
	audioSetBgm(-1);
	if (gameStateBossDefeated(MAV_WATER))
	{
		phase(Phase::Exit);
		bossDeathStartExitTeleport();
		return;
	}
	player.facing = -1;
	boss.newWeapon = true;
	phase(Phase::Warning);
}

} // namespace

unsigned randomBelow(unsigned count)
{
	rng = rng * 1664525u + 1013904223u;
	return (rng >> 8) % count;
}

bool slamWallsActive() { return boss.action == Action::Slam && boss.pinkFlash; }

void reset()
{
	const bool seen = boss.dialogSeen;
	boss = {};
	boss.arena = defaultArena();
	boss.dialogSeen = seen;
	boss.hp = MAX_HP;
	boss.hoverUp = true;
	boss.mouth = { WB_MOUTH, 0, 0 };
	boss.slam = { WB_SLAM_FX, 0, 0 };
	boss.slamParticle = { WB_SLAM_PARTICLE, 0, 0 };
	rng = (u32)svcGetSystemTick();
	clearShots();
	bindShots();
}

void startRematch(const RematchArena& arena)
{
	bossDeathReset();
	enemyShotsReset(MAX_WATER_ENEMY_SHOTS);
	reset();
	boss.arena = arena;
	boss.rematch = true;
	boss.dialogSeen = true;
	audioStopLoops();
	audioSetBgm(-1);
	phase(Phase::Warning);
}

void clearRematch()
{
	audioStopLoops();
	clearShots();
	enemyShotsBindExtra(SHOT_WATER_BOSS_ORB, nullptr, 0);
	enemyShotsReset(MAX_ENEMY_SHOTS);
	boss = {};
	boss.arena = defaultArena();
}

bool warningActive() { return boss.phase == Phase::Warning; }
bool rematchStartedDying() { return boss.rematch && boss.phase == Phase::Dying; }
bool rematchFinished() { return boss.rematch && boss.phase == Phase::Exit; }

void overrideInput(PlayerInput& input, const Player&)
{
	if (locksControls())
		input = {};
}

bool locksControls() { return boss.phase != Phase::Dormant && boss.phase != Phase::Fight; }
bool freezesWorld() { return boss.phase == Phase::Warning || boss.phase == Phase::Dialogue; }
bool newWeaponObtain() { return boss.newWeapon; }

void update(Player& player, int checkpoint, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		if (boss.phase != Phase::Dormant)
		{
			clearShots();
			phase(Phase::Dormant);
		}
		return;
	}
	if (boss.phase == Phase::Fight && worldFrozen)
		return;
	++boss.ticks;
	if (boss.phase >= Phase::Arrival && boss.phase <= Phase::Dying)
	{
		// Godot's hidden slamFX and the emitters' shared AnimatedTexture both autoplay.
		advance(boss.slam);
		advance(boss.slamParticle);
	}
	switch (boss.phase)
	{
		case Phase::Dormant:
			if (!boss.rematch && !worldFrozen && checkpoint == FINAL_CHECKPOINT && player.y > WB_ENTRY_Y && !doorActive())
			{
				phase(Phase::WaitingForGround);
				enterArena(player);
			}
			break;
		case Phase::WaitingForGround: enterArena(player); break;
		case Phase::Warning:
			if (bossHud::updateWarning(boss.ticks))
				spawn();
			break;
		case Phase::Arrival: case Phase::Dialogue: updateArrival(dt); break;
		case Phase::Intro: updateIntro(); break;
		case Phase::Fight:
			if (boss.invuln)
				--boss.invuln;
			if (boss.contactCooldown)
				--boss.contactCooldown;
			updateSlamParticles();
			++boss.actionTicks;
			updateFightAction(player, dt);
			// flashPinkTimer autostarts at spawn and only toggles while the slam timer runs.
			if (++boss.pinkFlashClock % PINK_FLASH_TICKS == 0 && boss.action == Action::Slam)
				boss.pinkFlash = !boss.pinkFlash;
			boss.x += boss.vx * dt;
			boss.y += boss.vy * dt;
			advance(boss.body);
			break;
		case Phase::Dying:
			advance(boss.body);
			updateSlamParticles();
			if (bossDeathFinished())
			{
				if (!boss.rematch)
					gameStateDefeatBoss(MAV_WATER, false);
				phase(Phase::Exit);
			}
			break;
		case Phase::Exit: break;
	}
}

void damagePlayer(Player& player)
{
	if (boss.phase != Phase::Fight || player.hp <= 0)
		return;
	if (slamWallsActive())
	{
		// WallDamage/CollisionPolygon2D, split into the two walls and the central floor.
		constexpr collision::Rect hazards[] = {
			{ -220.0f, -288.0f, -108.0f, 158.0f }, { 300.0f, -288.0f, 421.0f, 157.0f },
			{ -19.0f, 109.0f, 210.0f, 157.0f }, { -108.0f, 142.0f, -19.0f, 157.0f },
			{ 210.0f, 142.0f, 300.0f, 157.0f },
		};
		for (const auto& h : hazards)
			if (collision::playerBodyOverlaps(player, { boss.arena.spawnX + h.left, boss.arena.spawnY + h.top,
			                                          boss.arena.spawnX + h.right, boss.arena.spawnY + h.bottom }))
			{
				playerDamage(&player, 7, boss.arena.spawnX + (h.left + h.right) * 0.5f);
				break;
			}
	}
	if (!boss.contactCooldown && collision::playerBodyOverlaps(player, bounds(WB_HURT, boss.x, boss.y)))
	{
		const int hpBefore = player.hp;
		playerDamage(&player, CONTACT_DAMAGE, boss.x);
		if (player.hp < hpBefore)
			boss.contactCooldown = CONTACT_COOLDOWN;
	}
}

void trace(BusterSweep& sweep)
{
	if (boss.phase != Phase::Fight || sweep.waterBossHit)
		return;
	const auto r = bounds(WB_HURT, boss.x, boss.y);
	sweep.test(r.left, r.top, r.right, r.bottom, BUSTER_WATER_BOSS, 0, false);
}

int hp(int) { return boss.hp; }

int shotDamage(int, const PlayerShot& shot)
{
	switch (shot.kind)
	{
		case SHOT_CHARGE1: return 3;
		case SHOT_CHARGE2: return gameState.upgradesUnlocked & UPGRADE_BUSTER ? 5 : 4;
		case SHOT_CHARGE_BEAM: return 5;
		case SHOT_FIRE_CHARGED: case SHOT_SWAMP_SHIELD: case SHOT_SNOW_CHARGED:
		case SHOT_DESERT_CHARGED: case SHOT_TRAIN_CHARGED: case SHOT_AIR_CHARGED:
			return shot.weapon == WEAPON_TRAIN ? 8 : 3;
		default:
			if (shot.weapon == WEAPON_BUSTER)
				return shot.damage > 2 ? 3 : 2;
			return shot.weapon == WEAPON_TRAIN ? 6 : 2;
	}
}

void hit(int, int damage, WeaponId weapon)
{
	if (boss.phase != Phase::Fight || boss.invuln)
		return;
	boss.hp = boss.hp > damage ? boss.hp - damage : 0;
	boss.invuln = INVULN_TICKS;
	boss.weakHit = weapon == WEAPON_TRAIN;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);
	if (boss.hp)
		return;
	clearShots(true);
	act(Action::None, WB_DYING);
	audioStopLoops();
	phase(Phase::Dying);
	bossDeathStart(boss.x, boss.y - 20.0f, 330, 48, true, true, !boss.rematch);
}

} // namespace water::boss
