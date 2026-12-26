#pragma once

#include "boss_sigma1_vile.h"
#include "enemy_common.h"
#include "vile_boss_data.h"

namespace sigma1::vileBoss {

enum class Phase { Dormant, Warning, Arrival, Dialogue, Intro, Fight, Dying, PostFight, Fleeing, Exit };
enum class Action { Idle, Walk, Dash, DashPunch, Jump, JumpStraight, Punch };

constexpr int MAX_HP = 64;
constexpr int INVULN_TICKS = 60;
constexpr int MAX_VILE_SHOTS = 12;
constexpr int MAX_VENT_SMOKES = 8;

struct VileShot
{
	bool active;
	int direction;
	int spawnType;
	int life;
	float x, y, vx, vy;
	float angle;
	SpriteAnim anim;
};

struct VentSmoke
{
	bool active;
	bool flip;
	float x, y;
	SpriteAnim anim;
};

struct State
{
	Phase phase;
	Action action;
	SpriteAnim body;
	SpriteAnim sparks;
	SpriteAnim flee;
	int ticks;
	int hp, shownHp;
	int invuln;
	int contactCooldown;
	int idleTimer;
	int shot2Timer, shot3Timer;
	int dashSmokeTimer;
	int direction;
	int smallSmokeAnim, dashSmokeAnim;
	float x, y, vx, vy;
	float jumpStartY;
	float fleeX, fleeY;
	bool fleeVisible, fleeFlip, fleeDashSfx;
	bool onGround;
	bool walkingIntro;
	bool jumping;
	bool justShot;
	bool dashSoundPossible;
	bool firstActionDone;
	bool weakHit;
	bool dialogSeen;
	bool movingToDeathPos;
	bool deathStarted;
	bool punchActive;
	bool landFxDone;
	bool stepSfx0, stepSfx4;
	VileShot shots[MAX_VILE_SHOTS];
	VentSmoke vents[MAX_VENT_SMOKES];
};

extern State g_vile;

} // namespace sigma1::vileBoss
