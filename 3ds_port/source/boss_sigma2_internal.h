#pragma once

#include "boss_sigma2.h"
#include "collision_rect.h"
#include "enemy_common.h"
#include "props.h"
#include "sigma2_boss_data.h"

namespace sigma2::boss {

enum class Phase { Dormant, Warning, Intro, BarFill, Fight, Dying, Exit };
enum class Action { Idle, Attack1, Attack2, Attack3, Attack4, Attack5, Attack6, Attack7 };
enum class HorizLaserState { Off, Prep, Active };

constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 30;      // sigma_boss2.tscn damageTimer: 0.5 s
constexpr int BABY_MAX_HP = 32;       // sigma_boss_2_baby.gd: enemy_health = 32
constexpr int BABY_INVULN_TICKS = 6;  // sigma_boss2_baby.tscn damageTimer: 0.1 s
constexpr int MAX_BOSS_SHOTS = 16;
constexpr int MAX_PHASE_FX = 16;
constexpr int INDEX_BODY = 0;
constexpr int INDEX_BABY_BASE = 1;

struct KillerShot
{
	bool active;
	bool hit;
	int life;
	float x, y, vx, vy, targetVx, targetVy;
	SpriteAnim anim;
};

struct PhaseFx
{
	bool active;
	float x, y;
	SpriteAnim anim;
};

struct Baby
{
	bool alive;
	bool visible;
	int hp;
	int invuln;
	int deathDelay; // > 0 during boss death staggered explosion
	int frame;
	float x, y;     // local offset relative to S2B_SPAWN_X/Y
	SpriteAnim vertLaser;
	SpriteAnim horizLaser;
};

struct State
{
	Phase phase;
	Action action;
	int prevActionIndex;
	int ticks;
	int hp, shownHp;
	int invuln, contactCooldown;
	int idleTimer, spinningTimer, shotTimer, shotInterval, shotLightTimer;
	int firstPhaseInTimer;
	int smokeTimer, smokeInterval;
	int mediumSmokeAnim;
	float playerSpeedAdder;
	bool allBabiesDead;
	bool phasedOut;
	bool bodyVisible;
	bool bodyFlip;
	bool weakHit;
	bool deathStarted;

	// Sequential baby phase-in queue (0.1 s = 6 ticks per baby)
	int phaseInNextBaby;
	int phaseInDelay;

	// Laser states
	bool vertLasersActive;
	HorizLaserState horizLaserState;

	// AnimationPlayer state
	Sigma2AttackAnimId animId;
	float animTime;
	float animSpeed;
	bool animPlaying;

	// Boss body local position & sprite
	float bodyX, bodyY;
	SpriteAnim body;

	Baby babies[S2B_BABY_COUNT];
	KillerShot shots[MAX_BOSS_SHOTS];
	PhaseFx phaseFx[MAX_PHASE_FX];
};

extern State g_boss;

inline bool advanceClip(SpriteAnim& anim)
{
	return animAdvance(anim, sigma2BossAnims, sigma2BossSteps, S2B_TICK_UNITS);
}

unsigned randomBelow(unsigned count);
void spawnPhaseFx(float worldX, float worldY);
void spawnKillerShot(const Player& player);
void clearShots();
void scheduleBabiesDeath();
void updateShotsAndFx(const Player& player, float dt);
void updateDyingBabies();
void damagePlayerFromShotsAndBabies(Player& player);
void traceBabies(BusterSweep& sweep);
int babyHp(int slot);
int babyShotDamage(int slot, const PlayerShot& shot);
void hitBaby(int slot, int damage);

} // namespace sigma2::boss
