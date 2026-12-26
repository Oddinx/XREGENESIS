#pragma once

#include "boss_desert.h"
#include "collision_rect.h"
#include "desert_boss_data.h"
#include "enemy_shot.h"
#include "vfx.h"

struct BusterSweep;

namespace desert::boss {

constexpr float SPAWN_X = 8025.0f;
constexpr float SPAWN_Y = 642.0f;
constexpr float LEFT_X = SPAWN_X - 305.0f;
constexpr float RIGHT_X = SPAWN_X;
constexpr float CENTER_X = SPAWN_X - 153.0f;
constexpr float CENTER_Y = SPAWN_Y + 96.0f;

constexpr int MAX_HP = 64;
constexpr int MAX_BABIES = 6;
constexpr int BABY_MAX_HP = 4;
constexpr int INVULN_TICKS = 60; // desert_boss.tscn damageTimer defaults to 1 s on normal.

// BusterSweep target index encoding:
//   0            -> Subterra Scorpion body
//   1..6         -> Baby0..Baby5
//   7..7+N-1     -> Big destructible shots in shared enemyShot pool
constexpr int INDEX_BOSS = 0;
constexpr int INDEX_BABY_BASE = 1;
constexpr int INDEX_SHOT_BASE = INDEX_BABY_BASE + MAX_BABIES;

enum class Phase { Dormant, RunIn, Warning, Appear, Dialogue, Intro, Fight, Dying, Exit };
enum class BossPos { Right, Left, Center };
enum class Action { Idle, Move, Unbury, StartShot, StartShotBig, StartBlast, CreateBaby };

struct Baby
{
	bool active;
	bool emerging;
	bool attack;
	int hp;
	int direction;
	int invuln;
	int checkTimer;
	float x, y;
	SpriteAnim anim;
};

struct Encounter
{
	Phase phase;
	BossPos pos;
	Action action, previous;
	SpriteAnim body, mouth, flash, blastFlash;
	float x, y;
	float flashX, flashY;
	float blastX, blastY;
	VfxStream blastSand;
	float lowHealthTime, lowHealthAlpha;
	u32 blastSeed;
	int blastDir;
	int ticks, hp, bar, invuln, direction;
	int idleTimer, crushTimer, shotCount;
	int babyCount;
	bool canShoot, moveToCenter, canShake, firstActionDone;
	bool hurtOn, blastOn;
	bool sandEmitting, sandTimer;
	bool weakness, flashActive, flashBig, blastFlashActive;
	bool newWeapon;
	RematchArena arena;
	bool rematch;
	Baby babies[MAX_BABIES];
};

extern Encounter subterra;

inline float arenaSpawnX() { return subterra.arena.spawnX; }
inline float arenaSpawnY() { return subterra.arena.spawnY; }
inline float arenaLeftX() { return subterra.arena.spawnX - 305.0f; }
inline float arenaRightX() { return subterra.arena.spawnX; }
inline float arenaCenterX() { return subterra.arena.spawnX - 153.0f; }
inline float arenaCenterY() { return subterra.arena.spawnY + 96.0f; }

bool advance(SpriteAnim& anim);
int randomInt(int lo, int hi);
float randomFloat(float lo, float hi);
void sandPuff(float x, float y, int count = 4);
void fight(const Player& player, float dt);
bool playerInBottomArea(const Player& player);

void bindShots();
void clearShots(bool burst);
void startFlash(float x, float y, bool big);
void startBlast(float x, float y, int dir);
void updateBlastVisuals(float dt);
void clearBlast();
void fireTailShot(int shotType, int direction);
void fireBigShot(const Player& player, int direction);
void traceShots(BusterSweep& sweep);
int shotHp(int slot);
void hitShot(int slot, int damage);

void resetBabies();
void spawnBaby(const Player& player);
void updateBabies(const Player& player);
void clearBabies(bool explode);
void babiesDamagePlayer(Player& player);
void traceBabies(BusterSweep& sweep);
int babyHp(int index);
void hitBaby(int index, int damage);

C2D_Image bossImage(int rect);
void drawSprite(const SpriteAnim& anim, float x, float y, bool mirror = false,
                const C2D_ImageTint* tint = nullptr, float angle = 0.0f, float scale = 1.0f,
                float depth = 0.0f);

} // namespace desert::boss
