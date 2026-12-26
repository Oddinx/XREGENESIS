#pragma once

#include "snow_boss_data.h"
#include "collision_rect.h"
#include "enemy_shot.h"

struct BusterSweep;

namespace snow::boss {

constexpr float SPAWN_X = 6785.0f;
constexpr float SPAWN_Y = -273.0f;
constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 60;

enum class Phase { Dormant, RunIn, Warning, Appear, Dialogue, Intro, Fight, Dying, Exit };
enum class Action
{
	Idle, IdleInSnow, TurnToSnow, TurnFromSnow, StartShoot1, Shoot2, StartShoot2, StartShoot3,
	StartSpawnWalls, SpawningWalls, StartIceSpikes, IceSpikes
};

struct Encounter
{
	Phase phase;
	Action action, previous, last;
	SpriteAnim body, mouth, flash;
	float x, y, moveAmount, flashX, flashY;
	int ticks, hp, bar, invuln, direction;
	int idleTimer, spikeTimer, spikeCount, wallTimer, wallActionTimer, wave;
	bool firstAction, hidden, hurtOn, armored, collisionSet, shooting, weakness, flashActive;
	bool soundPlayed, newWeapon;
	RematchArena arena;
	bool rematch;
};

extern Encounter tundrion;

inline float arenaSpawnX() { return tundrion.arena.spawnX; }
inline float arenaSpawnY() { return tundrion.arena.spawnY; }

bool advance(SpriteAnim& anim);
int randomInt(int lo, int hi);
float randomFloat(float lo, float hi);
void snowPuff(float x, float y);
void fight(const Player& player, float dt);

void bindShots();
void clearShots(bool burst);
void startFlash(float x, float y);
void fireStraight(bool up);
void fireShot2();
void fireShot3(float playerX, float playerY);
void spawnSpike();
void traceShots(BusterSweep& sweep);
int shotHp(int slot);
void hitShot(int slot, int damage);

void resetWalls();
void spawnWallPair();
void updateWalls(float dt);
void breakWalls(bool sound);
void wallsDamage(Player& player);
bool wallsActive();
void drawWalls(float ox, float oy);

C2D_Image bossImage(int rect);
void drawRect(int rect, float x, float y, float angle = 0.0f);
void drawSprite(const SpriteAnim& anim, float x, float y, bool mirror = false,
                const C2D_ImageTint* tint = nullptr, float angle = 0.0f, float scale = 1.0f,
                float depth = 0.0f);

} // namespace snow::boss
