#pragma once

#include "boss_vile_onfoot.h"
#include "collision_rect.h"
#include "enemy_common.h"
#include "vile_onfoot_boss_data.h"

namespace sigma3::vileOnFoot {

enum class Phase { Dormant, Warning, IntroJump, Dialogue, BarFill, Fight, Dying, Exit };
enum class Action { Idle, Dash, Jump, JumpShot, GroundShot, JumpAimedShot };

constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 60;
constexpr int MAX_LINEAR_SHOTS = 8;
constexpr int MAX_AIMED_SHOTS = 8;
constexpr int MAX_FIRE_SHOTS = 2;
constexpr int MAX_FIRE_TRAILS = 16;
constexpr int MAX_SHOT_FLASHES = 10;

struct LinearShot
{
	bool active;
	int dir, life;
	float x, y, vx, angle;
	SpriteAnim anim;
};

struct AimedShot
{
	bool active, damageDisabled;
	int life;
	float x, y, vx, vy;
	SpriteAnim anim;
};

struct FireShot
{
	bool active, damageDisabled, wallFlip;
	bool ballVisible, wallVisible, dmgDisabled;
	int dirIndex; // 0 = left, 1 = right
	float spawnX, spawnY;
	float time, speedScale;
	float ballX, ballY, wallX, wallY;
	float dmgX, dmgY, dmgW, dmgH;
	bool wallPlaying;
	SpriteAnim ballAnim, wallAnim;
};

struct FireTrail
{
	bool active;
	float x, y;
	SpriteAnim anim;
};

struct ShotFlash
{
	bool active;
	float x, y;
	SpriteAnim anim;
};

struct State
{
	Phase phase;
	Action action;
	int ticks, hp, shownHp, invuln, contactCooldown;
	int idleTimer, dashSmokeTimer, prevActionIndex, dashSmokeAnim;
	float spriteX, spriteY, damageX, damageY;
	float animTime, speedScale;
	int animId;
	bool flip, animPlaying, bodyPlaying, actionInProgress;
	bool canShoot, introLanded, firstActionDone, weakHit, deathStarted;
	bool showDialog, dialogSeen;
	SpriteAnim body;

	LinearShot linearShots[MAX_LINEAR_SHOTS];
	AimedShot aimedShots[MAX_AIMED_SHOTS];
	FireShot fireShots[MAX_FIRE_SHOTS];
	FireTrail fireTrails[MAX_FIRE_TRAILS];
	ShotFlash flashes[MAX_SHOT_FLASHES];
};

extern State g_vile;

inline bool advanceClip(SpriteAnim& anim)
{
	return animAdvance(anim, vileOnFootAnims, vileOnFootSteps, VOF_TICK_UNITS);
}

void evalVecTrack(const VileOnFootVecKey* keys, const VileOnFootVecTrack& tr, float t, float& outX, float& outY);
int evalIntTrack(const VileOnFootIntKey* keys, const VileOnFootIntTrack& tr, float t, int fallback);

void clearShots();
void disableShotsDamage();
void spawnLinearShot(bool high);
void spawnAimedShot(const Player& player);
void spawnFireShot(const Player& player);
void spawnShotFlash(float x, float y);
void updateShots(const Player& player, float dt);
void damagePlayerFromShots(Player& player);

C2D_Image image(int rect);
void drawClip(const SpriteAnim& anim, const VileOnFootPose& pose, float x, float y, bool flip,
              const C2D_ImageTint* tint = nullptr, float angle = 0.0f);
void drawShots(float ox, float oy);
void drawFlashes(float ox, float oy);

} // namespace sigma3::vileOnFoot
