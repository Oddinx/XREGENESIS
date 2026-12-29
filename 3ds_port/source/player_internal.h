/* Private to the player modules (player.cpp, player_collision.cpp, player_effects.cpp). */
#pragma once

#include "player.h"

/* The number of the pixels X may climb in one step, and the number of the
 * pixels he may walk down without falling.  The highway of the stage has
 * ramps, and the ramp that stands near the place where X starts is steeper
 * than the four pixels of the original game, so X may climb six pixels in
 * one step and walk six pixels down. */
#undef PLAYER_STEP_UP
#define PLAYER_STEP_UP 6
#undef PLAYER_STEP_DOWN
#define PLAYER_STEP_DOWN 6

#define PLAYER_KNOCKBACK_X 50.0f
#define PLAYER_KNOCKBACK_Y (-100.0f)
#define PLAYER_HURT_FRAMES 24
#define PLAYER_INVULN_FRAMES 114

/* The same lerp as the one of the script of the original game. */
static inline float lerpf(float a, float b, float w)
{
	return a + (b - a) * w;
}

/* Collision (player_collision.cpp) */
int standsOnGround(const Player* p);
int playerWallKickDirection(const Player& player);
bool playerWallKickTouchesAtSpark(const Player& player, int direction);
void moveAndCollide(Player* p, float dt, int wasOnGround, float prevFeetY);

/* Zero movement (player_zero.cpp) */
bool playerCanStartAirDash(const Player& player);
void playerZeroDash(Player& player, const PlayerInput& input, int dir);
void playerZeroUpdateProfile(Player& player);
const char* playerZeroAnimation(const Player& player);

/* Effects (player_effects.cpp) */
void playerEffectsInit(void);
void spawnDashSmoke(const Player* p);
void spawnDashSpark(const Player* p);
void spawnAirDashSpark(const Player* p);
void spawnWallSmoke(Player* p);
void spawnWallSpark(const Player* p, float y);
void spawnAirJumpSpark(const Player* p);
