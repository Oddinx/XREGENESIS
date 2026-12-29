#include "ladder.h"

#include <math.h>

#include "game_state.h"
#include "player_internal.h"
#include "props.h"

namespace {

constexpr float CLIMB_SPEED = 110.0f;
constexpr float START_LIFT = 4.0f;
constexpr float DISMOUNT_REACH = 33.0f; // player_sprite.gd's feet position on entering the climb.
constexpr int START_TICKS = 6; // startClimbLadder reaches its second frame in 100 ms.
constexpr int TOP_TICKS = 17; // The first two frames of the top transitions total 280 ms.
constexpr int ZERO_START_TICKS = 3; // Zero's first cel lasts 55 ms.
constexpr int ZERO_TOP_TICKS = 12; // Zero's first two cels total 200 ms.
const Ladder* s_ladders;
size_t s_count;
bool s_grabWhileHeld;

float topFeet(const Ladder& ladder)
{
	return floorf(ladder.top.top);
}

bool canCenter(const Player& player, float x, float y)
{
	Player centered = player;
	centered.x = x;
	centered.y = y;
	centered.zeroLowProfile = false;
	const auto rect = collision::playerRect(centered);
	return !worldBoxSolid(rect.left, rect.top, rect.right, rect.bottom);
}

bool grab(Player& player, const PlayerInput& input)
{
	const bool zero = gameStateIsZeroActive();
	const bool up = input.upPressed || ((s_grabWhileHeld || zero) && input.upHeld);
	const bool down = input.downPressed || (zero && input.downHeld);
	if (!up && !down)
		return false;
	const auto body = collision::playerRect(player);
	for (size_t i = 0; i < s_count; ++i)
	{
		const Ladder& ladder = s_ladders[i];
		const float top = topFeet(ladder);
		const bool above = body.left < ladder.above.right && body.right > ladder.above.left &&
		                   fabsf(player.y - top) <= PLAYER_STEP_DOWN;
		const bool descend = down && !input.upHeld && player.onGround && above;
		const bool ascend = up && !above && collision::overlap(body, ladder.climb);
		if ((!descend && !ascend) || !canCenter(player, ladder.x, player.y))
			continue;

		player.ladder = i + 1;
		player.ladderPose = descend ? LADDER_TOP_DOWN : LADDER_START;
		player.ladderTicks = descend ? (zero ? ZERO_TOP_TICKS : TOP_TICKS)
		                            : (zero ? ZERO_START_TICKS : START_TICKS);
		player.zeroLowProfile = false;
		player.ladderFromY = player.y;
		player.x = ladder.x;
		if (ascend && canCenter(player, ladder.x, player.y - START_LIFT))
			player.y -= START_LIFT;
		player.vx = player.vy = 0.0f;
		player.onGround = player.onLeftWall = player.onRightWall = 0;
		player.jumping = player.falling = player.fromWall = player.dashJump = 0;
		player.dashing = player.wallSliding = player.pushingOff = player.wallJumpWait = 0;
		player.dashTimer = player.dashAnimTimer = player.dashEndTimer = player.landTimer = 0;
		player.dashOffEdge = player.wallCoyote = player.jumpBuffer = 0;
		return true;
	}
	return false;
}

void traverseTop(Player& player, const Ladder& ladder)
{
	const bool up = player.ladderPose == LADDER_TOP_UP;
	const float top = topFeet(ladder);
	const float destination = up ? top : top + DISMOUNT_REACH;
	const int duration = gameStateIsZeroActive() ? ZERO_TOP_TICKS : TOP_TICKS;
	const float fraction = 1.0f - (float)--player.ladderTicks / duration;
	player.y = lerpf(player.ladderFromY, destination, fraction);
	if (player.ladderTicks > 0)
		return;
	player.ladderPose = LADDER_CLIMB;
	if (up)
	{
		player.ladder = 0;
		player.onGround = 1;
	}
}

} // namespace

void ladderBind(const Ladder* ladders, size_t count, bool grabWhileHeld)
{
	s_ladders = ladders;
	s_count = count;
	s_grabWhileHeld = grabWhileHeld;
}

bool ladderUpdate(Player& player, const PlayerInput& input, float dt)
{
	if (!player.ladder && !grab(player, input))
		return false;
	const Ladder& ladder = s_ladders[player.ladder - 1];
	player.state = PLAYER_LADDER;
	player.vx = player.vy = 0.0f;
	if (player.ladderPose == LADDER_TOP_UP || player.ladderPose == LADDER_TOP_DOWN)
	{
		traverseTop(player, ladder);
		return true;
	}
	const bool zero = gameStateIsZeroActive();
	if (input.jumpPressed && (!(s_grabWhileHeld || zero) || !input.upHeld))
	{
		// The jump button releases the grip in Godot, letting X fall.
		player.ladder = player.jumpBuffer = 0;
		player.jumpPossible = 0;
		return false;
	}
	if (player.ladderPose == LADDER_START && --player.ladderTicks <= 0)
		player.ladderPose = LADDER_CLIMB;
	if (player.shooting)
		return true;

	const float speed = input.upHeld ? -CLIMB_SPEED : input.downHeld ? CLIMB_SPEED : 0.0f;
	if (speed < 0.0f && player.y <= topFeet(ladder) + DISMOUNT_REACH &&
	    canCenter(player, ladder.x, topFeet(ladder)))
	{
		player.ladderPose = LADDER_TOP_UP;
		player.ladderFromY = player.y;
		player.ladderTicks = zero ? ZERO_TOP_TICKS : TOP_TICKS;
		return true;
	}
	if (speed != 0.0f)
	{
		player.vy = speed;
		moveAndCollide(&player, dt, 0, player.y);
		player.onLeftWall = player.onRightWall = player.wallCoyote = 0;
		if (player.onGround || player.y - PLAYER_HITBOX_HEIGHT >= ladder.climb.bottom)
			player.ladder = 0;
	}
	return true;
}

int ladderSupportRow(const Player& player, int best)
{
	if (player.ladder)
		return best;
	const auto body = collision::playerRect(player);
	for (size_t i = 0; i < s_count; ++i)
	{
		const Ladder& ladder = s_ladders[i];
		const int top = (int)topFeet(ladder);
		if (player.y <= top && top < best && body.left < ladder.top.right && body.right > ladder.top.left)
			best = top;
	}
	return best;
}

int ladderEnemySupportRow(float left, float right, int from, int to, int best)
{
	for (size_t i = 0; i < s_count; ++i)
	{
		const auto& top = s_ladders[i].enemyTop;
		const int row = (int)floorf(top.top);
		if (left < top.right && right > top.left && row >= from && row <= to && row < best)
			best = row;
	}
	return best;
}
