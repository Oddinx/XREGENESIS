/* The core movement of X, ported from the movement script of the original
 * game (Regenesisresources/scripts/Player/player.gd).
 *
 * The script of the original game runs its rules in this order:
 *
 *   1. the gravity
 *   2. the jump
 *   3. the movement to the side
 *   4. the slide down a wall
 *   5. the dash
 *
 * The movement to the side is done after the jump, because the jump of the
 * original game decides how fast X moves through the air: a jump out of a
 * dash keeps the speed of the dash, and the jump off a wall pushes X away
 * from the wall until he has travelled PUSH_OFF_WALL_DISTANCE pixels.  Only
 * after that the player gets the control back, which is what makes the
 * climbing along a wall work.
 */
#include <math.h>
#include <string.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "game_state.h"
#include "player.h"
#include "player_afterimage.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"
#include "weapons_zero.h"

#include "player_internal.h"
#include "player_hadouken.h"
#include "player_kick.h"
#include "player_punch.h"
#include "ladder.h"

void playerReset(Player* p)
{
	const Stage* stage = stageGet();
	playerResetAt(p, stage ? (float)stage->spawnX : 0.0f,
	              stage ? (float)stage->spawnY : 0.0f);
}

static void initPlayerMovement(Player& player)
{
	player.dashArmed = player.jumpPossible = 1;
	player.canAirJump = gameStateIsZeroActive() || (gameState.upgradesUnlocked & UPGRADE_LEG2) != 0;
	player.wallDir = 1;
	player.state = player.onGround ? PLAYER_IDLE : PLAYER_FALL;
}

void playerResetAt(Player* p, float x, float y)
{
	playerAfterimagesReset();
	memset(p, 0, sizeof(*p));
	p->x = x;
	p->y = y;
	p->facing = 1;
	p->hp = p->maxHp = gameStateMaxHp();
	p->onGround = 1;
	if (stageGet())
	{
		/* An authored spawn can intersect the port's pixel-mask floor. */
		float left = x - PLAYER_HITBOX_WIDTH * 0.5f;
		float right = x + PLAYER_HITBOX_WIDTH * 0.5f;
		for (int step = 0; step < PLAYER_STEP_UP &&
		     worldBoxSolid(left, p->y - PLAYER_HITBOX_HEIGHT, right, p->y); ++step)
			p->y -= 1.0f;
		p->onGround = standsOnGround(p);
	}
	initPlayerMovement(*p);
	playerHadoukenReset();
	playerEffectsInit();
}

bool playerCanSwapCharacter(const Player& player)
{
	return player.hp > 0 && player.state == PLAYER_IDLE && player.onGround &&
	       !player.hurtTimer && !player.ladder && !player.jumping && !player.wallSliding &&
	       !player.pushingOff && !player.wallJumpWait && !player.dashing && !player.dashEndTimer &&
	       !player.zeroLowProfile && !player.punchTicks && !player.punchRecovery &&
	       !player.kickActive && !player.kickRecovery && !player.hadoukenTicks &&
	       (!gameStateIsZeroActive() || !weaponsZero::saberPose());
}

void playerResetForSwap(Player& player, int hp)
{
	playerAfterimagesReset();
	Player incoming = {};
	incoming.x = player.x;
	incoming.y = player.y;
	incoming.facing = player.facing;
	incoming.onGround = player.onGround;
	incoming.onLeftWall = player.onLeftWall;
	incoming.onRightWall = player.onRightWall;
	incoming.invulnTimer = player.invulnTimer;
	incoming.maxHp = player.maxHp;
	incoming.hp = hp;
	initPlayerMovement(incoming);
	player = incoming;
}

void playerHeal(Player* p, int amount)
{
	if (p->hp <= 0 || amount <= 0)
		return;

	int missing = p->maxHp - p->hp;
	p->hp += amount < missing ? amount : missing;
}

void playerStartDeath(Player* p)
{
	playerAfterimagesReset();
	if (gameStateIsZeroActive())
		weaponsZero::cancel();
	audioSetChargeLoop(false);
	p->hp = 0;
	p->deathTimer = PLAYER_DEATH_TICKS;
	p->state = PLAYER_DEAD;
	p->vx = p->vy = 0.0f;
	p->ladder = 0;
	p->shooting = p->shootTimer = 0;
	p->hadoukenTicks = 0;
	p->hadoukenShotPending = false;
	p->invulnTimer = 0;
}

bool playerDamage(Player* p, int dmg, float sourceX)
{
	if (gameState.debugInvincible || p->invulnTimer > 0 || p->punchTicks || p->punchRecovery ||
	    p->kickActive || p->kickRecovery || p->hp <= 0 || dmg <= 0)
		return false;

	const bool zero = gameStateIsZeroActive();
	if (zero && weaponsZero::diveProtected())
		return false;
	const bool chestArmor = !zero && (gameState.upgradesUnlocked & UPGRADE_CHEST) != 0;
	if (chestArmor)
	{
		dmg = (int)lroundf(dmg * 0.5f);
		if (dmg < 1)
			dmg = 1;
	}
	audioSetChargeLoop(false);
	audioPlaySfx(SFX_HURT);
	p->hp -= dmg;
	const bool wasClimbing = p->ladder != 0;
	p->ladder = 0;
	p->shooting = p->shootTimer = 0;
	p->hadoukenTicks = 0;
	p->hadoukenShotPending = false;
	if (p->hp <= 0)
	{
		playerStartDeath(p);
		return true;
	}

	p->state = PLAYER_HURT;
	p->hurtTimer = chestArmor ? 12 : PLAYER_HURT_FRAMES; // Zero also uses 0.4 s.
	p->invulnTimer = PLAYER_INVULN_FRAMES; // 0.4 s of hurt plus 1.5 s.
	if (zero)
	{
		weaponsZero::cancel();
		// player_zero.gd only applies horizontal recoil in PvP.
		p->vx = 0.0f;
		p->vy = wasClimbing ? 0.0f : PLAYER_KNOCKBACK_Y;
		p->onGround = 0;
		p->jumpPossible = 1;
		p->zeroDashBuffer = p->zeroFallDelay = 0;
		p->zeroAirJump = false;
	}
	else if (!chestArmor)
	{
		int hitDirection = sourceX == p->x ? p->facing : (sourceX > p->x ? 1 : -1);
		p->vx = -hitDirection * PLAYER_KNOCKBACK_X;
		p->vy = PLAYER_KNOCKBACK_Y;
		p->onGround = 0;
	}
	p->jumping = p->falling = p->fromWall = p->dashJump = 0;
	p->dashing = p->wallSliding = p->pushingOff = p->wallJumpWait = 0;
	p->dashTimer = p->dashAnimTimer = p->dashEndTimer = p->dashOffEdge = 0;
	p->landTimer = p->wallJumpTimer = p->pushOffTimer = p->jumpBuffer = 0;
	p->wallSlideTimer = p->wallCoyote = p->wallJumpCool = p->wallDragCool = 0;
	return true;
}

void playerKill(Player* p, float sourceX)
{
	if (gameState.debugInvincible || p->hp <= 0)
		return;
	p->invulnTimer = 0;
	p->punchTicks = p->punchRecovery = 0;
	p->kickActive = false;
	p->kickRecovery = p->kickLandTimer = 0;
	if (gameStateIsZeroActive())
		weaponsZero::cancel();
	playerDamage(p, p->maxHp, sourceX);
}

static void tickTimers(Player* p, const PlayerInput* input, int dir)
{
	/* ---------------------------------------------------------------- */
	/* the timers of the states run down                                 */
	/* ---------------------------------------------------------------- */
	if (p->dashTimer > 0)
		p->dashTimer--;
	if (p->dashAnimTimer > 0)
		p->dashAnimTimer--;
	if (p->dashEndTimer > 0)
		p->dashEndTimer--;
	if (p->landTimer > 0)
		p->landTimer--;
	if (p->wallCoyote > 0)
		p->wallCoyote--;
	if (p->wallJumpCool > 0)
		p->wallJumpCool--;
	if (p->wallDragCool > 0)
		p->wallDragCool--;
	if (p->pushOffTimer > 0)
		p->pushOffTimer--;
	if (p->punchCooldown > 0)
		p->punchCooldown--;
	if (p->kickLandTimer > 0)
		p->kickLandTimer--;
	if (p->shootTimer > 0)
	{
		p->shootTimer--;
		if (p->shootTimer == 0)
			p->shooting = 0;
	}
	if (p->wallSliding)
		p->wallSlideTimer++;
	else
		p->wallSlideTimer = 0;

	/* The jump button must be let go before a new jump is possible. */
	if (!input->jumpHeld)
		p->jumpPossible = 1;

	/* The press of the jump button is remembered for a moment, so that a
	 * jump that is pressed a little too early still works. */
	if (input->jumpPressed)
		p->jumpBuffer = PLAYER_JUMP_BUFFER_FRAMES;
	else if (p->jumpBuffer > 0)
		p->jumpBuffer--;

	/* The dash has to be let go before it can be used again. */
	if (!input->dashHeld)
		p->dashArmed = 1;

	/* X looks where he walks, but a dash and a jump off a wall keep
	 * their own direction. */
	if (dir != 0 && !p->dashing && !p->pushingOff && !p->wallJumpWait)
		p->facing = dir;
}

static void applyGravity(Player* p, float dt, bool zero)
{
	/* ---------------------------------------------------------------- */
	/* 1. the gravity                                                    */
	/* ---------------------------------------------------------------- */
	if (p->onGround)
	{
		/* X stands on the floor, the gravity does not work. */
		p->falling = 0;
		p->jumping = 0;
	}
	else if (p->dashing)
	{
		/* the dash holds X in the air */
		p->vy = 0.0f;
	}
	else if (p->wallJumpWait)
	{
		/* The kick of the wall jump freezes X in the air for a few
		 * frames, this is the jumpOffWall of the original game. */
		p->vy = 0.0f;
	}
	else if (p->wallSliding)
	{
		// startWallDragTimer holds the player in place for 0.14 s.
		constexpr int WALL_DRAG_PAUSE_TICKS = 9;
		p->vy = p->wallSlideTimer < WALL_DRAG_PAUSE_TICKS ? 0.0f : PLAYER_WALLDRAG_SPEED;
		p->falling = 0;
	}
	else if (zero && p->zeroFallDelay > 0)
	{
		--p->zeroFallDelay;
		p->falling = 1;
	}
	else
	{
		p->vy += PLAYER_GRAVITY * dt;
		if (p->vy > PLAYER_MAX_FALL_SPEED)
			p->vy = PLAYER_MAX_FALL_SPEED;
		p->falling = 1;
	}
}

static void updateJump(Player* p, const PlayerInput* input, int dir, bool zero)
{
	const bool canDoubleJump = zero || (gameState.upgradesUnlocked & UPGRADE_LEG2) != 0;
	if (canDoubleJump && (p->onGround || p->onLeftWall || p->onRightWall))
		p->canAirJump = true;
	const bool jumpRequested = input->jumpPressed || p->jumpBuffer > 0;
	// RayCastUp3/4 reach 36 px above the feet in player.tscn.
	constexpr float AIR_JUMP_HEADROOM = 36.0f - PLAYER_HITBOX_HEIGHT;
	const bool airJumpReady = canDoubleJump && p->canAirJump && !p->onGround && !p->wallJumpWait;
	const bool clearAbove = !jumpRequested || !p->jumpPossible || (!zero && !airJumpReady) ||
	                        !worldBoxSolid(p->x - PLAYER_HITBOX_WIDTH * 0.5f,
	                                       p->y - PLAYER_HITBOX_HEIGHT - AIR_JUMP_HEADROOM,
	                                       p->x + PLAYER_HITBOX_WIDTH * 0.5f,
	                                       p->y - playerBodyHeight(*p));
	const bool airJump = airJumpReady && jumpRequested && p->jumpPossible && clearAbove;
	int wallKickDirection = 0;
	if (jumpRequested && !p->onGround && !p->dashing && p->wallJumpCool == 0 && !p->wallJumpWait)
	{
		if (!zero)
			wallKickDirection = playerWallKickDirection(*p);
		else if (p->onLeftWall || p->onRightWall || p->wallCoyote > 0)
			wallKickDirection = p->wallDir;
	}
	/* ---------------------------------------------------------------- */
	/* 2. the jump                                                       */
	/* ---------------------------------------------------------------- */
	if (wallKickDirection != 0)
	{
		/* The kick pose starts immediately. The launch follows six ticks later. */
		p->vx = 0.0f;
		p->vy = 0.0f;
		p->wallJumpWait = 1;
		p->wallJumpTimer = PLAYER_WALL_JUMP_KICK_FRAMES;
		p->wallJumpDir = wallKickDirection;
		p->wallCoyote = 0;
		p->pushingOff = 0;
		p->wallSliding = 0;
		p->jumping = 0;
		p->falling = 0;
		p->jumpPossible = 0;
		p->jumpBuffer = 0;
		p->zeroAirJump = false;
		/* X turns to the wall he jumps off. */
		p->facing = -p->wallJumpDir;
		/* The sparks of the wall that X kicks off.  The kick of the wall
		 * jump has no smoke: the smoke of the wall only runs down the
		 * wall while X slides down it. */
		if (zero || playerWallKickTouchesAtSpark(*p, wallKickDirection))
			spawnWallSpark(p, p->y - 16.0f);
	}
	else if (p->wallJumpWait)
	{
		/* The kick of the wall jump.  The frames run down and then
		 * X leaves the wall. */
		p->wallJumpTimer--;
		if (p->wallJumpTimer <= 0)
		{
			p->wallJumpWait = 0;
			p->jumping = 1;
			p->falling = 0;
			p->fromWall = 1;
			p->pushingOff = 1;
			p->wallJumpCool = PLAYER_WALL_JUMP_COOLDOWN_FRAMES;
			p->wallDragCool = PLAYER_WALL_DRAG_COOLDOWN_FRAMES;
			p->pushOffTimer = PLAYER_PUSH_OFF_WALL_FRAMES;
			p->kickSpent = false;
			p->vy = PLAYER_JUMP_VELOCITY;
			/* The Godot wall-kick uses X's jump sample. */
			audioPlaySfx(SFX_JUMP);

			if (input->dashHeld)
			{
				/* The dash button turns the jump off the wall into
				 * a dash jump: X keeps the speed of the dash. */
				p->vx = (float)p->wallJumpDir * PLAYER_DASH_SPEED;
				p->dashJump = 1;
				p->dashArmed = 0;
			}
			else
			{
				p->vx = (float)p->wallJumpDir * PLAYER_SPEED;
				p->dashJump = 0;
			}
			p->pushOffX = p->x;
		}
	}
	else if (p->pushingOff && !airJump)
	{
		/* X is pushed away from the wall.  The player has no control
		 * until he has travelled PUSH_OFF_WALL_DISTANCE pixels, so
		 * that X leaves the wall in a clear line. */
		p->vx = (float)p->wallJumpDir *
		        (p->dashJump ? PLAYER_DASH_SPEED : PLAYER_SPEED);

		if ((p->vx < 0.0f && p->onLeftWall) ||
		    (p->vx > 0.0f && p->onRightWall))
		{
			/* X ran into another wall. */
			p->pushingOff = 0;
			p->vx = 0.0f;
		}
		else if (p->pushOffTimer == 0 ||
		         fabsf(p->x - p->pushOffX) >
		         (float)(PLAYER_PUSH_OFF_WALL_DISTANCE +
		                 (input->dashHeld ? PLAYER_PUSH_OFF_WALL_DASH_BONUS : 0)))
		{
			/* The push off the wall is over, the player has the
			 * control back and may steer X back onto the wall. */
			p->pushingOff = 0;
			if (dir == 0)
				p->vx = 0.0f;
		}
	}
	else if (jumpRequested && p->jumpPossible && (!zero || clearAbove) &&
	         (p->onGround || airJump || (gameState.debugInfJump && input->jumpPressed)))
	{
		if (airJump)
		{
			p->canAirJump = false;
			spawnAirJumpSpark(p);
		}
		p->zeroAirJump = zero && airJump;
		p->pushingOff = 0;
		p->jumping = 1;
		p->falling = 0;
		p->fromWall = 0;
		p->jumpPossible = 0;
		p->jumpBuffer = 0;
		p->onGround = 0;
		p->vy = PLAYER_JUMP_VELOCITY;
		audioPlaySfx(SFX_JUMP);

		if (p->dashing || input->dashHeld)
		{
			/* The dash becomes a dash jump: X keeps the speed of the
			 * dash in the air until he lands. */
			p->dashing = 0;
			p->dashTimer = 0;
			p->dashAnimTimer = 0;
			p->dashJump = 1;
			p->dashArmed = 0;
		}
	}

	/* Both jumps share the release cap once the forced push ends. */
	if (p->jumping && !input->jumpHeld && !p->pushingOff && !p->wallJumpWait &&
	    p->vy < PLAYER_EARLY_CAP_RELEASE)
	{
		p->vy = PLAYER_EARLY_CAP_RELEASE;
	}
}

static void updateSideways(Player* p, int dir)
{
	/* ---------------------------------------------------------------- */
	/* 3. the movement to the side                                       */
	/* ---------------------------------------------------------------- */
	if (!p->dashing && !p->pushingOff && !p->wallJumpWait)
	{
		if (dir == 0)
		{
			/* X comes to a standstill, he keeps no momentum */
			p->vx = 0.0f;
		}
		else if (p->onGround && !p->jumping)
		{
			p->vx = (float)dir * PLAYER_SPEED;
		}
		else
		{
			/* In the air X follows the direction that is pressed, also
			 * while he rises.  A jump out of a dash keeps the speed
			 * of the dash, a jump off a wall may be steered back onto
			 * the wall right away. */
			p->vx = (float)dir *
			        (p->dashJump ? PLAYER_DASH_SPEED : PLAYER_SPEED);
		}
	}
}

static void updateWallSlide(Player* p, const PlayerInput* input, bool zero)
{
	/* ---------------------------------------------------------------- */
	/* 4. the slide down a wall                                          */
	/* ---------------------------------------------------------------- */
	if (!p->pushingOff && !p->wallJumpWait)
	{
		int slide = 0;
		if (input->left && p->onLeftWall)
			slide = 1;
		if (input->right && p->onRightWall)
			slide = 1;

		if (slide && !p->onGround && !p->dashing && p->vy >= 0.0f &&
		    p->wallDragCool == 0)
		{
			if (!p->wallSliding)
			{
				/* the slide starts from a standstill */
				p->vy = 0.0f;
				p->jumping = 0;
				if (zero)
					spawnWallSpark(p, p->y - 18.0f);
				p->wallStartY = 9999.0f;
				p->wallSmokeCool = 0;
			}
			p->wallSliding = 1;
			p->falling = 0;
			/* the slide down a wall ends a dash jump */
			p->dashJump = 0;

			/* The smoke stays where it appears and leaves a trail.  The
			 * original game starts it after X slid 20 pixels down from
			 * his highest place, then repeats it every 0.05 s. */
			if (p->y < p->wallStartY)
				p->wallStartY = p->y;
			if (p->wallSmokeCool > 0)
				--p->wallSmokeCool;
			if (p->wallSmokeCool == 0 && p->y - p->wallStartY > 20.0f)
			{
				spawnWallSmoke(p);
				p->wallSmokeCool = 3;
			}
		}
		else if (p->wallSliding && !p->onGround)
		{
			// Godot turns X away if the initial contact pose has already played.
			constexpr int WALL_DRAG_CONTACT_TICKS = 3; // wallDrag frame 0 is 50 ms.
			if (!zero && !input->left && !input->right && p->wallSlideTimer >= WALL_DRAG_CONTACT_TICKS)
				p->facing = -p->facing;
			p->wallSliding = 0;
			p->wallDragCool = PLAYER_WALL_DRAG_COOLDOWN_FRAMES;
			p->pushingOff = 0;
		}
	}
}

bool playerCanStartAirDash(const Player& player)
{
	if (player.onGround || player.dashJump || player.wallJumpWait)
		return false;
	// The two far wall rays in player.tscn check near the feet and the head.
	constexpr float PROBE = 20.0f;
	const float x = player.x + player.facing * PROBE;
	const float left = fminf(player.x, x), right = fmaxf(player.x, x);
	return !worldBoxSolid(left, player.y - 30.0f, right, player.y - 29.0f) &&
	       !worldBoxSolid(left, player.y - 1.0f, right, player.y);
}

static void updateDash(Player* p, const PlayerInput* input, int dir)
{
	/* ---------------------------------------------------------------- */
	/* 5. the dash                                                       */
	/* ---------------------------------------------------------------- */
	constexpr int AIR_DASH_FRAMES = 22; // player.gd uses 0.36 s in the air.
	if (input->dashPressed && p->dashArmed && !p->dashing && p->dashEndTimer == 0 && !p->pushingOff)
	{
		const bool air = (gameState.upgradesUnlocked & UPGRADE_LEG) && playerCanStartAirDash(*p);
		if (air || (p->onGround && !p->jumping && !p->falling))
		{
			p->dashing = 1;
			p->dashArmed = 0;
			p->dashTimer = air ? AIR_DASH_FRAMES : PLAYER_DASH_FRAMES;
			p->dashAnimTimer = PLAYER_DASH_START_FRAMES;
			p->vx = (float)p->facing * PLAYER_DASH_SPEED;
			audioPlaySfx(SFX_DASH);
			if (air)
			{
				p->dashJump = 1;
				p->vy = 0.0f;
				p->jumping = p->falling = p->wallSliding = 0;
				spawnAirDashSpark(p);
			}
			else
			{
				spawnDashSpark(p);
				spawnDashSmoke(p);
			}
		}
	}

	if (p->dashing && p->dashJump)
	{
		const bool wall = p->facing < 0 ? p->onLeftWall : p->onRightWall;
		if (p->onGround || wall || p->dashTimer == 0 || !input->dashHeld ||
		    (dir != 0 && dir != p->facing))
		{
			p->dashing = p->dashTimer = p->dashAnimTimer = 0;
			p->dashJump = p->falling = !p->onGround;
			if (wall || p->onGround)
				p->vx = 0.0f;
		}
		return;
	}

	if (p->dashing)
	{
		if (p->dashOffEdge > 0)
		{
			/* The dash runs over the edge of a platform: X hangs in the
			 * air for a moment and then falls down, but he keeps the
			 * speed of the dash. */
			p->dashOffEdge--;
			if (p->dashOffEdge == 0)
			{
				p->dashing = 0;
				p->vx = 0.0f;
				p->vy = 0.0f;
				p->dashJump = 1;
				p->falling = 1;
			}
			else if (!input->dashHeld)
			{
				/* the dash button was let go */
				p->dashing = 0;
				p->dashTimer = 0;
				p->vx = 0.0f;
				p->dashEndTimer = PLAYER_DASH_END_FRAMES;
			}
		}
		else
		{
			/* the dash ends when its time is up, when the button is let
			 * go or when the other direction is pressed */
			int stop = 0;
			int timedOut = 0;

			if (p->dashTimer <= 0)
			{
				stop = 1;
				timedOut = 1;
			}
			if (!input->dashHeld)
			{
				stop = 1;
				timedOut = 0;
			}
			if (dir != 0 && dir != p->facing)
			{
				stop = 1;
				timedOut = 0;
			}

			if (stop)
			{
				p->dashing = 0;
				p->dashTimer = 0;
				p->dashOffEdge = 0;

				if (timedOut && dir != 0)
				{
					/* The dash ran out while the button is still held and
					 * X keeps running.  The original game does not stop X
					 * dead in that case: he goes on with his speed, which
					 * sinks back to the speed of the run.  The picture of
					 * the end of the dash is not shown here, so the picture
					 * of the run does not flicker with it, and the dash may
					 * not be used again before the button is let go. */
					p->dashEndTimer = 0;
					p->vx = lerpf(p->vx, (float)p->facing * PLAYER_SPEED,
					              PLAYER_MOVEMENT_WEIGHT);
					p->dashArmed = 0;
				}
				else
				{
					/* The button was let go, or the other direction was
					 * pressed: X stops dead and the picture of the end of
					 * the dash is shown while he comes to a stop. */
					p->dashEndTimer = PLAYER_DASH_END_FRAMES;
					p->vx = 0.0f;
				}

				if (dir != 0)
					p->facing = dir;
			}
			else
			{
				if (!p->onGround && !p->dashJump && !p->pushingOff &&
				    !p->jumping)
				{
					/* the dash leaves the floor */
					p->dashOffEdge = PLAYER_DASH_OFF_EDGE_FRAMES;
					p->dashTimer = 0;
				}
				p->vx = lerpf(p->vx, (float)p->facing * PLAYER_DASH_SPEED,
				              PLAYER_MOVEMENT_WEIGHT);

				/* The dash leaves a trail of smoke.  The original game
				 * lets the smoke appear every 0.06 s. */
				if (p->dashTimer % 4 == 0)
					spawnDashSmoke(p);
			}
		}
	}
}

static void updateState(Player* p)
{
	/* The picture of X in the air follows his speed, not the sign of it:
	 * the original game shows the fall while X moves down faster than
	 * PLAYER_AIR_ANIM_SPEED and the jump while he rises faster than that.
	 * Between the two the picture that was shown stays, so a shot that
	 * is fired around the top of a jump cannot make X flicker between
	 * the two pictures. */
	if (p->onGround)
		p->airAnim = PLAYER_AIR_ANIM_JUMP;
	else if (p->vy > PLAYER_AIR_ANIM_SPEED)
		p->airAnim = PLAYER_AIR_ANIM_FALL;
	else if (p->vy < -PLAYER_AIR_ANIM_SPEED)
		p->airAnim = PLAYER_AIR_ANIM_JUMP;

	if (p->wallJumpWait || p->pushingOff)
		p->state = PLAYER_WALL_JUMP;
	else if (p->dashing)
		p->state = PLAYER_DASH;
	else if (p->onGround)
		p->state = (p->vx != 0.0f) ? PLAYER_RUN : PLAYER_IDLE;
	else if (p->wallSliding)
		p->state = PLAYER_WALL_SLIDE;
	else if (p->vy < 0.0f)
		p->state = PLAYER_JUMP;
	else
		p->state = PLAYER_FALL;
}

void playerUpdate(Player* p, const PlayerInput* input, float dt, bool controlsLocked)
{
	const bool zero = gameStateIsZeroActive();
	// Save last frame's feet for the sweep before applying this frame's lift carry.
	float prevFeetY = p->y;
	if (p->onGround && p->hp > 0)
	{
		float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
		p->y += propsRideDelta(p->x - halfW, p->x + halfW, p->y, false);
	}
	int dir = 0;
	int wasOnGround = p->onGround;

	if (p->hp <= 0)
		return;

	if (p->invulnTimer > 0)
		p->invulnTimer--;
	if (controlsLocked)
	{
		p->punchTicks = p->punchRecovery = 0;
		p->kickActive = false;
		p->kickRecovery = p->kickLandTimer = 0;
		p->hadoukenTicks = p->hadoukenBuffer = 0;
		p->hadoukenShotPending = false;
		p->ladder = 0;
		p->vx = 0.0f;
		p->vy = wasOnGround ? 0.0f : fminf(p->vy + PLAYER_GRAVITY * dt, PLAYER_MAX_FALL_SPEED);
		p->jumping = p->fromWall = p->dashJump = 0;
		p->dashing = p->dashOffEdge = p->wallSliding = p->pushingOff = p->wallJumpWait = 0;
		p->dashTimer = p->dashAnimTimer = p->dashEndTimer = p->landTimer = 0;
		p->jumpBuffer = p->wallCoyote = p->shooting = p->shootTimer = 0;
		if (zero)
		{
			weaponsZero::cancelSaber();
			p->zeroDashBuffer = p->zeroFallDelay = 0;
			p->zeroAirJump = false;
			playerZeroUpdateProfile(*p);
		}
		if (p->hurtTimer > 0)
			--p->hurtTimer;
		moveAndCollide(p, dt, wasOnGround, prevFeetY);
		p->falling = !p->onGround;
		p->state = p->onGround ? PLAYER_IDLE : PLAYER_FALL;
		return;
	}
	if (p->hurtTimer > 0)
	{
		p->hurtTimer--;
		if (zero)
			playerZeroUpdateProfile(*p);
		p->vy = fminf(p->vy + PLAYER_GRAVITY * dt, PLAYER_MAX_FALL_SPEED);
		moveAndCollide(p, dt, wasOnGround, prevFeetY);
		p->state = PLAYER_HURT;
		return;
	}

	if (input->right)
		dir = 1;
	else if (input->left)
		dir = -1;

	tickTimers(p, input, dir);
	PlayerInput zeroMovement;
	if (zero)
	{
		zeroMovement = *input;
		weaponsZero::prepare(*p, zeroMovement, dir);
		input = &zeroMovement;
		dir = input->right ? 1 : input->left ? -1 : 0;
	}
	if (!zero && (playerUpdatePunch(*p, *input, dt, wasOnGround, prevFeetY) ||
	              playerUpdateKick(*p, *input, dt, wasOnGround, prevFeetY) ||
	              playerUpdateHadouken(*p, *input, dt, wasOnGround, prevFeetY)))
		return;
	if (ladderUpdate(*p, *input, dt))
	{
		p->zeroAirJump = false;
		p->zeroDashBuffer = p->zeroFallDelay = 0;
		if (!p->ladder)
			updateState(p);
		return;
	}
	applyGravity(p, dt, zero);
	updateJump(p, input, dir, zero);
	updateSideways(p, dir);
	updateWallSlide(p, input, zero);
	if (zero)
	{
		playerZeroDash(*p, *input, dir);
		playerZeroUpdateProfile(*p);
		weaponsZero::applySaberMotion(*p);
	}
	else
		updateDash(p, input, dir);

	moveAndCollide(p, dt, wasOnGround, prevFeetY);
	if (zero)
		weaponsZero::afterMove(*p);
	// Godot starts FALL_DELAY (0.03 s) whenever Zero leaves the floor, including jumps.
	if (zero && wasOnGround && !p->onGround)
		p->zeroFallDelay = 2;
	updateState(p);
}
