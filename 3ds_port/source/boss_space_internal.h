#pragma once

#include "boss_space.h"
#include "collision_rect.h"
#include "enemy_shot.h"
#include "space_boss_data.h"

namespace space::boss {

enum class Phase { Dormant, RunIn, Warning, Arrival, Dialogue, Intro, Fight, Dying, Exit };
enum class Action {
	None, Idle, Hurt, StartLaserShots, StartBallShot,
	StartJump, Jumping, InAirAttack, InAirAttacking, Landing,
	SpawnElect, StartKick, KickJumping, Kick
};

constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 60;
constexpr int ELECT_COUNT = 2;

struct ElectDrone
{
	bool alive;
	bool dying;
	bool beamActive;
	int hp;
	int hitTicks;
	int freeTicks;
	float x, y;
	float angle;
	float spinSpeed;
	SpriteAnim body;
	SpriteAnim beam;
};

struct Encounter
{
	Phase phase;
	Action action, previous;
	SpriteAnim body, mouth, shieldFront, shieldBack;
	ElectDrone elect[ELECT_COUNT];
	int ticks, actionTicks, hp, shownHp, invuln, contactCooldown;
	int direction, shotCount, shootType, shotTimer, inAirTimer;
	int smokeAnim;
	float x, y, vx, vy, realVy;
	RematchArena arena;
	bool rematch;
	bool onGround, collisionEnabled, protectedBody;
	bool canShoot, canShakeFloor, weakHit, newWeapon, dialogSeen, arrivalDone;
};

extern Encounter boss;

inline bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, spaceBossAnims, spaceBossSteps, SB_TICK_UNITS);
}

inline collision::Rect bounds(const SpaceBossBox& box, float x, float y)
{
	x += box.x;
	y += box.y;
	return { x - box.halfW, y - box.halfH, x + box.halfW, y + box.halfH };
}

unsigned randomBelow(unsigned count);

void bindShots();
void clearShots();
void spawnLaserShot(int shotCount, int direction, int shootType, float x, float y);
void spawnBallShot(int direction, float x, float y);
void spawnInAirBalls(float x, float y);
void spawnElectricity(int slot);
void updateElectDrones(float dt);
void damagePlayerFromElect(Player& player);
void traceElectDrones(BusterSweep& sweep);
void hitElectDrone(int slot, int damage);

void drawFrame(const SpriteAnim& anim, const SpaceBossPose& pose, float x, float y, bool flip = false,
               const C2D_ImageTint* tint = nullptr, float depth = 0.0f);
void drawFrameRotated(const SpriteAnim& anim, const SpaceBossPose& pose, float x, float y, float angle,
                      bool flipV = false, const C2D_ImageTint* tint = nullptr, float depth = 0.0f);

} // namespace space::boss
