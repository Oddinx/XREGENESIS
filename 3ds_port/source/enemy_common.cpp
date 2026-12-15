#include <math.h>

#include "audio.h"
#include "camera.h"
#include "enemy_common.h"
#include "ladder.h"
#include "pickups.h"
#include "props.h"
#include "stage.h"

bool enemyNearView(float x, float y, float margin)
{
	return x >= cameraLeft() - margin && x <= cameraRight() + margin &&
	       y >= cameraTop() - margin && y <= cameraBottom() + margin;
}

bool enemyOverlapsPlayer(const EnemyHurtBox& box, const Player& player)
{
	return fabsf(player.x - box.x) < PLAYER_HITBOX_WIDTH * 0.5f + box.halfW &&
	       fabsf(player.y - PLAYER_HITBOX_HEIGHT * 0.5f - box.y) <
	       PLAYER_HITBOX_HEIGHT * 0.5f + box.halfH;
}

bool enemyWalkerSolid(float x, float feet, const WalkerBody& body)
{
	return worldBoxSolid(x - body.halfW, feet - body.height, x + body.halfW, feet);
}

int enemyWalkerFloor(float x, const WalkerBody& body, int from, int to)
{
	const float left = x - body.halfW, right = x + body.halfW;
	int first = (int)floorf(left);
	int last = (int)ceilf(right) - 1;
	int best = STAGE_NO_ROW;
	for (int col = first; col <= last; ++col)
	{
		if (!worldColumnSolid(col, from, to + 1))
			continue;
		int floor = worldColumnFloor(col, from);
		if (floor < best && !worldSolidPixel(col, floor - 1))
		{
			best = floor;
			if (best == from)
				break;
		}
	}
	return body.useLadderTop ? ladderEnemySupportRow(left, right, from, to, best) : best;
}

void enemySnapWalker(float x, float& y, bool& grounded, int direction, const WalkerBody& body)
{
	float bx = x - body.backwardOffset * direction;
	int feet = (int)floorf(y + body.feetOffset);
	int from = feet;
	// Back out of a surface intersecting the marker before searching down.
	while (from > feet - body.height &&
	       worldBoxSolid(bx - body.halfW, (float)(from - 1), bx + body.halfW, (float)from))
		from--;
	int floor = enemyWalkerFloor(bx, body, from, feet + ENEMY_WALKER_SPAWN_DROP);
	if (floor != STAGE_NO_ROW && !enemyWalkerSolid(bx, (float)floor, body))
	{
		y = (float)floor - body.feetOffset;
		grounded = true;
	}
}

bool enemyMoveWalker(float& x, float& y, float& vy, bool& grounded, int direction,
                     float speed, float dt, const WalkerBody& body,
                     bool stopAtLedge, bool rideProps, float gravity, float terminalSpeed)
{
	float feet = y + body.feetOffset;
	float backward = body.backwardOffset * direction;
	if (grounded && rideProps)
	{
		float center = x - backward;
		feet += propsRideDelta(center - body.halfW, center + body.halfW, feet, true);
	}

	bool blocked = false;
	if (speed != 0.0f)
	{
		float nx = x - backward + speed * dt;
		int climb = grounded ? ENEMY_WALKER_STEP : 0;
		blocked = true;
		for (int rise = 0; rise <= climb; ++rise)
		{
			float stepFeet = feet - rise;
			if (enemyWalkerSolid(nx, stepFeet, body))
				continue;
			int floor = grounded ?
			            enemyWalkerFloor(nx, body, (int)floorf(stepFeet), (int)floorf(feet) + ENEMY_WALKER_STEP) :
			            STAGE_NO_ROW;
			if (stopAtLedge && grounded && floor == STAGE_NO_ROW)
				break;
			if (floor != STAGE_NO_ROW && enemyWalkerSolid(nx, (float)floor, body))
				continue;
			x = nx + backward;
			feet = floor == STAGE_NO_ROW ? stepFeet : (float)floor;
			blocked = false;
			break;
		}
	}

	vy = fminf(vy + gravity * dt, terminalSpeed);
	float nextFeet = feet + vy * dt;
	const int snap = grounded ? body.floorSnap : 0;
	grounded = false;
	float bx = x - backward;
	if (vy >= 0.0f)
	{
		int searchFrom = (int)floorf(feet);
		const int searchTo = (int)floorf(nextFeet) + snap;
		int floor = enemyWalkerFloor(bx, body, searchFrom, searchTo);
		if (floor == STAGE_NO_ROW && !rideProps)
			floor = enemyWalkerFloor(bx, body, searchFrom - 2, searchTo);
		if (floor != STAGE_NO_ROW)
		{
			nextFeet = (float)floor;
			vy = 0.0f;
			grounded = true;
		}
	}
	else if (enemyWalkerSolid(bx, nextFeet, body))
	{
		nextFeet = feet;
		vy = 0.0f;
	}
	y = nextFeet - body.feetOffset;
	return blocked;
}

void enemyFinishExplosion(float x, float y, float dropX, float dropY, bool dropAsProp, bool drop)
{
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnExplosion(x, y);
	if (drop)
		pickupsTryDrop(dropX, dropY, dropAsProp);
}
