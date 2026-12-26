#pragma once

#include "boss_sigma1.h"
#include "collision_rect.h"
#include "enemy_common.h"
#include "props.h"
#include "sigma1_boss_data.h"

namespace sigma1::boss {

enum class Phase { Dormant, Warning, Intro, BarFill, Fight, Dying, Exit };
enum class Action {
	Idle, Attack1, Attack2, Attack3, Attack4, Attack5, Attack6, Attack7,
	Wave, Attack8, Stairs1, Stairs2
};

constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 60;
constexpr int PISTON_COUNT = 12;
constexpr int MAX_BABIES = 6;
constexpr int MAX_BOSS_SHOTS = 16;
constexpr int INDEX_EYE = 0;
constexpr int INDEX_BABY_BASE = 1;

enum class BossShotKind { Killer, Aimed };

struct BossShot
{
	bool active;
	bool hit;
	BossShotKind kind;
	int life;
	int damage;
	float x, y, vx, vy;
	SpriteAnim anim;
};

struct Baby
{
	bool active;
	bool falling;
	int hp;
	int invuln;
	float x, y, vx, vy;
	SpriteAnim anim;
};

struct State
{
	Phase phase;
	Action action;
	int prevActionIndex;
	int actionPickCount;
	int ticks;
	int hp, shownHp;
	int invuln, contactCooldown;
	int idleTimer, waveTimer, shootTimer, spawnBabyTimer;
	int smokeTimer, smokeInterval;
	int pistonGunTimer, pistonGunCooldown;
	int gunFrame;
	int mediumSmokeAnim;
	bool playerInGunCheck;
	bool canShoot, shooting, protectedEye, weakHit;
	bool deathStarted;

	// Piston animation player
	Sigma1PistonAnimId pistonAnim;
	float pistonTime, pistonSpeed;
	float pistonBlendTime, pistonBlendDur;
	float pistonFromY[PISTON_COUNT];
	float pistonY[PISTON_COUNT];
	float prevBottomTop[6];
	bool pistonPlaying;
	SpriteAnim lights[PISTON_COUNT];
	collision::Rect solids[PISTON_COUNT];
	StageDeck decks[6];

	// Eye animation player
	Sigma1EyeAnimId eyeAnim;
	float eyeTime, eyeSpeed;
	float eyeBlendTime, eyeBlendDur;
	float eyeFromX, eyeFromY;
	float eyeX, eyeY;
	bool eyePlaying, eyeFlip, jetVisible;
	SpriteAnim eye;
	SpriteAnim jet;

	BossShot shots[MAX_BOSS_SHOTS];
	Baby babies[MAX_BABIES];
};

extern State g_boss;

inline bool advanceClip(SpriteAnim& anim)
{
	return animAdvance(anim, sigma1BossAnims, sigma1BossSteps, S1B_TICK_UNITS);
}

unsigned randomBelow(unsigned count);
void spawnKillerShot(const Player& player);
void spawnAimedShots(const Player& player);
void spawnBaby(int slot);
void clearShotsAndBabies(bool explodeBabies);
void updateShotsAndBabies(const Player& player, float dt);
void damagePlayerFromShotsAndBabies(Player& player);
void traceBabies(BusterSweep& sweep);
int babyHp(int slot);
int babyShotDamage(const PlayerShot& shot);
void hitBaby(int slot, int damage);

} // namespace sigma1::boss
