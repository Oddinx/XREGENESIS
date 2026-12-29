/* Private to the Intro boss modules (boss_intro.cpp, boss_intro_fight.cpp, boss_intro_draw.cpp). */
#pragma once

#include <citro2d.h>
#include <stdint.h>

#include "boss_intro_data.h"
#include "player.h"
#include "weapons.h"

namespace introboss {

enum class Phase { Dormant, Warning, Fight, Dying, Done };

constexpr int WARNING_TICKS = 232;
constexpr int MAX_SHOTS = 6;
constexpr int MAX_BIG_SHOTS = 3;
constexpr int INVULN_TICKS = 30;     // damageTimer 0.5 s.
constexpr int GUN_FLASH_TICKS = 4;
constexpr int MOVE_TICKS = 90;       // moveTimer 1.5 s.
constexpr int STOP_TICKS = 60;       // stopTimer default 1.0 s.
constexpr int SHOOT_TICKS = 120;     // shootTimer / shootTimer2 2.0 s.
constexpr int SHOT_DELAY_TICKS = 6;  // shotFiredTimer 0.1 s.
constexpr int BIG_TICKS = 540;       // bigShotTimer 9.0 s.
constexpr int BIG_DELAY_TICKS = 18;  // bigShotTimer2 0.3 s.
constexpr int PART_STEP_TICKS = 30;  // partsFallingTimer 0.5 s.
constexpr int DYING_TICKS = 420;     // dyingTimer 7.0 s.
constexpr int SHOT_LIFE = 180;
constexpr int BIG_VELOCITY_TICKS = 24;
constexpr int BIG_FREE_TICKS = 36;
constexpr int BIG_LIFE = 360;
constexpr int BAR_FILL_STEP = 2;
constexpr int MAX_TRUCKS = 2;
constexpr int TRUCK_HP = 6;
constexpr int TRUCK_LIFE = 1800;

constexpr int normalDamage(float raw)
{
	// Intro Normal applies a minimum of 3, then halves and rounds up.
	return ((raw < 3.0f ? 3 : (int)raw) + 1) / 2;
}
constexpr int BODY_DAMAGE = normalDamage(IB_BODY_DAMAGE);
constexpr int SHOT_DAMAGE = normalDamage(IB_SHOT_DAMAGE);
constexpr int BIG_DAMAGE = normalDamage(IB_BIG_DAMAGE);
constexpr int ORB_HP = (int)IB_ORB_HP;
constexpr int GUN_HP = (int)IB_GUN_HP;

struct Playback { int frame, ticks; };

struct Shot { int life; float x, y; };

struct BigShot
{
	int life, age, freeTicks;
	bool onGround;
	float x, y, vx, vy;
	Playback anim;
};

struct Truck
{
	int life, hp, variant, flash;
	float x, y, vy;
	bool landed;
};

struct Boss
{
	Phase phase;
	int phaseTicks, orbHp, gunHp[2], invuln, gunFlash[2];
	int dir, moveTimer, stopTimer, shootTimer, shootSide, shotDelay[2], bigTimer, bigDelay;
	int dyingTicks, explosionTimer, smokeTimer, explosions;
	bool gunDead[2];
	bool showGun[2], showOrb, showWheels, showFace, showBigGun, bodyBlack;
	float x, y, vx, vy, wheelAcc;
	bool onGround, culled;
	Playback orb, face, bigGun, gun[2], wheels, sparks;
};


extern Boss s_b;
extern Shot s_shots[MAX_SHOTS];
extern BigShot s_big[MAX_BIG_SHOTS];
extern Truck s_trucks[MAX_TRUCKS];
extern Playback s_shotAnim;
extern uint32_t s_random;
extern int s_smoke;
extern int s_warn;
extern int s_barFill;
extern int s_lastShown;

// Fight logic (boss_intro_fight.cpp)
float randomBetween(float low, float high);
int randomInt(int low, int high);
bool advance(Playback& anim, IntroBossAnim id);
float groundRow();
void smokePuff(float x, float y);
void explode(float x, float y);
void debris(int rect, float x, float y, int dir);
void gunParts(float x, float y);
void killGun(int index);
void spawnSmallShot(int index);
void spawnBigShot();
void spawnTruck(float x, float y);
void syncTruckSolids();
void syncBodySolids(bool active);
void blowTruck(Truck& truck);
void updateTrucks(float dt);
void explodeBig(BigShot& shot);
void updateShots(float dt);
void startDying();
void dyingStep(int step);
void updateDying();
void spawnBoss();
void fightTick(Player& player, float dt);

// Drawing (boss_intro_draw.cpp)
bool drawLoad();
void drawFree();
void drawFrame(IntroBossAnim id, int frame, float cx, float cy, const C2D_ImageTint* tint);
const C2D_ImageTint* flashTint(C2D_ImageTint& tint, u32 color);

} // namespace introboss
