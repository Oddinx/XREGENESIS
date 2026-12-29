#include "player_punch.h"

#include "achievements.h"
#include "enemy_system.h"

#include <math.h>

#include "audio.h"
#include "game_state.h"
#include "game_view.h"
#include "player_internal.h"
#include "props.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace {

constexpr float PUNCH_SPEED = 350.0f;
constexpr float PUNCH_DISTANCE = 55.0f;
constexpr float PUNCH_HALF_W = 13.5f, PUNCH_HALF_H = 13.0f;
constexpr int COOLDOWN = 120, RECOVERY = 9, FLIGHT_LIMIT = 42;
constexpr int DAMAGE = 16, BOSS_DAMAGE = 7;
constexpr float DEMO_DISTANCE = 90.0f;
static_assert(sizeof(Player::punchContacts) / sizeof(uint32_t) == MAX_SHOT_HITS, "Punch contact capacity");

bool ceilingBlocked(const Player& player)
{
	const float top = player.y - PLAYER_HITBOX_HEIGHT;
	const float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
	return worldBoxSolid(player.x - halfW, top - 3.0f, player.x + halfW, top);
}

void spawnPunchSpark(float x, float y)
{
	static const int anim = vfxFindAnim("punchSpark");
	static const float duration = vfxAnimLength(anim);
	vfxSpawn(anim, x, y, 0.0f, 0.0f, false, duration, false);
}

void emitPunchParticles(const Player& player)
{
	// The one-shot emitter in player.tscn uses a 3x playback rate and a 3x2 px box.
	static constexpr struct { int tick; float x, y; } births[] = {
		{ 0, -2.0f, 1.0f }, { 2, 2.0f, -1.0f }, { 6, -3.0f, -2.0f },
		{ 10, 3.0f, 2.0f }, { 14, 1.0f, 0.0f },
	};
	const int age = COOLDOWN - player.punchCooldown;
	for (const auto& birth : births)
	{
		if (age != birth.tick)
			continue;
		static const int anim = vfxFindAnim("punchParticle");
		// PlayerSprite's punch offset is -22 and the emitter sits another 20 px up.
		vfxSpawn(anim, player.x + birth.x, player.y - 42.0f + birth.y,
		         0.0f, 0.0f, false, 1.0f / 3.0f, true, 98.0f * 3.0f * 3.0f);
		break;
	}
}

void startPunch(Player& player)
{
	player.punchStartY = player.y;
	player.punchSpent = true;
	player.punchTicks = FLIGHT_LIMIT;
	player.punchCooldown = COOLDOWN;
	player.punchContactCount = 0;
	player.dashing = player.dashJump = player.wallSliding = player.jumping = player.pushingOff = 0;
	player.dashOffEdge = player.dashTimer = player.dashAnimTimer = player.dashEndTimer = 0;
	player.wallJumpWait = player.wallJumpTimer = player.landTimer = player.jumpBuffer = 0;
	player.shooting = player.shootTimer = 0;
	player.vx = player.vy = 0.0f;
	weaponsCancelCharge();
	audioPlaySfx(SFX_X_PUNCH);
	// punch_spark.tscn places the sprite at (+21, -16) from the effect's spawn point (+0, +20).
	spawnPunchSpark(player.x + 21.0f - PLAYER_GODOT_X_OFFSET, player.y + 4.0f);
	emitPunchParticles(player);
}

void punchTargets(Player& player, float fromX, float fromY)
{
	const float xOffset = player.facing > 0 ? -3.0f : 6.0f;
	BusterSweep sweep = {};
	sweep.fromX = fromX + xOffset;
	sweep.toX = player.x + xOffset;
	sweep.y = (player.y + fromY) * 0.5f - 38.0f;
	sweep.halfW = PUNCH_HALF_W;
	sweep.halfH = PUNCH_HALF_H + fabsf(player.y - fromY) * 0.5f;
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
			if (sweep.target == BUSTER_ENEMY)
			{
				const auto& enemy = enemyPool[sweep.index];
				if (enemy.type == ENEMY_METALL)
				{
					// Metall's PlayerPun contact can hit through the helmet in Godot.
					sweep.armored = false;
					if (!enemy.grounded)
						achievementsUnlock(AchievementId::MetallPunch);
				}
			}
			weapons::hitWeaponTarget(attack, sweep, BOSS_DAMAGE);
		}
		contacts[sweep.skipCount] = id;
		sweep.skipTarget[sweep.skipCount] = sweep.target;
		sweep.skipIndex[sweep.skipCount++] = sweep.index;
	}
	player.punchContactCount = sweep.skipCount;
	for (int i = 0; i < player.punchContactCount; ++i)
		player.punchContacts[i] = contacts[i];
}

} // namespace

bool playerUpdatePunch(Player& player, const PlayerInput& input, float dt, int wasOnGround, float previousFeet)
{
	if (!(gameState.upgradesUnlocked & UPGRADE_ARM))
		return false;
	if (player.punchRecovery)
	{
		emitPunchParticles(player);
		--player.punchRecovery;
		return true;
	}
	if (!player.punchTicks)
	{
		if (player.onGround && !input.secondaryHeld)
			player.punchSpent = false;
		if (player.punchSpent || player.punchCooldown || player.ladder || !input.secondaryHeld ||
		    !input.upHeld || ceilingBlocked(player))
			return false;
		startPunch(player);
		player.state = PLAYER_JUMP;
		return true;
	}

	if (player.punchStartY - player.y > PUNCH_DISTANCE || ceilingBlocked(player))
	{
		player.punchTicks = 0;
		player.punchRecovery = RECOVERY;
		player.vx = player.vy = 0.0f;
		emitPunchParticles(player);
		return true;
	}
	const float fromX = player.x, fromY = player.y;
	player.vx = player.facing * PUNCH_SPEED / 3.0f;
	player.vy = -PUNCH_SPEED;
	moveAndCollide(&player, dt, wasOnGround, previousFeet);
	player.state = PLAYER_JUMP;
	punchTargets(player, fromX, fromY);
	if (--player.punchTicks == 0 || player.vy >= 0.0f)
	{
		player.punchTicks = 0;
		player.punchRecovery = RECOVERY;
		player.vx = player.vy = 0.0f;
	}
	emitPunchParticles(player);
	return true;
}

bool playerPunchPodDemo(Player& player, int ticks, const char*& pose)
{
	static float startX;
	if (ticks == 0)
	{
		startX = player.x;
		pose = "idle";
		return false;
	}
	// The normal stage update is suspended during the demonstration.
	vfxUpdate(STEP_TIME);
	PlayerInput input = {};
	if (!player.punchSpent)
	{
		if (player.x > startX - DEMO_DISTANCE && ticks < 90)
			input.left = 1;
		else
			input.upHeld = input.secondaryHeld = 1;
	}
	const bool wasRising = player.punchTicks > 0;
	playerUpdate(&player, &input, STEP_TIME, false);
	if (wasRising && player.punchRecovery)
	{
		// The Godot Air demo recording shows a second flash over the raised glove.
		spawnPunchSpark(player.x + player.facing * 3.0f, player.y - 50.0f);
	}
	pose = playerAnimationName(&player);
	return (player.punchSpent && !player.punchTicks && !player.punchRecovery) || ticks >= 132;
}
