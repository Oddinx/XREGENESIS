#pragma once

#include "boss_train.h"
#include "enemy_shot.h"
#include "train_boss_data.h"

namespace train::boss {

enum class Phase { Dormant, RunIn, Warning, Appear, Dialogue, Intro, Fight, Dying, Exit };
enum class Action { Idle, Hurt, ReturnToSpawn, ShootScrap, ShootLow, ShootHigh, Jump, Falling, BuildWall };

constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 60; // Godot's default damageTimer.wait_time is 1 s.
constexpr int BOSS_INDEX = 0;
constexpr int WALL_COUNT = 2;
constexpr int SHOT_INDEX_BASE = BOSS_INDEX + WALL_COUNT + 1;
static_assert(SHOT_INDEX_BASE + MAX_ENEMY_SHOTS <= 32, "Train encounter indices must fit the shot hit mask");

struct Encounter
{
	Phase phase;
	Action action, previousAction;
	RematchArena arena;
	int ticks, bar, hp, invuln, direction, idleTicks, jumpTicks;
	float x, y, vx, vy, spriteX;
	bool weakness, grounded, jumped, wallCreated, newWeapon, dialogSeen, rematch;
	SpriteAnim body, mouth, flash;
	float flashX, flashY;
	bool flashOn;
};

extern Encounter boss;

inline bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, trainBossAnims, trainBossSteps, TRB_TICK_UNITS);
}

void bindShots();
void clearShots();
void fireShot(int type, bool high = false);
void drawShots(float ox, float oy);
void traceShots(BusterSweep& sweep);
int scrapHp(int slot);
void hitScrap(int slot);
inline float randomUnit(uint32_t& state)
{
	state = state * 1664525u + 1013904223u;
	return (state >> 8) / 16777216.0f;
}

bool wallsFull();
void spawnWall();
void setWallSolids(bool enabled);
void updateWalls();
void clearWalls();
void drawWalls(float ox, float oy);
void traceWalls(BusterSweep& sweep);
int wallHp(int slot);
void hitWall(int slot, int damage);

void drawFrame(const SpriteAnim& anim, const TrainBossPose& pose, float x, float y,
               bool flip, const C2D_ImageTint* tint = nullptr, float angle = 0.0f);
void drawSprite(C2D_Image sprite, const TrainBossPose& pose, float x, float y,
                bool flip, const C2D_ImageTint* tint = nullptr, float angle = 0.0f);

} // namespace train::boss
