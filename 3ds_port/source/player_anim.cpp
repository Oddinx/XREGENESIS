/* Names of the states and animations of X. */
#include "player_internal.h"
#include "game_state.h"
#include "ladder.h"

const char* playerStateName(PlayerState state)
{
	switch (state)
	{
		case PLAYER_IDLE:        return "IDLE";
		case PLAYER_RUN:         return "RUN";
		case PLAYER_JUMP:        return "JUMP";
		case PLAYER_FALL:        return "FALL";
		case PLAYER_DASH:        return "DASH";
		case PLAYER_WALL_SLIDE:  return "WALL SLIDE";
		case PLAYER_WALL_JUMP:   return "WALL JUMP";
		case PLAYER_HURT:        return "HURT";
		case PLAYER_DEAD:        return "DEAD";
		case PLAYER_LADDER:      return "LADDER";
		default:                 return "?";
	}
}

/* The name of the animation that belongs to the current state.
 *
 * While X fires his buster the original game shows another picture for every
 * state, the names of those pictures carry the "WhileShooting" in them. */
const char* playerAnimationName(const Player* p)
{
	if (gameStateIsZeroActive())
		return playerZeroAnimation(*p);

	int shoot = p->shooting;

	if (p->state == PLAYER_HURT)
		return (gameState.upgradesUnlocked & UPGRADE_CHEST) ? "upgradedDamage" : "normalDamage";
	if (p->state == PLAYER_DEAD)
		return "dying";
	if (p->punchTicks || p->punchRecovery)
		return "punch";
	if (p->kickActive || p->kickRecovery)
		return "kick";
	if (p->hadoukenTicks > 0)
		return "hadouken";
	if (p->state == PLAYER_LADDER)
	{
		if (p->ladderPose == LADDER_TOP_UP)
			return "topOfLadderClimbUp";
		if (p->ladderPose == LADDER_TOP_DOWN)
			return "topOfLadderClimbDown";
		if (shoot)
			return "climbLadderWhileShooting";
		return p->ladderPose == LADDER_START ? "startClimbLadder" : "climbLadder";
	}

	if (p->state == PLAYER_WALL_JUMP)
		return shoot ? "jumpOffWallWhileShooting" : "jumpOffWall";

	if (p->state == PLAYER_WALL_SLIDE)
	{
		if (p->wallSlideTimer < PLAYER_DASH_START_FRAMES)
			return shoot ? "wallDragWhileShooting" : "wallDrag";
		return shoot ? "midWallDragWhileShooting" : "midWallDrag";
	}

	if (p->state == PLAYER_DASH)
	{
		/* The original game shows the picture of the start of the dash
		 * during the whole dash, also while X shoots: the arm of his
		 * buster stays out while the dash runs, and the picture of the
		 * shooting dash is kept as long as X fires.  The picture of the
		 * middle of the dash belongs to Zero, X never shows it, so the
		 * dash does not change its picture in the middle and the end of
		 * the dash follows the dash without another picture in between. */
		return shoot ? "startDashWhileShooting" : "startDashing";
	}

	if (p->dashEndTimer > 0)
		return shoot ? "endDashingWhileShooting" : "endDashing";

	if (p->landTimer > 0)
		return shoot ? "landingWhileShooting" : "landing";
	if (p->kickLandTimer > 0 && p->onGround && p->state == PLAYER_IDLE)
		return "kickLanding";

	switch (p->state)
	{
		case PLAYER_RUN:  return shoot ? "runWhileShooting" : "run";

		case PLAYER_JUMP:
		case PLAYER_FALL:
			if (p->fromWall)
			{
				if (p->jumping && p->vy <= PLAYER_AIR_ANIM_SPEED)
					return shoot ? "inAirJumpWhileShooting" : "inAirJump";
				return shoot ? "fallWhileShooting" : "fall";
			}
			/* In the air the original game picks the picture by the speed
			 * of X and not by the sign of it, and it keeps the frame when
			 * X starts or stops shooting, so the picture of the jump or of
			 * the fall goes on without jumping back to its first frame.
			 * The frame is kept by the viewer, see sameAnimGroup() in
			 * main.cpp. */
			if (p->airAnim == PLAYER_AIR_ANIM_FALL)
				return shoot ? "fallWhileShooting" : "fall";
			return shoot ? "jumpWhileShooting" : "jump";

		default:          return shoot ? "shooting" : "idle";
	}
}
