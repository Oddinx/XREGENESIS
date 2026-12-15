/* Private to the Vile boss modules (boss_vile.cpp, boss_vile_fight.cpp, boss_vile_draw.cpp). */
#pragma once

#include <citro2d.h>
#include <stdint.h>

#include "boss_vile_data.h"
#include "player.h"
#include "weapons.h"

namespace vile {

enum class Phase { Dormant, RunIn, Intro, Fight, Retreat, Standoff, Clear };
enum class Action { Idle, Walk, Dash, DashPunch, Jump, JumpStraight, Punch };

constexpr int MAX_SHOTS = 8;
constexpr int RUN_IN_TICKS = 240;
constexpr int INTRO_WALK_TICKS = 60;
constexpr int INTRO_TICKS = 150;
constexpr int WARNING_TICKS = 232;
constexpr int STANDOFF_TICKS = 90;
constexpr int OUTRO_TICKS = 300;
constexpr int DOOR_OPEN_TICKS = 90;
constexpr int INVULN_TICKS = 60;   // damageTimer default wait_time of 1.0 s.
constexpr int FLASH_TICKS = 12;    // modTimer 0.2 s.
constexpr int IDLE_TICKS = 30;     // idleTimer 0.5 s.
constexpr int SHOT_GAP_TICKS = 18; // shot2Timer / shot3Timer 0.3 s.
constexpr int SHOT_LIFE = 180;
constexpr float ROTATION_SPEED = 300.0f * 3.14159265f / 180.0f;
constexpr float HALF_W = 21.0f;
constexpr float FEET = 32.0f;
constexpr float LEFT_EDGE = 8575.75f;  // Door2 right face.
constexpr float RIGHT_EDGE = 8928.25f; // TallDoor left face.
constexpr float MIN_X = 8620.0f; // keeps Vile clear of the HP bar at the left edge of the view
constexpr float MAX_X = RIGHT_EDGE - HALF_W;
constexpr float PLAYER_MIN_X = LEFT_EDGE + PLAYER_HITBOX_WIDTH * 0.5f;
constexpr float PLAYER_MAX_X = RIGHT_EDGE - PLAYER_HITBOX_WIDTH * 0.5f;
constexpr float PUNCH_REACH = 39.0f;
constexpr WorldRect HURTBOX = { -19.0f, -34.0f, 19.0f, 30.0f };

constexpr int normalDamage(float raw)
{
	// Intro Normal applies a minimum of 3, then halves and rounds up.
	return ((raw < 3.0f ? 3 : (int)raw) + 1) / 2;
}
constexpr int BODY_DAMAGE = normalDamage(VILE_BODY_DAMAGE);
constexpr int PUNCH_DAMAGE = normalDamage(VILE_PUNCH_DAMAGE);
constexpr int SHOT_DAMAGE = normalDamage(VILE_SHOT_DAMAGE);
constexpr int MAX_HP = (int)VILE_HP;

struct Playback
{
	int frame, ticks;
	bool entered;
};

struct Shot
{
	int life, type, dir;
	float x, y, vx, vy, angle;
};

struct Vile
{
	Phase phase;
	Action action;
	int phaseTicks, hp, invuln, flash;
	int dir, idleTimer, shot2, shot3;
	bool onGround, jumping, justShot, canDashSmoke, firstActionUsed, visible, loserIsX;
	int dashSmokeTimer;
	float x, y, vx, vy, jumpStart, punchOffset;
	VileAnim animId;
	Playback anim;
};

constexpr int OUTRO_KNEEL_TICKS = 30;
constexpr int OUTRO_DOOR_CLOSE = STANDOFF_TICKS + DOOR_OPEN_TICKS + OUTRO_TICKS + 30;
constexpr int OUTRO_ZERO_START = OUTRO_DOOR_CLOSE + 60;
constexpr int END_STAND_TICKS = 30;
constexpr int END_WAIT_TICKS = 30;
constexpr int END_TELEPORT_TICKS = 45;
constexpr int END_CLEAR_TICKS = 30;

extern Vile s_v;
extern Shot s_shots[MAX_SHOTS];
extern Playback s_shotAnim;
extern uint32_t s_random;
extern int s_smoke;
extern int s_warn;
extern bool s_preDone, s_postDone;
extern bool s_zeroDone, s_zeroStarted, s_postStarted, s_xReady;
extern int s_outro, s_endTicks;

// Fight logic (boss_vile_fight.cpp)
int randomRange(int low, int high);
void setAnim(VileAnim id);
void advance(Playback& anim, VileAnim id);
void flip();
void faceTowards(const Player& player);
float groundRow(bool noClimb = false);
void physics(float dt, bool bounded);
void walkSfx();
void dashSmoke();
void landingSmoke();
void spawnShot(int type);
bool playerInFront(const Player& player);
bool wallInFront();
void startJump(Action action);
void setRandomAction(const Player& player);
void randomAttack();
void lerpVx(float target);
void landSequence();
void jumpSequence(bool shoots);
void endFight(const Player& player, bool xLost);
void fightTick(const Player& player);
void updateShots(float dt);
int safeDamage(const Player& player, int damage);

// Drawing (boss_vile_draw.cpp)
bool drawLoad();
void drawFree();
void drawFrame(VileAnim id, int frame, float cx, float cy, bool mirror,
               const C2D_ImageTint* tint, float angle = 0.0f);

} // namespace vile
