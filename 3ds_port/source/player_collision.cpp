/* Collision of X with the world: hitbox columns, sideways movement, walls and ground. */
#include <math.h>

#include "audio.h"
#include "boss_beeblader.h"
#include "game_state.h"
#include "ladder.h"
#include "player_internal.h"
#include "props.h"
#include "stage.h"
#include "swamp_gimmicks.h"
#include "vfx.h"
#include "water.h"
#include "weapons_zero.h"

static void playerColumns(float x, int* first, int* last)
{
	float halfWidth = PLAYER_HITBOX_WIDTH * 0.5f;
	*first = (int)floorf(x - halfWidth);
	*last = (int)ceilf(x + halfWidth) - 1;
}

/* The rows of the world that the box of X covers. */
static void playerRows(const Player* p, int* row0, int* row1)
{
	*row0 = (int)floorf(p->y - playerBodyHeight(*p));
	*row1 = (int)ceilf(p->y);
}

/* Is the way free for the box of X between the columns of the world? */
static int blockedColumns(int first, int last, int row0, int row1)
{
	int column;

	for (column = first; column <= last; ++column)
	{
		if (worldColumnSolid(column, row0, row1))
			return 1;
	}
	return 0;
}

/* The rows of the body of X where the original game looks for a wall.
 *
 * The original game has four rays on every side of X: one at his head,
 * one at his chest, one at the middle of his body and one at his feet.
 * The ray at the feet only counts while X is in the air, because the
 * ground of the stage would answer it while he stands on it.
 *
 * Probe three columns beyond each edge of the hitbox. */
#define PLAYER_WALL_ROW_HEAD   (-29.0f)
#define PLAYER_WALL_ROW_CHEST  (-22.0f)
#define PLAYER_WALL_ROW_MIDDLE (-15.0f)
#define PLAYER_WALL_ROW_FEET   (-5.0f)
#undef PLAYER_WALL_PROBE
#define PLAYER_WALL_PROBE 3

static bool wallRayHits(const Player& player, int direction, float yOffset, int reach)
{
	int first, last;
	playerColumns(player.x, &first, &last);
	const int row = (int)floorf(player.y + yOffset);
	const int end = (int)floorf(player.x + direction * reach) + direction;
	for (int column = direction < 0 ? first - 1 : last + 1; column != end; column += direction)
	{
		if (worldClimbableColumn(column, row, row + 1))
			return true;
	}
	return false;
}

int playerWallKickDirection(const Player& player)
{
	// RayCast*Jump reaches 13 px from the origin, farther than wall drag.
	constexpr int JUMP_REACH = 13;
	constexpr float rows[] = { PLAYER_WALL_ROW_HEAD, PLAYER_WALL_ROW_CHEST,
	                           PLAYER_WALL_ROW_MIDDLE, PLAYER_WALL_ROW_FEET };
	if (player.onLeftWall)
		return 1;
	for (float row : rows)
		if (wallRayHits(player, -1, row, JUMP_REACH))
			return 1;
	if (player.onRightWall)
		return -1;
	for (float row : rows)
		if (wallRayHits(player, 1, row, JUMP_REACH))
			return -1;
	return 0;
}

bool playerWallKickTouchesAtSpark(const Player& player, int kickDirection)
{
	// Godot gates the spark on RayCastLeft2/Right2, 9 px from the origin.
	return wallRayHits(player, -kickDirection, PLAYER_WALL_ROW_MIDDLE, 9);
}

/* Is the left or the right side of X against a wall?
 *
 * The wall is the column of the world that lies next to the box of X.
 * The wall is remembered for a few frames, so that the jump off the wall
 * still works when the button is pressed a moment too late. */
static void updateWallFlags(Player* p, int blockedSide)
{
	int rows[4];
	int rowCount;
	int left = 0;
	int right = 0;
	int leftEdge;
	int rightEdge;
	int step;
	int i;

	rows[0] = (int)floorf(p->y + PLAYER_WALL_ROW_HEAD);
	rows[1] = (int)floorf(p->y + PLAYER_WALL_ROW_CHEST);
	rows[2] = (int)floorf(p->y + PLAYER_WALL_ROW_MIDDLE);
	rowCount = 3;
	if (!p->onGround)
	{
		/* The ray at the feet only counts while X is in the air. */
		rows[3] = (int)floorf(p->y + PLAYER_WALL_ROW_FEET);
		rowCount = 4;
	}

	playerColumns(p->x, &leftEdge, &rightEdge);

	/* A corner can block movement between two rays. Confirm that it
	 * still touches the hitbox after the vertical move. */
	if (blockedSide != 0)
	{
		int row0, row1;
		playerRows(p, &row0, &row1);
		if (blockedSide < 0)
			left = worldClimbableColumn(leftEdge - 1, row0, row1);
		else
			right = worldClimbableColumn(rightEdge + 1, row0, row1);
	}

	for (step = 1; step <= PLAYER_WALL_PROBE; ++step)
	{
		for (i = 0; i < rowCount; ++i)
		{
			if (!left && worldClimbableColumn(leftEdge - step, rows[i], rows[i] + 1))
				left = 1;
			if (!right && worldClimbableColumn(rightEdge + step, rows[i], rows[i] + 1))
				right = 1;
		}
		if (left && right)
			break;
	}

	p->onLeftWall = left;
	p->onRightWall = right;

	if (left || right)
	{
		p->wallCoyote = PLAYER_WALL_COYOTE_FRAMES;
		p->wallDir = left ? 1 : -1;
	}
}

/* The row of the ground that holds X up, STAGE_NO_ROW when there is none.
 *
 * The ground of a column is the first solid row at or below the feet of X.
 * A column whose solid part reaches above the feet of X is a wall: it
 * holds nothing up.  The ground that holds X up is the highest of the
 * grounds of the columns of the body of X, so X rests on the top of a
 * ramp instead of sinking into it. */
static int supportRow(const Player* p)
{
	int first, last;
	int row = (int)floorf(p->y);
	int best = STAGE_NO_ROW;
	int column;

	playerColumns(p->x, &first, &last);
	for (column = first; column <= last; ++column)
	{
		int floor = worldColumnFloor(column, row);

		if (floor == STAGE_NO_ROW)
			continue;
		/* A wall reaches above the feet of X and holds nothing up. */
		if (worldSolidPixel(column, floor - 1))
			continue;
		if (best == STAGE_NO_ROW || floor < best)
			best = floor;
	}
	return ladderSupportRow(*p, best);
}

/* Move X to the side.
 *
 * The highway of the stage has ramps and small steps, so X may climb a step
 * of a few pixels while he walks. Return the direction of a wall hit. */
static int moveSideways(Player* p, float dt)
{
	float newX;
	int first;
	int last;
	int row0, row1;
	int step;

	if (p->vx == 0.0f)
		return 0;

	const float requestedX = p->x + p->vx * dt * swamp::gimmicks::horizontalScale(*p);
	newX = beeBladerLimitPlayerX(*p, requestedX);
	playerColumns(newX, &first, &last);
	playerRows(p, &row0, &row1);

	if (!blockedColumns(first, last, row0, row1))
	{
		p->x = newX;
		if (newX != requestedX)
			p->vx = 0.0f;
		return 0;
	}

	/* The way is blocked: X may climb a step of a few pixels while grounded.
	 * Guarding with onGround prevents airborne X from snapping over corners
	 * into hollow wall interiors. */
	if (p->onGround)
	{
		for (step = 1; step <= PLAYER_STEP_UP; ++step)
		{
			float up = p->y - (float)step;
			int up0 = (int)floorf(up - playerBodyHeight(*p));
			int up1 = (int)ceilf(up);

			if (!blockedColumns(first, last, up0, up1))
			{
				p->y = up;
				p->x = newX;
				if (newX != requestedX)
					p->vx = 0.0f;
				return 0;
			}
		}
	}

	/* Walk the leading pixel columns in travel order and set the edge of
	 * the hitbox against the first solid column's near face. */
	int direction = p->vx > 0.0f ? 1 : -1;
	int oldFirst, oldLast;
	playerColumns(p->x, &oldFirst, &oldLast);
	int column = direction > 0 ? oldLast + 1 : oldFirst - 1;
	int end = direction > 0 ? last + 1 : first - 1;
	p->vx = 0.0f;
	for (; column != end; column += direction)
	{
		if (worldColumnSolid(column, row0, row1))
		{
			int wallEdge = direction > 0 ? column : column + 1;
			p->x = (float)wallEdge - (float)direction * PLAYER_HITBOX_WIDTH * 0.5f;
			return direction;
		}
	}
	return 0;
}

/* Is the ground right under the feet of X?
 *
 * The ground of the stage is made of tiles, and the place of the ground is
 * the row where the solid part of the tile begins. */
int standsOnGround(const Player* p)
{
	int support = supportRow(p);

	return support != STAGE_NO_ROW && fabsf((float)support - p->y) < 0.5f;
}

void moveAndCollide(Player* p, float dt, int wasOnGround, float prevFeetY)
{
	swamp::gimmicks::adjustFall(*p, dt, wasOnGround);
	water::adjustFall(*p, dt, wasOnGround);
	/* to the side */
	int blockedSide = moveSideways(p, dt);

	float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
	float liftTop = 0.0f;
	bool liftLanding = !p->wallJumpWait &&
	                   propsMovingDeckLanding(p->x - halfW, p->x + halfW, prevFeetY,
	                                          p->y + p->vy * dt, p->vy >= 0.0f, liftTop);

	/* X may walk down a small step of the highway without falling. */
	if (wasOnGround && !p->wallJumpWait && p->vy == 0.0f && !liftLanding)
	{
		int support = supportRow(p);
		if (support != STAGE_NO_ROW && (float)support > p->y &&
		    (float)support - p->y <= (float)PLAYER_STEP_DOWN)
			p->y = (float)support;
	}

	/* up and down */
	{
		float oldY = p->y;
		float newY = oldY + p->vy * dt;

		p->onGround = 0;

		int floor = p->vy > 0.0f || (liftLanding && p->vy == 0.0f) ?
		            supportRow(p) : STAGE_NO_ROW;
		if (liftLanding && (floor > newY || liftTop <= floor))
		{
			p->y = liftTop;
			p->vy = 0.0f;
			p->onGround = 1;
		}
		else if (p->vy > 0.0f)
		{
			/* the fall */
			if (floor != STAGE_NO_ROW && (float)floor <= newY)
			{
				p->y = (float)floor;
				p->vy = 0.0f;
				p->onGround = 1;
			}
			else
			{
				p->y = newY;
			}
		}
		else if (p->vy < 0.0f)
		{
			/* Sweep every column the head covers. The largest solid
			 * row is the first underside reached while rising. */
			const float bodyHeight = playerBodyHeight(*p);
			float oldHead = oldY - bodyHeight;
			float newHead = newY - bodyHeight;
			int first, last;
			int ceiling = STAGE_NO_ROW;
			int newRow = (int)floorf(newHead);
			int oldRow = (int)ceilf(oldHead) - 1;

			playerColumns(p->x, &first, &last);
			for (int column = first; column <= last; ++column)
			{
				int row = worldColumnCeiling(column, newRow, oldRow);
				if (row != STAGE_NO_ROW &&
				    (ceiling == STAGE_NO_ROW || row > ceiling))
					ceiling = row;
			}
			if (ceiling != STAGE_NO_ROW)
			{
				/* A solid pixel in row y occupies [y, y + 1). */
				p->y = (float)(ceiling + 1) + bodyHeight;
				p->vy = 0.0f;
				p->jumping = 0;
				p->falling = 1;
				if (!gameStateIsZeroActive() && p->fromWall)
					p->pushingOff = 0;
			}
			else
			{
				p->y = newY;
			}
		}
		else if (wasOnGround && !p->wallJumpWait)
		{
			/* X walks over the ground, so he stays on it until he walks
			 * over the edge */
			if (standsOnGround(p))
				p->onGround = 1;
		}
	}

	if (p->onGround && !wasOnGround)
	{
		/* X has landed */
		if (!gameStateIsZeroActive() || !weaponsZero::suppressesNormalLandingSound())
			audioPlaySfx(SFX_LAND);
		p->jumping = 0;
		p->falling = 0;
		p->fromWall = 0;
		p->wallSliding = 0;
		p->pushingOff = 0;
		if (!p->dashing)
			p->dashJump = 0;
		p->wallDragCool = PLAYER_WALL_DRAG_COOLDOWN_FRAMES;
		p->landTimer = PLAYER_LANDING_FRAMES;
	}

	/* the walls that X is against */
	updateWallFlags(p, blockedSide);
}
