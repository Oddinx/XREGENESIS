#include "character_swap.h"

#include "audio.h"
#include "game_state.h"
#include "player.h"
#include "player_zero_sprites.h"
#include "stage_respawn.h"
#include "weapons.h"
#include "weapons_zero.h"

namespace characterSwap {
namespace {

enum class Phase { Idle, Out, Beam, In };
constexpr float IDLE_STEP = 0.5f / 60.0f; // Godot's displacement-based swap_check_velocity.
constexpr int BEAM_OUT_FRAME = 6;
constexpr int X_TELEPORT_LAST_FRAME = 6;
constexpr int OUT_BEAM_TICKS = 90;

struct Swap
{
	Phase phase;
	int inactiveHp, maxHp;
	int beamTicks, outAge;
	float vx, vy, lastStepSquared, outX, outY;
	bool outWasZero;
};

Swap s;

void handOff(Player& player)
{
	s.outAge = 0;
	s.outWasZero = gameStateIsZeroActive();
	s.outX = player.x + 22.0f - PLAYER_GODOT_X_OFFSET;
	s.outY = player.y - 26.0f + 7.0f;

	const int outgoingHp = player.hp;
	weaponsZero::reset();
	gameStateSelectCharacter(!s.outWasZero);
	playerResetForSwap(player, s.inactiveHp);
	s.inactiveHp = outgoingHp;
	s.phase = Phase::Beam;
	s.beamTicks = 0;
	audioPlaySfx(SFX_TELEPORT_OUT);
}

} // namespace

void reset(int maxHp)
{
	s = {};
	s.inactiveHp = s.maxHp = maxHp;
	s.outAge = OUT_BEAM_TICKS;
}

void cancel()
{
	s.phase = Phase::Idle;
	s.outAge = OUT_BEAM_TICKS;
}

bool active() { return s.phase != Phase::Idle; }

void recordMotion(float dx, float dy)
{
	s.lastStepSquared = dx * dx + dy * dy;
}

bool update(Player& player, int spriteFrame, bool requested, bool locked)
{
	if (s.outAge < OUT_BEAM_TICKS)
		++s.outAge;
	if (player.maxHp != s.maxHp)
		s.inactiveHp = s.maxHp = player.maxHp; // Heart Tanks refill both characters.
	// Turning off the test while playing as Zero still allows the return to X.
	const bool swapAllowed = gameStateZeroAvailable() || gameStateIsZeroActive();
	if (locked || player.hp <= 0 || player.hurtTimer || (s.phase == Phase::Out && !swapAllowed))
	{
		if (active())
			cancel();
		return false;
	}

	switch (s.phase)
	{
		case Phase::Idle:
			if (!requested || !swapAllowed || s.lastStepSquared >= IDLE_STEP * IDLE_STEP ||
			    !playerCanSwapCharacter(player))
				return false;
			s.vx = player.vx;
			s.vy = player.vy;
			weaponsZero::cancel();
			weaponsResetForSwap();
			playerResetForSwap(player, player.hp);
			s.phase = Phase::Out;
			break;
		case Phase::Out:
			if (spriteFrame >= BEAM_OUT_FRAME)
				handOff(player);
			break;
		case Phase::Beam:
			if (++s.beamTicks >= stageRespawn::BEAM_TRAVEL_TICKS)
				s.phase = Phase::In;
			break;
		case Phase::In:
			if (spriteFrame >= (gameStateIsZeroActive() ? zeroSprites::teleportInLastFrame() : X_TELEPORT_LAST_FRAME))
			{
				player.vx = s.vx;
				player.vy = s.vy;
				s.phase = Phase::Idle;
				return false;
			}
			break;
	}
	return true;
}

const char* animation()
{
	if (s.phase == Phase::Out)
		return "teleportOut";
	if (s.phase == Phase::In)
		return "teleportIn";
	return nullptr;
}

bool playerHidden() { return s.phase == Phase::Beam; }

void drawBeams(const Player& player)
{
	if (s.outAge < OUT_BEAM_TICKS)
		stageRespawn::drawTeleportBeam(s.outX, s.outY - stageRespawn::BEAM_STEP * s.outAge, s.outWasZero);
	if (playerHidden())
		stageRespawn::drawTeleportBeam(player.x + 20.0f - PLAYER_GODOT_X_OFFSET,
		                             player.y - 293.0f + stageRespawn::BEAM_STEP * s.beamTicks,
		                             gameStateIsZeroActive());
}

} // namespace characterSwap
