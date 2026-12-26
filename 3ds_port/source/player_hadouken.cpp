#include "player_hadouken.h"

#include <math.h>
#include <stdint.h>

#include "game_state.h"
#include "game_view.h"
#include "player_internal.h"
#include "vfx.h"
#include "weapons.h"

namespace {

// Timings from input.gd, player.gd, player.tscn, player_sprite.gd and upgrade_demos.gd.
constexpr int COMBO_WINDOW_TICKS = 24;   // 400 ms between inputs
constexpr int BUFFER_TICKS = 9;          // HADOUKEN_BUFFER_TIME = 0.15 s
constexpr int COOLDOWN_TICKS = 120;      // punchKickTimer / hadoukenRedunTimer = 2.0 s
constexpr int SPAWN_DELAY_TICKS = 10;    // frames 0..1 (80 ms + 80 ms) before frame 2 spawns the shot
constexpr int HADOUKEN_TOTAL_TICKS = 70; // frames 0..2 (80 + 80 + 1000 ms) until frame 3 ends pose
constexpr float DEMO_RUN_DISTANCE = 75.0f; // upgrade_demos.gd: run_away_from_pod_distance - 15 (90 - 15)
constexpr int MAX_INPUTS = 8;

enum class Token : uint8_t { None, Down, DownRight, Right, DownLeft, Left, Shoot };

Token s_tokens[MAX_INPUTS];
int s_tokenCount;
Token s_lastDir = Token::None;
bool s_prevShotHeld;
uint32_t s_tick;
uint32_t s_lastInputTick;

Token currentDirection(const PlayerInput& input)
{
	if (input.downHeld && input.right)
		return Token::DownRight;
	if (input.downHeld && input.left)
		return Token::DownLeft;
	if (input.downHeld)
		return Token::Down;
	if (input.right)
		return Token::Right;
	if (input.left)
		return Token::Left;
	return Token::None;
}

bool matchCombo(const Token (&combo)[4])
{
	int idx = s_tokenCount - 1;
	for (int c = 3; c >= 0; --c)
	{
		if (idx < 0 || s_tokens[idx] != combo[c])
			return false;
		--idx;
		if (idx >= 0 && s_tokens[idx] == combo[c])
			--idx;
	}
	return true;
}

void pushToken(Token token, Player& player)
{
	if (s_tick - s_lastInputTick > COMBO_WINDOW_TICKS)
		s_tokenCount = 0;
	s_lastInputTick = s_tick;

	if (s_tokenCount < MAX_INPUTS)
		s_tokens[s_tokenCount++] = token;
	else
	{
		for (int i = 1; i < MAX_INPUTS; ++i)
			s_tokens[i - 1] = s_tokens[i];
		s_tokens[MAX_INPUTS - 1] = token;
	}

	constexpr Token COMBO_RIGHT[4] = { Token::Down, Token::DownRight, Token::Right, Token::Shoot };
	constexpr Token COMBO_LEFT[4] = { Token::Down, Token::DownLeft, Token::Left, Token::Shoot };
	if (matchCombo(COMBO_RIGHT))
	{
		player.hadoukenBuffer = BUFFER_TICKS;
		player.hadoukenDir = 1;
		s_tokenCount = 0;
	}
	else if (matchCombo(COMBO_LEFT))
	{
		player.hadoukenBuffer = BUFFER_TICKS;
		player.hadoukenDir = -1;
		s_tokenCount = 0;
	}
}

void pollHadoukenInput(Player& player, const PlayerInput& input)
{
	++s_tick;
	const Token dir = currentDirection(input);
	if (dir != s_lastDir && dir != Token::None)
		pushToken(dir, player);
	s_lastDir = dir;

	const bool shotHeld = input.shotHeld != 0;
	const bool shotReleased = s_prevShotHeld && !shotHeld;
	s_prevShotHeld = shotHeld;

	if (input.shotPressed || shotReleased)
	{
		if (dir != Token::None && s_tokenCount > 0 && s_tokens[s_tokenCount - 1] != dir)
			pushToken(dir, player);
		pushToken(Token::Shoot, player);
	}
}

void startHadouken(Player& player, int dir)
{
	player.hadoukenBuffer = 0;
	player.hadoukenTicks = HADOUKEN_TOTAL_TICKS;
	player.hadoukenShotPending = true;
	player.punchCooldown = COOLDOWN_TICKS;
	if (dir != 0)
		player.facing = dir;
	player.dashing = player.dashJump = player.wallSliding = player.jumping = player.pushingOff = 0;
	player.dashOffEdge = player.dashTimer = player.dashAnimTimer = player.dashEndTimer = 0;
	player.wallJumpWait = player.wallJumpTimer = player.landTimer = player.jumpBuffer = 0;
	player.shooting = player.shootTimer = 0;
	player.vx = 0.0f;
	weaponsCancelCharge();
}

} // namespace

void playerHadoukenReset()
{
	s_tokenCount = 0;
	s_lastDir = Token::None;
	s_prevShotHeld = false;
	s_tick = 0;
	s_lastInputTick = 0;
}

bool playerUpdateHadouken(Player& player, const PlayerInput& input, float dt, int wasOnGround, float previousFeet)
{
	if (!(gameState.upgradesUnlocked & UPGRADE_HADOUKEN))
		return false;

	pollHadoukenInput(player, input);
	if (player.hadoukenBuffer > 0)
		--player.hadoukenBuffer;

	if (player.hadoukenTicks == 0)
	{
		const bool canCast = player.hadoukenBuffer > 0 &&
		                     gameState.currentWeapon == WEAPON_BUSTER &&
		                     player.onGround && !player.dashing && !player.jumping &&
		                     !player.punchTicks && !player.punchRecovery &&
		                     !player.kickActive && !player.kickRecovery && !player.ladder &&
		                     player.punchCooldown == 0 && player.hp >= player.maxHp;
		if (!canCast)
			return false;
		startHadouken(player, player.hadoukenDir);
	}

	player.vx = 0.0f;
	if (!player.onGround)
		player.vy = fminf(player.vy + PLAYER_GRAVITY * dt, PLAYER_MAX_FALL_SPEED);
	else
		player.vy = 0.0f;
	moveAndCollide(&player, dt, wasOnGround, previousFeet);
	player.state = PLAYER_IDLE;

	const int elapsed = HADOUKEN_TOTAL_TICKS - player.hadoukenTicks;
	if (player.hadoukenShotPending && elapsed >= SPAWN_DELAY_TICKS)
	{
		player.hadoukenShotPending = false;
		weaponsShootHadouken(&player);
	}
	--player.hadoukenTicks;
	return true;
}

bool playerHadoukenPodDemo(Player& player, int ticks, const char*& pose)
{
	enum class Phase { Run, Cast };
	static Phase phase;
	static float startX;
	static WeaponId previousWeapon;

	if (ticks == 0)
	{
		previousWeapon = gameState.currentWeapon;
		gameStateSetWeapon(WEAPON_BUSTER);
		startX = player.x;
		phase = Phase::Run;
		pose = "idle";
		return false;
	}

	vfxUpdate(STEP_TIME);
	weaponsAdvanceShots(&player, STEP_TIME);
	PlayerInput input = {};
	if (phase == Phase::Run)
	{
		if (player.x < startX + DEMO_RUN_DISTANCE && ticks < 90)
		{
			input.right = 1;
			playerUpdate(&player, &input, STEP_TIME, false);
		}
		else
		{
			startHadouken(player, 1);
			phase = Phase::Cast;
		}
	}
	else
	{
		playerUpdate(&player, &input, STEP_TIME, false);
	}

	pose = playerAnimationName(&player);
	if ((phase == Phase::Cast && player.hadoukenTicks == 0) || ticks >= 180)
	{
		gameStateSetWeapon(previousWeapon);
		return true;
	}
	return false;
}
