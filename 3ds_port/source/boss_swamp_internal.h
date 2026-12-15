#pragma once

#include "swamp_boss_data.h"
#include "collision_rect.h"
#include "enemy_shot.h"

struct BusterSweep;

namespace swamp::boss {

constexpr float SPAWN_X = 11289.0f;
constexpr float SPAWN_Y = 50.0f;
constexpr int MAX_HP = 64; // BossBase, normal difficulty.
constexpr int INVULN_TICKS = 60;
constexpr int WARNING_TICKS = 236; // warning_label.tscn, _start_boss_fight at 3.933 s.

enum class Phase { Dormant, RunIn, Warning, Appear, Dialogue, Intro, Fight, Dying, Exit };
enum class Action { Idle, Charge, Bombs, LaserPrep, LaserFire, LaserEnd, Shoot };

struct Encounter
{
	Phase phase;
	Action action, previous;
	SpriteAnim body, beam, beamPart, mouth, flash;
	float x, y, vx, vy, flashX, flashY, targetX, targetY;
	int ticks, hp, bar, invuln, location, destination, direction, shellOffset;
	int idle, attackTicks, dropTimer, shots;
	bool grounded, firstAction, weakness, flashActive, introCry;
};

extern Encounter bog;

bool advance(SpriteAnim& anim);
int randomInt(int lo, int hi);
float randomFloat(float lo, float hi);
void move(float dt);
void fight(const Player& player, float dt);
bool laserTouches(const collision::Rect& target);
void bindShots();
void clearShots(bool explode);
void dropParachutes();
void dropCopterBomb(float playerX, float playerY);
float copterGlowEnergy(const Shot& shot);
void fireHomingShot();
void traceShots(BusterSweep& sweep);
void hitShot(int slot);
void clearTitle();
void drawTitle(float x, float y, float width, float height);
C2D_Image bossImage(int rect);
void drawSprite(const SpriteAnim& anim, float x, float y, bool mirror = false,
                const C2D_ImageTint* tint = nullptr, float angle = 0.0f, float scale = 1.0f,
                float depth = 0.0f);

} // namespace swamp::boss
