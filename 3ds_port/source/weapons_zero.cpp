#include "weapons_zero.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "audio.h"
#include "camera.h"
#include "collision_rect.h"
#include "desert_gimmicks.h"
#include "enemy_common.h"
#include "ladder.h"
#include "player_zero_sprites.h"
#include "sigma2_gimmicks.h"
#include "space_gimmicks.h"
#include "stage_manager.h"
#include "weapons_internal.h"
#include "zero_fx.h"

namespace weaponsZero {
namespace {

enum Attack { None, Cut1, Cut2, Cut3, Air, Dash, Wall, RiseStart, Rise, DiveStart, Dive, DiveLand, DiveRelease, AirLand };
struct Move { const char* pose; int box, first, last, comboEnd; };
// Frame windows from player_zero.gd. The box indices follow player_zero.tscn.
constexpr Move MOVES[] = {
	{ nullptr, -1, 0, 0, -1 },
	{ "saberSwing", 0, 3, 6, 9 }, { "saberSwing2", 1, 0, 3, 8 }, { "saberSwing3", 2, 3, 7, -1 },
	{ "saberSwingAir", 3, 2, 6, -1 }, { "saberDash", 4, 2, 5, -1 }, { "saberWall", 5, 2, 7, -1 },
	{ "saberUpStart", -1, 0, 0, -1 }, { "saberUp", 6, 0, 7, -1 },
	{ "saberDownStart", -1, 0, 0, -1 }, { "saberDownLoop", 7, 0, 999, -1 },
	{ "saberDownEnd", 7, 0, 2, -1 }, { "saberDownEndEarly", -1, 0, 0, -1 },
	{ "landingSaber", -1, 0, 0, -1 },
};
constexpr int SABER_BUFFER_TICKS = 12;
constexpr int DIVE_REHIT_TICKS = 12;
constexpr int DIVE_GUARD_TICKS = 30;
constexpr int SABER_HITSTOP_TICKS = 5; // Approximate six frames at 10% speed with a fixed simulation step.
constexpr int MIN_DASH_TICKS = 7;
constexpr float RISE_SPEED = 340.0f;
// player_zero.gd overrides the timer values in the scene on ready.
constexpr int CHARGE_START_TICKS = 24; // 0.4 s to level 1
constexpr int CHARGE_FULL_TICKS = CHARGE_START_TICKS + 60; // 1 s to level 2
constexpr int CHARGE_PALETTE_HALF_PERIOD = 21; // 0.035 s in tenths of a 60 Hz tick
constexpr int PALETTE_STEP = 10;
constexpr int SHOT_DELAY_TICKS = 3; // canShootAgainTimer: 0.04 s
constexpr float FULL_TURN = 6.283185307f;

struct Contacts
{
	uint32_t ids[2 * MAX_SHOT_HITS];
	int count;

	bool add(uint32_t id)
	{
		for (int i = 0; i < count; ++i)
			if (ids[i] == id)
				return false;
		if (count == int(sizeof(ids) / sizeof(*ids)))
			return false;
		ids[count++] = id;
		return true;
	}
};

struct Wave
{
	float x, y, life;
	Contacts contacts;
};

struct Combat
{
	Attack attack;
	SpriteAnim anim;
	Contacts contacts;
	Wave wave;
	int buffer, lastDirection, facing, diveTicks, diveGuard, stopTicks;
	BusterTarget comboTarget;
	int comboIndex;
	Attack comboMove;
	int chargeTicks, shotCooldown, chargePalettePhase;
	unsigned hitSequence;
	float fromX, fromY;
	float chargePhase;
	bool queued, swish, riseUsed, rising;
};

Combat s;

bool groundCut() { return s.attack >= Cut1 && s.attack <= Cut3; }
bool diving() { return s.attack == DiveStart || s.attack == Dive || s.attack == DiveLand; }
bool rising() { return s.attack == RiseStart || s.attack == Rise; }
bool facingLocked() { return rising() || diving() || s.attack == DiveRelease; }

void stopCharge()
{
	if (s.chargeTicks >= CHARGE_FULL_TICKS)
		audioSetChargeLoop(false);
	else if (s.chargeTicks >= CHARGE_START_TICKS)
		// The existing restart API clears the matching one-shot at zero gain.
		audioRestartExplosionSfx(SFX_ZERO_CHARGE_START, 0.0f);
	s.chargeTicks = 0;
	s.chargePalettePhase = 0;
}

void endAttack()
{
	s.attack = None;
	s.queued = false;
}

void play(Attack move, const Player& player, bool fresh = true)
{
	s.attack = move;
	s.queued = s.swish = false;
	s.buffer = 0;
	s.facing = player.facing;
	if (fresh)
		s.contacts.count = 0;
	if (move != Cut2 && move != Cut3)
		s.comboTarget = BUSTER_NO_TARGET;
	if (move == Dive)
		s.diveTicks = 0;
	zeroSprites::startSaber(s.anim, MOVES[move].pose);
}

void stopDash(Player& player)
{
	player.dashing = player.dashTimer = player.dashAnimTimer = player.dashEndTimer = 0;
	player.zeroDashBuffer = 0;
}

void startRise(Player& player)
{
	stopDash(player);
	player.wallJumpWait = player.pushingOff = player.wallSliding = 0;
	player.jumping = 0;
	s.riseUsed = true;
	play(player.onGround ? RiseStart : Rise, player);
}

void startDive(Player& player)
{
	if (s.rising && player.vy < 0.0f)
		player.vy = 0.0f;
	s.rising = false;
	player.zeroSaberDashSpent |= player.dashJump != 0;
	player.dashJump = 0;
	player.vx = 0.0f;
	play(DiveStart, player);
}

void landDive(Player& player)
{
	play(DiveLand, player, false);
	const float x = player.x + player.facing * 7.0f;
	const float y = player.y + 1.0f;
	const int anim = zeroFx::animation(zeroFx::Fx::Wave);
	s.wave = { x, y, zeroFx::duration(anim), s.contacts };
	zeroFx::saberLand(player.x, player.y, player.facing);
	vfxSpawn(anim, x, y, 0.0f, 0.0f, 0, s.wave.life, false);
	audioPlaySfx(SFX_ZERO_DIVE_LAND);
	audioPlaySfx(SFX_SABER_LAND);
	cameraShake(3.0f);
}

void advanceAttack(Player& player)
{
	if (s.attack == None || !zeroSprites::advanceSaber(s.anim))
		return;
	switch (s.attack)
	{
		case DiveStart: play(Dive, player, false); break;
		case RiseStart: play(Rise, player, false); break;
		default: endAttack(); break;
	}
}

void continueAttack(Player& player, const PlayerInput& input, bool turn)
{
	const bool interrupt = input.jumpPressed || input.dashPressed || input.shotPressed;
	const bool early = s.anim.frame <= 1;
	if (early && !s.riseUsed && input.upHeld && input.secondaryHeld &&
	    (s.attack == Cut1 || s.attack == Air || s.attack == Dash))
	{
		startRise(player);
		return;
	}
	if (early && s.attack == Air && !player.onGround && input.downHeld && input.secondaryHeld)
	{
		startDive(player);
		return;
	}
	if (s.attack == Rise && !player.onGround &&
	    ((input.secondaryPressed && input.downHeld) || (input.downPressed && input.secondaryHeld)))
	{
		startDive(player);
		return;
	}
	if (s.attack == Rise && !player.onGround && input.secondaryPressed)
	{
		if (s.rising)
			player.vy = 0.0f;
		s.rising = false;
		play(Air, player);
		return;
	}
	if (s.attack == Dash && !player.dashing)
	{
		if (player.onGround && s.anim.frame < MOVES[Dash].first)
			play(Cut1, player);
		else
			endAttack();
		return;
	}
	if (s.attack == Air && player.onGround)
	{
		play(AirLand, player);
		return;
	}
	if ((s.attack == Dash && s.anim.frame >= 6) ||
	    (s.attack == Wall && (!player.wallSliding || input.jumpPressed || input.shotPressed)) ||
	    (groundCut() && (interrupt || turn || !player.onGround)) ||
	    (s.attack == AirLand && (interrupt || turn || !player.onGround)) ||
	    (rising() && (interrupt || (s.attack == Rise && player.onGround && s.anim.frame > 2))) ||
	    ((diving() || s.attack == DiveRelease) && (interrupt || player.wallSliding)) ||
	    (s.attack == DiveRelease && player.onGround))
	{
		if (s.rising && player.vy < 0.0f)
			player.vy = 0.0f;
		s.rising = false;
		endAttack();
		s.buffer = 0;
		return;
	}
	if (s.attack == DiveStart || s.attack == Dive)
	{
		if (player.onGround)
			landDive(player);
		else if (!input.downHeld || !input.secondaryHeld)
			play(DiveRelease, player);
	}
	const Move& move = MOVES[s.attack];
	if (input.secondaryPressed && move.comboEnd >= s.anim.frame)
	{
		s.queued = true;
		s.buffer = 0;
	}
	if (s.queued && s.anim.frame > move.first)
		play(s.attack == Cut1 ? Cut2 : Cut3, player);
}

void beginAttack(Player& player, const PlayerInput& input)
{
	if (!s.buffer || player.ladder)
		return;
	const bool canRise = input.upHeld && !s.riseUsed;
	if ((player.wallJumpWait || player.pushingOff) && !canRise)
		return;
	if (player.wallSliding)
		play(Wall, player);
	else if (canRise)
		startRise(player);
	else if (player.dashing && (!player.onGround || (input.dashHeld && player.dashTimer >= MIN_DASH_TICKS)))
		play(Dash, player);
	else if (player.onGround)
	{
		stopDash(player);
		play(Cut1, player);
	}
	else if (input.downHeld)
		startDive(player);
	else
		play(Air, player);
	if (s.attack != None)
	{
		player.shooting = player.shootTimer = 0;
		stopCharge();
	}
}

void playSwish()
{
	if (s.swish || MOVES[s.attack].box < 0 || s.attack == DiveLand)
		return;
	if (s.anim.frame < std::max(0, MOVES[s.attack].first - 1))
		return;
	audioPlaySfx(s.attack == Cut2 ? SFX_SABER_SWING2 : s.attack == Cut3 ? SFX_SABER_SWING3 : SFX_SABER_SWING1);
	s.swish = true;
}

void breakFloors(const BusterSweep& box)
{
	const collision::Rect rect = {
		std::min(box.fromX, box.toX) - box.halfW, box.y - box.halfH,
		std::max(box.fromX, box.toX) + box.halfW, box.y + box.halfH
	};
	if (stageManagerCurrent() == STAGE_SPACE)
		space::gimmicks::breakKickableFloors(rect);
	else if (stageManagerCurrent() == STAGE_SIGMA2)
		sigma2::gimmicks::breakKickableFloors(rect);
}

void strike(Player& player, BusterSweep sweep, Contacts& contacts, bool down, bool up,
            const float* waveCenter = nullptr)
{
	const bool nextCut = (s.attack == Cut2 && s.comboMove == Cut1) ||
	                     (s.attack == Cut3 && s.comboMove == Cut2);
	const SaberTrace saber = {
		nextCut ? s.comboTarget : BUSTER_NO_TARGET, s.comboIndex,
		gameStateDifficulty() != GameDifficulty::Hard, contacts.ids, contacts.count, waveCenter
	};
	sweep.saber = &saber;
	if (down)
		breakFloors(sweep);
	while (sweep.skipCount < MAX_SHOT_HITS)
	{
		sweep.target = BUSTER_NO_TARGET;
		weapons::traceWeaponTargets(sweep);
		if (sweep.target == BUSTER_NO_TARGET)
			break;
		sweep.skipTarget[sweep.skipCount] = sweep.target;
		sweep.skipIndex[sweep.skipCount++] = sweep.index;
		const uint32_t id = (uint32_t(sweep.target) << 24) | uint32_t(sweep.index);
		if (!contacts.add(id))
			continue;
		const SaberHit result = weaponsHitSaber(sweep, up);
		if (result == SaberHit::Miss)
			continue;
		const unsigned variant = s.hitSequence++;
		if (result == SaberHit::Guarded)
			audioPlaySfx((variant & 1) ? SFX_SABER_GUARD2 : SFX_SABER_GUARD1);
		else
		{
			if (result == SaberHit::Boss && groundCut() && (&contacts == &s.contacts))
			{
				s.comboTarget = sweep.target;
				s.comboIndex = sweep.index;
				s.comboMove = s.attack;
			}
			audioPlaySfx((variant & 1) ? SFX_SABER_HIT2 : SFX_SABER_HIT);
			// Only PlayerZero receives saber_hit_landed. The landing wave is a separate node.
			if (down && !waveCenter)
				s.diveGuard = DIVE_GUARD_TICKS;
		}
		zeroFx::hit(sweep.saberX, sweep.saberY, player.facing < 0, variant);
		cameraShake(0.7f);
		s.stopTicks = SABER_HITSTOP_TICKS;
	}
}

void updateSaberHits(Player& player)
{
	const Move& move = MOVES[s.attack];
	if (move.box >= 0 && s.anim.frame >= move.first && s.anim.frame <= move.last)
	{
		if (s.attack == Dive && ++s.diveTicks >= DIVE_REHIT_TICKS)
		{
			s.diveTicks = 0;
			s.contacts.count = 0;
			return; // The original disables the Area for a tick before rearming.
		}
		const auto& box = zeroFx::saberBox(move.box);
		BusterSweep sweep = {};
		sweep.fromX = s.fromX + box.x * player.facing;
		sweep.toX = player.x + box.x * player.facing;
		sweep.y = (s.fromY + player.y) * 0.5f + box.y;
		sweep.halfW = box.halfW;
		sweep.halfH = box.halfH + std::fabs(player.y - s.fromY) * 0.5f;
		strike(player, sweep, s.attack == DiveLand && s.wave.life > 0 ? s.wave.contacts : s.contacts,
		       diving(), s.attack == Rise);
	}
}

void updateWave(Player& player, float dt)
{
	if (s.wave.life <= 0.0f)
		return;
	s.wave.life -= dt;
	BusterSweep sweep = {};
	sweep.fromX = sweep.toX = s.wave.x;
	// The authored triangular impact spans x +/-46 and y -27..+1.
	sweep.y = s.wave.y - 13.0f;
	sweep.halfW = 46.0f;
	sweep.halfH = 14.0f;
	const float center[] = { s.wave.x, s.wave.y };
	strike(player, sweep, s.wave.contacts, true, false, center);
}

void fire(Player& player, int charge)
{
	// First-frame barrel offsets from shots.gd, measured about Zero's feet.
	float x = 23.0f, y = -23.0f;
	const bool initialWallFrame = player.wallSliding && player.wallSlideTimer < 6;
	if (player.ladder) { x = 14.0f; y = -25.0f; }
	else if (player.wallSliding)
	{
		x = initialWallFrame ? 13.0f : player.wallSlideTimer < 12 ? -17.0f : -25.0f;
		y = initialWallFrame ? -25.0f : -23.0f;
	}
	else if (player.dashing) { x = 35.0f; y = -17.0f; }
	else if (player.state == PLAYER_WALL_JUMP) { x = 8.0f; y = -28.0f; }
	else if (!player.onGround)
	{
		x = player.airAnim == PLAYER_AIR_ANIM_FALL ? 22.0f : player.zeroAirJump ? 35.0f : 26.0f;
		y = player.airAnim == PLAYER_AIR_ANIM_FALL ? -34.0f : player.zeroAirJump ? -31.0f : -38.0f;
	}
	else if (player.dashEndTimer) { x = 26.0f; y = -15.0f; }
	else if (player.landTimer && player.state == PLAYER_IDLE) { x = 25.0f; y = -30.0f; }
	else if (player.state == PLAYER_RUN) { x = 22.0f; y = -24.0f; }
	const int direction = player.wallSliding && !initialWallFrame ? -player.facing : player.facing;
	// shots.gd supplies the root offset. The charged shot scene then adjusts
	// its X by +7 (level 1) or +11/-7 (level 2), and draws its cel 20 px up.
	const float spawnX = !charge ? 3.0f : charge == 2 ? 9.0f * direction
	                                               : (direction > 0 ? 5.0f : -2.0f);
	if (weaponsShootZeroBuster(player, charge, player.x + x * player.facing + spawnX,
	                           player.y + y - (charge ? 1.0f : 0.0f), direction))
		s.shotCooldown = SHOT_DELAY_TICKS;
}

void tickBusterCharge(bool shotHeld, bool sceneLocked)
{
	// SceneLocked advances a timer that was started during gameplay.
	if (sceneLocked && s.chargeTicks == 0)
		return;
	const int previous = s.chargeTicks;
	if (s.chargeTicks < CHARGE_FULL_TICKS)
		++s.chargeTicks;
	if (s.chargeTicks == CHARGE_START_TICKS)
	{
		// player_zero.gd checks the held button when the first timer expires.
		if (!shotHeld)
		{
			s.chargeTicks = 0;
			return;
		}
		audioPlaySfx(SFX_ZERO_CHARGE_START);
	}
	if (s.chargeTicks == CHARGE_FULL_TICKS)
	{
		if (previous != CHARGE_FULL_TICKS)
			audioRestartExplosionSfx(SFX_ZERO_CHARGE_START, 0.0f);
		// The existing loop API also resumes a held charge after audioSetPaused.
		audioSetChargeLoop(true);
	}
	if (chargeLevel())
	{
		s.chargePalettePhase = (s.chargePalettePhase + PALETTE_STEP) % (2 * CHARGE_PALETTE_HALF_PERIOD);
		s.chargePhase += 1.0f;
		if (s.chargePhase >= FULL_TURN)
			s.chargePhase -= FULL_TURN;
	}
}

void updateBuster(Player& player, const PlayerInput& input)
{
	if (s.shotCooldown > 0)
		--s.shotCooldown;
	if (s.attack != None || player.hurtTimer || (player.ladder &&
	    (player.ladderPose == LADDER_TOP_UP || player.ladderPose == LADDER_TOP_DOWN)))
	{
		stopCharge();
		return;
	}
	if (!input.shotHeld)
	{
		const int level = chargeLevel();
		stopCharge();
		if (level)
			fire(player, level);
	}
	else if (input.shotPressed && !s.shotCooldown)
		fire(player, 0);
	else if (!s.shotCooldown)
		tickBusterCharge(true, false);
}

} // namespace

void reset()
{
	stopCharge();
	s = {};
}

void cancelSaber()
{
	endAttack();
	s.rising = false;
	s.buffer = s.diveGuard = s.stopTicks = 0;
}

void cancelCharge()
{
	stopCharge();
}

void cancel()
{
	cancelSaber();
	stopCharge();
}

void prepare(Player& player, PlayerInput& movement, int direction)
{
	s.fromX = player.x;
	s.fromY = player.y;
	if (player.onGround || player.wallSliding)
	{
		player.zeroSaberDashSpent = false;
		if (!rising())
			s.riseUsed = false;
	}
	if (s.diveGuard > 0)
		--s.diveGuard;
	if (movement.secondaryPressed)
		s.buffer = SABER_BUFFER_TICKS;
	else if (s.buffer > 0)
		--s.buffer;

	const bool turn = direction && direction != s.lastDirection;
	s.lastDirection = direction;
	if (facingLocked())
		player.facing = s.facing;
	advanceAttack(player);
	if (s.attack != None)
		continueAttack(player, movement, turn);
	else
		beginAttack(player, movement);
	if (s.attack == None)
		return;

	playSwish();
	if (groundCut() || s.attack == RiseStart || s.attack == DiveLand || s.attack == AirLand)
		movement.left = movement.right = 0;
	movement.upHeld = movement.downHeld = movement.upPressed = movement.downPressed = 0;
	movement.dashPressed = movement.jumpPressed = 0;
	if (s.attack != Dash)
		player.zeroDashBuffer = 0;
	player.jumpBuffer = 0;
}

void applySaberMotion(Player& player)
{
	if (s.attack == Rise && s.anim.frame <= 2)
	{
		player.vy = -RISE_SPEED;
		player.onGround = 0;
		s.rising = true;
	}
	else if (s.rising)
	{
		player.vy = 0.0f;
		s.rising = false;
	}
	if (s.attack == Rise || s.attack == Dive)
	{
		// Remove authored breakables before the body collides with them.
		const auto& box = zeroFx::saberBox(MOVES[s.attack].box);
		BusterSweep sweep = {};
		sweep.fromX = sweep.toX = player.x + box.x * player.facing;
		sweep.y = player.y + box.y;
		sweep.halfW = box.halfW;
		sweep.halfH = box.halfH;
		if (s.attack == Dive)
			breakFloors(sweep);
		else if (stageManagerCurrent() == STAGE_DESERT)
		{
			desert::gimmicks::trace(sweep);
			if (sweep.armored)
				weaponsHitSaber(sweep, true);
		}
	}
}

void afterMove(Player& player)
{
	if (s.rising && player.vy >= 0.0f)
	{
		s.rising = false;
		endAttack();
	}
	if (!player.onGround)
		return;
	if (s.attack == DiveStart || s.attack == Dive)
	{
		s.fromX = player.x;
		s.fromY = player.y;
		landDive(player);
	}
	else if (s.attack == Air)
		play(AirLand, player);
	else if (s.attack == DiveRelease)
		endAttack();
}

void advanceSceneCharge(const Player& player, bool shotHeld)
{
	cancelSaber();
	if (s.shotCooldown > 0)
		--s.shotCooldown;
	if (player.hp <= 0 || player.hurtTimer > 0 || player.state == PLAYER_HURT)
		stopCharge();
	else
		tickBusterCharge(shotHeld, true);
}

void update(Player& player, const PlayerInput& input, float dt, WeaponControls controls)
{
	if (controls == WeaponControls::Disabled)
		cancel();
	else if (controls == WeaponControls::SceneLocked)
		advanceSceneCharge(player, input.shotHeld);
	else
	{
		updateSaberHits(player);
		updateBuster(player, input);
	}
	updateWave(player, dt);
	weaponsAdvanceShots(&player, dt);
}

const char* saberPose() { return MOVES[s.attack].pose; }

int saberFrame(const char* pose)
{
	return s.attack != None && std::strcmp(MOVES[s.attack].pose, pose) == 0 ? s.anim.frame : -1;
}

bool hitstop(const PlayerInput& input)
{
	if (s.stopTicks <= 0)
		return false;
	if (input.secondaryPressed)
	{
		if (MOVES[s.attack].comboEnd >= s.anim.frame)
			s.queued = true;
		else
			s.buffer = SABER_BUFFER_TICKS;
	}
	--s.stopTicks;
	return true;
}

bool diveProtected() { return s.diveGuard > 0; }
bool suppressesNormalLandingSound() { return diving() || s.attack == DiveRelease; }

int chargeLevel()
{
	return s.chargeTicks >= CHARGE_FULL_TICKS ? 2 : s.chargeTicks >= CHARGE_START_TICKS ? 1 : 0;
}

bool chargePaletteActive() { return s.chargePalettePhase >= CHARGE_PALETTE_HALF_PERIOD; }

float chargePulse()
{
	return (std::sin(s.chargePhase) + 1.0f) * 0.5f;
}

} // namespace weaponsZero
