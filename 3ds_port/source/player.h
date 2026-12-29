/* The core movement of X.
 *
 * The constants and the rules in this file come from the movement script of
 * the original game, Regenesisresources/scripts/Player/player.gd, so that X
 * runs, jumps, dashes and slides down a wall the same way as in the original.
 *
 * Nothing here allocates memory: every value lives in the structures below
 * and the room is a fixed table of solid blocks.
 */
#pragma once

#include <stdint.h>

/* The hitbox of X.  The original uses a rectangle of 14 by 14 pixels for the
 * upper body and a polygon of 14 by 16 pixels for the legs, which together
 * form a box of 14 by 30 pixels.  The position of X is the middle of his
 * feet, so the box reaches from y - 30 to y. */
#define PLAYER_HITBOX_WIDTH   14.0f
#define PLAYER_HITBOX_HEIGHT  30.0f
// The port stores the hitbox center, 19 px to the right of the Godot Player origin.
constexpr float PLAYER_GODOT_X_OFFSET = 19.0f;

/* The movement constants of the original game. */
#define PLAYER_SPEED                90.0f
#define PLAYER_DASH_SPEED          210.0f
#define PLAYER_JUMP_VELOCITY      (-300.0f)
#define PLAYER_GRAVITY              900.0f
#define PLAYER_MAX_FALL_SPEED       345.0f
#define PLAYER_EARLY_CAP_RELEASE    (-10.0f)
#define PLAYER_WALLDRAG_SPEED       100.0f
#define PLAYER_FLOOR_SETTLE_SPEED    60.0f
#define PLAYER_MOVEMENT_WEIGHT        0.7f
#define PLAYER_WALL_JUMP_KICK_FRAMES  6

/* The frames the dash and the landing last. */
#define PLAYER_DASH_FRAMES      31   /* the dash timer of the original: 0.51 s */
#define PLAYER_DASH_START_FRAMES 6   /* the dash timer of the original: 0.1 s */
#define PLAYER_DASH_END_FRAMES   6
#define PLAYER_LANDING_FRAMES    6   /* the landing timer of the original: 0.1 s */

/* The frames the dash hangs in the air when it runs over the edge of a
 * platform.  This is the dashOffEdgeTimer of the original: 0.02 s. */
#define PLAYER_DASH_OFF_EDGE_FRAMES 2

/* The frames the press of the jump button is remembered, so that a jump
 * that is pressed a moment too early still works.  This is the
 * JUMP_BUFFER_TIME of the original: 0.09 s. */
#define PLAYER_JUMP_BUFFER_FRAMES 5

/* The reach of the probe that looks for a wall beside X.  The collision
 * pushes X out of the wall by a fraction of a pixel, so the probe reaches a
 * little into the block to see the wall anyway. */
#define PLAYER_WALL_PROBE        2.0f

/* The frames a wall is remembered after X has left it, so that the jump off
 * the wall still works when the button is pressed a moment too late. */
#define PLAYER_WALL_COYOTE_FRAMES 4

/* The frames after a jump off a wall before another one is possible.  This
 * is the canWallJumpAgainTimer of the original: 0.1 s. */
#define PLAYER_WALL_JUMP_COOLDOWN_FRAMES 6

/* The frames after a slide down a wall before another one is possible.  This
 * is the canWallDragAgainTimer of the original: 0.1 s. */
#define PLAYER_WALL_DRAG_COOLDOWN_FRAMES 6

/* The distance X has to travel away from a wall before the push off the
 * wall is over.  This is the PUSH_OFF_WALL_DISTANCE of the original.  While
 * the dash button is held the original uses five pixels more, so that the
 * dash jump may travel further before the player gets the control back. */
#define PLAYER_PUSH_OFF_WALL_DISTANCE 8
#define PLAYER_PUSH_OFF_WALL_DASH_BONUS 5

/* The frames the push off the wall may last.  This is the
 * pushOffWallRedunTimer of the original: 0.3 s. */
#define PLAYER_PUSH_OFF_WALL_FRAMES 18

/* The speed at which the picture of X in the air changes.  This is the
 * vertical_threshold of player_sprite.gd: the fall is shown while X moves
 * down faster than that and the jump while he rises faster than that.  In
 * between the picture stays the same, so it cannot flicker around the top of
 * a jump. */
#define PLAYER_AIR_ANIM_SPEED  20.0f
#define PLAYER_AIR_ANIM_JUMP     0
#define PLAYER_AIR_ANIM_FALL     1

/* The number of pixels X may climb in one step while he walks.  The highway
 * of the stage has ramps and small steps, and they must not stop him. */
#define PLAYER_STEP_UP   4

/* The number of pixels X may fall in one step while he walks, so that a
 * small step of the highway does not throw him into the air. */
#define PLAYER_STEP_DOWN 4

#define PLAYER_MAX_HP 16

typedef enum
{
	PLAYER_IDLE = 0,
	PLAYER_RUN,
	PLAYER_JUMP,
	PLAYER_FALL,
	PLAYER_DASH,
	PLAYER_WALL_SLIDE,
	PLAYER_WALL_JUMP,
	PLAYER_HURT,
	PLAYER_DEAD,
	PLAYER_LADDER,
	PLAYER_STATE_COUNT
} PlayerState;

typedef struct Player
{
	/* The middle of the feet of X and the speed of the movement. */
	float x;
	float y;
	float vx;
	float vy;

	int facing;         /* -1 looks to the left, 1 looks to the right */
	int onGround;
	int onLeftWall;
	int onRightWall;

	int hp;
	int maxHp;
	int hurtTimer;
	int invulnTimer;
	int deathTimer;

	int jumping;        /* the jump is on its way up */
	int falling;        /* X is falling down */
	int fromWall;       /* the jump came off a wall */
	int dashing;        /* the dash is running */
	int wallSliding;    /* X slides down a wall */
	int dashArmed;      /* the dash button was let go, a new dash may start */
	int dashJump;       /* the jump keeps the speed of the dash */
	int jumpPossible;   /* the jump button must be let go before a new jump */
	int jumpBuffer;     /* the frames the press of the jump is remembered */
	bool canAirJump;    /* second leg upgrade, restored by the floor or a wall */
	int pushingOff;     /* X is pushing away from a wall */
	int wallCoyote;     /* the frames since the last touch of a wall */
	int wallDir;        /* the way away from the last wall: -1 or 1 */
	int wallJumpCool;   /* the frames before another jump off a wall is possible */
	int wallDragCool;   /* the frames before another slide down a wall is possible */
	int shooting;       /* X is firing his buster */
	int shootTimer;     /* the frames the picture of shooting is shown */
	int airAnim;        /* the picture in the air: jump or fall */
	float pushOffX;     /* the place where X left the wall */

	int dashTimer;      /* the frames the dash still runs */
	int dashAnimTimer;  /* the frames of the start of the dash */
	int dashEndTimer;   /* the frames the end of the dash is shown */
	int dashOffEdge;    /* the frames the dash hangs in the air over an edge */
	int wallJumpTimer;  /* the frames of the kick before a jump off a wall */
	int wallJumpWait;   /* the kick of the wall jump is running */
	int wallJumpDir;    /* the way away from the wall of the last wall jump */
	int wallSlideTimer; /* the frames X slides down the wall */
	float wallStartY;   /* the highest place of X since he grabbed the wall */
	int wallSmokeCool;  /* frames until the next puff of wall smoke */
	int wallSmokeAlt;   /* the puffs alternate between two sides */
	int landTimer;      /* the frames the landing is shown */
	int pushOffTimer;   /* the frames the push off the wall may last */
	int ladder;         /* bound ladder index plus one, or zero when detached */
	int ladderPose;
	int ladderTicks;
	float ladderFromY;
	float punchStartY;
	int punchTicks, punchRecovery, punchCooldown;
	bool punchSpent;
	bool kickActive, kickSpent;
	int kickRecovery, kickLandTimer;
	int hadoukenTicks;
	int hadoukenBuffer;
	int hadoukenDir;
	bool hadoukenShotPending;
	uint32_t punchContacts[8];
	int punchContactCount;

	bool zeroAirJump;
	bool zeroLowProfile;
	bool zeroSaberDashSpent;
	int zeroDashBuffer;
	int zeroFallDelay;

	PlayerState state;
} Player;

inline float playerBodyHeight(const Player& player)
{
	// player_zero.tscn keeps the 16 px leg polygon during a ground dash.
	return player.zeroLowProfile ? 16.0f : PLAYER_HITBOX_HEIGHT;
}

typedef struct
{
	int left;
	int right;
	int upHeld;
	int downHeld;
	int upPressed;
	int downPressed;
	int jumpPressed;
	int jumpHeld;
	int dashPressed;
	int dashHeld;
	int shotPressed;
	int shotHeld;
	int secondaryHeld;
	int secondaryPressed;
	bool scripted;      /* a cutscene drives movement and suppresses fire */
} PlayerInput;

/* Put X on the floor of the room. */
void playerReset(Player* p);

/* Restore full health and movement state at a checkpoint. */
void playerResetAt(Player* p, float x, float y);
bool playerCanSwapCharacter(const Player& player);
void playerResetForSwap(Player& player, int hp);

/* Restore health up to maxHp for a living player. */
void playerHeal(Player* p, int amount);

/* Take a hit if X is vulnerable. Returns whether it dealt damage. */
bool playerDamage(Player* p, int dmg, float sourceX);
constexpr int PLAYER_DEATH_POSE_TICKS = 36;
constexpr int PLAYER_DEATH_TICKS = PLAYER_DEATH_POSE_TICKS + 120;
void playerStartDeath(Player* p);

/* Instant lethal hit (crush), ignoring invulnerability frames. */
void playerKill(Player* p, float sourceX);

/* Move X by one step of the given length. */
void playerUpdate(Player* p, const PlayerInput* input, float dt, bool controlsLocked);

/* The name of a state, for the console. */
const char* playerStateName(PlayerState state);

/* The name of the animation that belongs to the current state. */
const char* playerAnimationName(const Player* p);

bool playerAirDashPodDemo(Player& player, int ticks, const char*& pose);
