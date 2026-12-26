#include "player_kick.h"

#include <math.h>

#include "audio.h"
#include "collision_rect.h"
#include "game_state.h"
#include "game_view.h"
#include "player_internal.h"
#include "props.h"
#include "sigma2_gimmicks.h"
#include "space_gimmicks.h"
#include "stage_manager.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace {

// Values from player.gd, player.tscn, enemy_base.gd, boss_base.gd and upgrade_demos.gd.
constexpr float KICK_SPEED = 450.0f;
constexpr float KICK_HALF_W = 13.0f;
constexpr float KICK_HALF_H = 12.0f;
constexpr int COOLDOWN = 120;      // punchKickTimer: 2.0 s
constexpr int RECOVERY = 9;        // kickingInAirTimer: 0.15 s
constexpr int LAND_ANIM_TICKS = 12;
constexpr int DAMAGE = 16;         // GameManager.PUNCH_DAMAGE
constexpr int BOSS_DAMAGE = 7;     // boss_base.gd Player kicking damage
constexpr float DEMO_RUN_DISTANCE = 90.0f;
constexpr float DEMO_JUMP_HEIGHT = 45.0f;

float kickOffsetX(int facing)
{
	return facing > 0 ? 5.0f : -3.0f;
}

bool floorNearFeet(const Player& player)
{
	const float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
	return worldBoxSolid(player.x - halfW, player.y, player.x + halfW, player.y + 3.0f);
}

void spawnKickLandSmoke(const Player& player)
{
	static const int smokeAnim = vfxFindAnim("wallSmoke");
	if (smokeAnim < 0)
		return;
	const float life = vfxAnimLength(smokeAnim);
	const int flip = player.facing < 0 ? 1 : 0;
	// player_sprite.gd _create_kick_land_smoke spawns two puffs at feet +/-8 and -/+10 px.
	const float x1 = player.x + (flip ? -8.0f : 8.0f);
	const float x2 = player.x + (flip ? 10.0f : -10.0f);
	vfxSpawn(smokeAnim, x1, player.y - 4.0f, 0.0f, -15.0f, flip, life);
	vfxSpawn(smokeAnim, x2, player.y - 4.0f, 0.0f, -15.0f, flip, life);
}

void emitKickParticle(const Player& player)
{
	const int age = COOLDOWN - player.punchCooldown;
	if (age < 0 || (age % 3) != 0)
		return;
	static const int anim = vfxFindAnim("punchParticle");
	if (anim < 0)
		return;
	const float x = player.x + player.facing * 8.0f;
	const float y = player.y - 6.0f;
	vfxSpawn(anim, x, y, -player.vx * 0.15f, -30.0f, false, 1.0f / 4.0f, true);
}

void breakFloorsUnderKick(const Player& player, float fromX, float fromY)
{
	const StageId current = stageManagerCurrent();
	if (current != STAGE_SPACE && current != STAGE_SIGMA2)
		return;
	const float xOff = kickOffsetX(player.facing);
	const collision::Rect attack = {
		fminf(fromX, player.x) + xOff - KICK_HALF_W,
		fminf(fromY, player.y) - 13.0f - KICK_HALF_H,
		fmaxf(fromX, player.x) + xOff + KICK_HALF_W,
		fmaxf(fromY, player.y) - 13.0f + KICK_HALF_H + 4.0f,
	};
	if (current == STAGE_SPACE)
		space::gimmicks::breakKickableFloors(attack);
	else
		sigma2::gimmicks::breakKickableFloors(attack);
}

void startKick(Player& player)
{
	player.kickActive = true;
	player.kickSpent = true;
	player.kickRecovery = 0;
	player.kickLandTimer = 0;
	player.punchCooldown = COOLDOWN;
	player.punchContactCount = 0;
	player.dashing = player.dashJump = player.wallSliding = player.jumping = player.pushingOff = 0;
	player.dashOffEdge = player.dashTimer = player.dashAnimTimer = player.dashEndTimer = 0;
	player.wallJumpWait = player.wallJumpTimer = player.landTimer = player.jumpBuffer = 0;
	player.shooting = player.shootTimer = 0;
	player.vx = player.vy = 0.0f;
	weaponsCancelCharge();
	audioPlaySfx(SFX_X_PUNCH);
}

void kickTargets(Player& player, float fromX, float fromY)
{
	const float xOffset = kickOffsetX(player.facing);
	BusterSweep sweep = {};
	sweep.fromX = fromX + xOffset;
	sweep.toX = player.x + xOffset;
	sweep.y = (player.y + fromY) * 0.5f - 13.0f;
	sweep.halfW = KICK_HALF_W;
	sweep.halfH = KICK_HALF_H + fabsf(player.y - fromY) * 0.5f;
	sweep.weapon = WEAPON_BUSTER;
	PlayerShot attack = {};
	attack.weapon = WEAPON_BUSTER;
	attack.damage = DAMAGE;
	uint32_t contacts[MAX_SHOT_HITS];
	while (sweep.skipCount < MAX_SHOT_HITS)
	{
		sweep.target = BUSTER_NO_TARGET;
		weapons::traceWeaponTargets(sweep);
		if (sweep.target == BUSTER_NO_TARGET)
			break;
		const uint32_t id = (uint32_t(sweep.target) << 24) | uint32_t(sweep.index);
		bool continuous = false;
		for (int i = 0; i < player.punchContactCount; ++i)
			continuous |= player.punchContacts[i] == id;
		if (!continuous)
		{
			const bool boss = weapons::hitWeaponTarget(attack, sweep, BOSS_DAMAGE);
			if (!sweep.armored)
				audioPlaySfx(boss ? SFX_BIG_HIT : SFX_PUNCH_KICK);
		}
		contacts[sweep.skipCount] = id;
		sweep.skipTarget[sweep.skipCount] = sweep.target;
		sweep.skipIndex[sweep.skipCount++] = sweep.index;
	}
	player.punchContactCount = sweep.skipCount;
	for (int i = 0; i < player.punchContactCount; ++i)
		player.punchContacts[i] = contacts[i];
}

void finishKickOnFloor(Player& player)
{
	player.kickActive = false;
	player.kickRecovery = 0;
	player.kickLandTimer = LAND_ANIM_TICKS;
	player.vx = 0.0f;
	player.vy = 0.0f;
	spawnKickLandSmoke(player);
	audioPlaySfx(SFX_LAND);
}

} // namespace

bool playerUpdateKick(Player& player, const PlayerInput& input, float dt, int wasOnGround, float previousFeet)
{
	if (!(gameState.upgradesUnlocked & UPGRADE_CHEST2))
		return false;
	if (player.kickRecovery > 0)
	{
		--player.kickRecovery;
		if (!player.onGround)
			player.vy = fminf(player.vy + PLAYER_GRAVITY * dt, PLAYER_MAX_FALL_SPEED);
		moveAndCollide(&player, dt, wasOnGround, previousFeet);
		if (player.onGround)
		{
			finishKickOnFloor(player);
			return false;
		}
		if (player.kickRecovery == 0)
			player.kickActive = false;
		player.state = PLAYER_FALL;
		return true;
	}
	if (!player.kickActive)
	{
		if (player.onGround && !input.secondaryHeld)
			player.kickSpent = false;
		if (player.kickSpent || player.punchCooldown || player.ladder || player.onGround ||
		    player.punchTicks || player.punchRecovery || !input.secondaryHeld || !input.downHeld ||
		    floorNearFeet(player))
			return false;
		startKick(player);
		player.state = PLAYER_FALL;
		return true;
	}

	breakFloorsUnderKick(player, player.x, player.y);
	if (player.onGround || floorNearFeet(player) || !input.secondaryHeld || !input.downHeld)
	{
		if (player.onGround)
		{
			finishKickOnFloor(player);
			return false;
		}
		player.kickRecovery = RECOVERY;
		return true;
	}

	const float fromX = player.x, fromY = player.y;
	player.vy = lerpf(player.vy, KICK_SPEED, 0.2f);
	player.vx = lerpf(player.vx, player.facing * (KICK_SPEED / 2.5f), 0.2f);
	moveAndCollide(&player, dt, wasOnGround, previousFeet);
	breakFloorsUnderKick(player, fromX, fromY);
	kickTargets(player, fromX, fromY);
	emitKickParticle(player);
	player.state = PLAYER_FALL;
	if (player.onGround && !floorNearFeet(player))
		player.onGround = 0;
	if (player.onGround)
	{
		finishKickOnFloor(player);
		return false;
	}
	return true;
}

bool playerKickPodDemo(Player& player, int ticks, const char*& pose)
{
	// upgrade_demos.gd kick_demo: run left 90 px, jump 45 px, dive-kick until landing.
	enum class Phase { Run, Jump, Kick };
	static Phase phase;
	static float originX, originY;
	if (ticks == 0)
	{
		originX = player.x;
		phase = Phase::Run;
		pose = "idle";
		return false;
	}
	vfxUpdate(STEP_TIME);
	PlayerInput input = {};
	switch (phase)
	{
		case Phase::Run:
			if (player.x > originX - DEMO_RUN_DISTANCE && ticks < 90)
				input.left = 1;
			else
			{
				originY = player.y;
				input.jumpPressed = input.jumpHeld = 1;
				phase = Phase::Jump;
			}
			break;
		case Phase::Jump:
			if (player.y > originY - DEMO_JUMP_HEIGHT && player.vy < 0.0f)
				input.jumpHeld = 1;
			else
			{
				input.downHeld = input.secondaryHeld = 1;
				phase = Phase::Kick;
			}
			break;
		case Phase::Kick:
			input.downHeld = input.secondaryHeld = 1;
			break;
	}
	playerUpdate(&player, &input, STEP_TIME, false);
	pose = playerAnimationName(&player);
	return (phase == Phase::Kick && player.kickSpent && !player.kickActive && player.onGround) || ticks >= 180;
}
