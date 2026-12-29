#include "player_internal.h"

#include "audio.h"
#include "ladder.h"
#include "props.h"
#include "weapons_zero.h"

namespace {

// player_zero.tscn dashTimer is 0.51 s on the floor or 0.36 s in the air.
constexpr int AIR_DASH_FRAMES = 22;
constexpr int DASH_BUFFER_FRAMES = 9;
constexpr int WALL_DRAG_INTRO_FRAMES = 12; // Two 100 ms cels before midWallDrag.
constexpr int LOW_ENERGY_HP = 4;

} // namespace

void playerZeroDash(Player& player, const PlayerInput& input, int dir)
{
	if (input.dashPressed)
		player.zeroDashBuffer = DASH_BUFFER_FRAMES;
	else if (player.zeroDashBuffer > 0)
		--player.zeroDashBuffer;

	const bool wall = player.facing < 0 ? player.onLeftWall : player.onRightWall;
	if (player.dashing)
	{
		const bool landed = player.onGround && player.dashJump;
		const bool blocked = player.dashJump ? wall : player.vx == 0.0f;
		const bool reversed = dir != 0 && dir != player.facing;
		const bool timedOut = player.dashTimer == 0;
		if (landed || blocked || reversed || !input.dashHeld || timedOut)
		{
			player.dashing = player.dashTimer = player.dashAnimTimer = 0;
			player.falling = !player.onGround;
			if (player.onGround)
			{
				player.dashJump = 0;
				player.dashEndTimer = PLAYER_DASH_END_FRAMES;
				player.vx = timedOut && input.dashHeld && !blocked && !reversed && !landed
				          ? dir * PLAYER_SPEED : 0.0f;
			}
			else if (blocked)
				player.vx = 0.0f;
			if (dir != 0)
				player.facing = dir;
			return;
		}
		if (!player.onGround)
			player.dashJump = 1;
		else if (player.dashTimer % 4 == 0)
			spawnDashSmoke(&player);
		player.vx = player.facing * PLAYER_DASH_SPEED;
		return;
	}

	const bool ground = player.onGround && !player.jumping;
	if (!player.dashArmed || !player.zeroDashBuffer || player.pushingOff || player.wallJumpWait ||
	    (!ground && (wall || player.zeroSaberDashSpent || !playerCanStartAirDash(player))))
		return;

	player.dashing = 1;
	player.zeroDashBuffer = player.zeroFallDelay = 0;
	player.dashArmed = 0;
	player.dashEndTimer = 0;
	player.dashTimer = ground ? PLAYER_DASH_FRAMES : AIR_DASH_FRAMES;
	player.dashAnimTimer = PLAYER_DASH_START_FRAMES;
	player.dashJump = !ground;
	player.vx = player.facing * PLAYER_DASH_SPEED;
	player.vy = 0.0f;
	player.jumping = player.falling = player.wallSliding = 0;
	audioPlaySfx(SFX_DASH);
	if (ground)
		spawnDashSmoke(&player);
	else
		spawnAirDashSpark(&player);
}

void playerZeroUpdateProfile(Player& player)
{
	if (player.dashing && !player.dashJump)
		player.zeroLowProfile = true;
	else if (player.zeroLowProfile)
	{
		// Keep the smaller body if the dash ends underneath solid ground.
		constexpr float half = PLAYER_HITBOX_WIDTH * 0.5f;
		player.zeroLowProfile = worldBoxSolid(player.x - half, player.y - PLAYER_HITBOX_HEIGHT,
		                                       player.x + half, player.y - playerBodyHeight(player));
	}
}

const char* playerZeroAnimation(const Player& player)
{
	if (const char* saber = weaponsZero::saberPose())
		return saber;
	const bool shooting = player.shooting != 0;
	switch (player.state)
	{
		case PLAYER_HURT: return "normalDamage";
		case PLAYER_DEAD: return "dying";
		case PLAYER_WALL_JUMP: return shooting ? "jumpOffWallWhileShooting" : "jumpOffWall";
		case PLAYER_WALL_SLIDE:
			if (shooting)
				return player.wallSlideTimer < WALL_DRAG_INTRO_FRAMES ? "wallDragWhileShooting" : "midWallDragWhileShooting";
			return player.wallSlideTimer < WALL_DRAG_INTRO_FRAMES ? "wallDrag" : "midWallDrag";
		case PLAYER_LADDER:
			if (player.ladderPose == LADDER_TOP_UP)
				return "topOfLadderClimbUp";
			if (player.ladderPose == LADDER_TOP_DOWN)
				return "topOfLadderClimbDown";
			if (shooting)
				return "climbLadderWhileShooting";
			return player.ladderPose == LADDER_START ? "startClimbLadder" : "climbLadder";
		case PLAYER_DASH:
			if (shooting)
				return player.dashAnimTimer > 0 ? "startDashWhileShooting" : "midDashWhileShooting";
			return player.dashAnimTimer > 0 ? "startDashing" : "midDash";
		case PLAYER_JUMP:
		case PLAYER_FALL:
			if (player.airAnim == PLAYER_AIR_ANIM_FALL)
				return shooting ? "fallWhileShooting" : "fall";
			if (shooting)
				return player.zeroAirJump || player.fromWall ? "inAirJumpWhileShooting" : "jumpWhileShooting";
			return player.zeroAirJump || player.fromWall ? "inAirJump" : "jump";
		default:
			if (player.dashEndTimer)
				return shooting ? "endDashingWhileShooting" : "endDashing";
			if (player.landTimer && player.state == PLAYER_IDLE)
				return shooting ? "landingWhileShooting" : "landing";
			if (player.state == PLAYER_RUN)
				return shooting ? "runWhileShooting" : "run";
			if (shooting)
				return "shooting";
			return player.hp <= LOW_ENERGY_HP ? "idleLowEnergy" : "idle";
	}
}
