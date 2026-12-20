/* Private to the player modules (player.cpp, player_collision.cpp, player_effects.cpp). */
#pragma once

#include "player.h"

/* The kick of the wall jump only holds X in the air for three frames.  The
 * six frames of the original game feel sticky at sixty frames per second:
 * the wall jump has to answer the button right away, or the climb along a
 * wall does not work. */
#undef PLAYER_WALL_JUMP_KICK_FRAMES
#define PLAYER_WALL_JUMP_KICK_FRAMES 3

/* The jump that came off a wall is cut short much later than the jump from
 * the floor.  The cut of the original game (-10) would kill the wall jump
 * right after the push off the wall is over, so a short touch of the jump
 * button would not lift X at all. */
#define PLAYER_WALL_JUMP_EARLY_CAP (-120.0f)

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
#define PLAYER_DEATH_FRAMES 24

/* The same lerp as the one of the script of the original game. */
static inline float lerpf(float a, float b, float w)
{
	return a + (b - a) * w;
}

/* Collision (player_collision.cpp) */
int standsOnGround(const Player* p);
void moveAndCollide(Player* p, float dt, int wasOnGround, float prevFeetY);

/* Effects (player_effects.cpp) */
void playerEffectsInit(void);
void spawnDashSmoke(const Player* p);
void spawnAirDashSpark(const Player* p);
void spawnWallSmoke(Player* p);
void spawnWallSpark(const Player* p, float y);
void spawnAirJumpSpark(const Player* p);
