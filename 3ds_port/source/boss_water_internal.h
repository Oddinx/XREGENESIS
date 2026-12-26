#pragma once

#include "boss_water.h"
#include "collision_rect.h"
#include "enemy_shot.h"
#include "water_boss_data.h"

namespace water::boss {

enum class Phase { Dormant, WaitingForGround, Warning, Arrival, Dialogue, Intro, Fight, Dying, Exit };
enum class Action {
	None, Idle, PreDash, Dash, EndDash, Stomp, StandingShot, PreHover, MoveToHover,
	Hover, Shoot, StartSlam, Dive, Slam, ReturnToPlatform
};

constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 60;
constexpr int VOLLEY_PAIRS = 47;

struct Encounter
{
	Phase phase;
	Action action, previous;
	RematchArena arena;
	SpriteAnim body, mouth, slam, slamParticle;
	int ticks, actionTicks, hp, shownHp, invuln, contactCooldown;
	int direction, platform, nextPlatform, volley, slamParticleTicks, pinkFlashClock;
	u32 slamParticleSeed;
	float x, y, vx, vy, hoverCenter;
	bool hoverUp, firstDash, weakHit, newWeapon, dialogSeen, arrivalDone, pinkFlash, rematch;
};

extern Encounter boss;

inline bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, waterBossAnims, waterBossSteps, WB_TICK_UNITS);
}

inline collision::Rect bounds(const WaterBossBox& box, float x, float y)
{
	x += box.x;
	y += box.y;
	return { x - box.halfW, y - box.halfH, x + box.halfW, y + box.halfH };
}

unsigned randomBelow(unsigned count);
bool slamWallsActive();

void bindShots();
void clearShots(bool shatterRocks = false);
void playDashSound();
void spawnVolley(int index);
void spawnStandingShot(const Player& player);
void spawnStomp(bool rocks, bool lastBeat);
void spawnSlam();

void drawFrame(const SpriteAnim& anim, const WaterBossPose& pose, float x, float y, bool flip = false,
               const C2D_ImageTint* tint = nullptr, float depth = 0.0f);

} // namespace water::boss
