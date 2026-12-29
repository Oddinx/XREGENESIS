#include <math.h>

#include "audio.h"
#include "props.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace weapons {
namespace {

// Normal values from GameManager and the two Swamp shot scenes.
constexpr int STANDARD_DAMAGE = 6;
constexpr int SHIELD_DAMAGE = 8;
constexpr float STRAIGHT_SPEED = 430.0f;
constexpr float DIAGONAL_X_SPEED = 280.0f;
constexpr float DIAGONAL_Y_SPEED = 400.0f;
constexpr float BOUNCE_RADIUS = 7.0f;
constexpr float STANDARD_HIT_RADIUS = 5.09902f;
constexpr float SHIELD_HIT_RADIUS = 27.0185f;
constexpr float STANDARD_LIFE = 3.0f;
constexpr float SHIELD_LIFE = 25.0f;
constexpr float STANDARD_START = (0.8f + 0.4f) / 64.0f;
constexpr float SHIELD_START = 0.1f;
constexpr float STANDARD_HIT_TIME = 5.0f / 15.0f;
constexpr float SHIELD_HIT_TIME = 6.0f / 14.0f;
constexpr float SHIELD_AMMO_INTERVAL = 1.5f;
constexpr float MAX_DISTANCE = 450.0f;
constexpr float BOUNCE_STEP = 2.0f;
constexpr float BOULDER_SPIN = 25.0f;
constexpr float SHIELD_SPIN = 6.0f;
constexpr int AMMO_COST = 1;

struct ShotAnims { int start, active, hit; };
ShotAnims s_standard, s_shield;
int s_shieldDust;
ShieldContacts s_shieldContacts;

PlayerShot* spawn(ShotKind kind, float x, float y, int direction, const ShotAnims& anims)
{
	PlayerShot* shot = allocateShot();
	if (!shot)
		return nullptr;
	shot->weapon = WEAPON_SWAMP;
	shot->kind = kind;
	shot->x = x;
	shot->y = y;
	shot->flip = direction < 0;
	shot->anim = shot->startAnim = anims.start;
	shot->flyAnim = anims.active;
	shot->hitAnim = anims.hit;
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
	return shot;
}

PlayerShot* spawnBoulder(float x, float y, int direction, int aim)
{
	PlayerShot* shot = spawn(SHOT_SWAMP, x, y, direction, s_standard);
	if (!shot)
		return nullptr;
	shot->damage = STANDARD_DAMAGE;
	shot->counted = true;
	shot->life = STANDARD_LIFE;
	shot->delay = STANDARD_START;
	shot->vx = direction * (aim == 0 ? STRAIGHT_SPEED : DIAGONAL_X_SPEED);
	shot->vy = aim * DIAGONAL_Y_SPEED;
	shot->hitW = shot->hitH = STANDARD_HIT_RADIUS * 2.0f;
	shot->targetVx = BOULDER_SPIN; // Reversed when the rigid body contacts the map.
	return shot;
}

bool boulderBlocked(float x, float y)
{
	if (!s_targetsEnabled)
		return s_demoSolid && s_demoSolid(x, y, BOUNCE_RADIUS);
	return worldBoxSolid(x - BOUNCE_RADIUS, y - BOUNCE_RADIUS, x + BOUNCE_RADIUS, y + BOUNCE_RADIUS);
}

bool hitBoulderTarget(PlayerShot& shot, float fromX, float toX)
{
	if (s_targetsEnabled)
		return hitTargets(shot, fromX, toX);
	if (!s_demoTarget || !s_demoTarget(toX, shot.y, STANDARD_HIT_RADIUS))
		return false;
	stopShot(&shot, toX, STANDARD_HIT_TIME);
	audioPlaySfx(SFX_SWAMP_SMASH);
	return true;
}

void moveBoulder(PlayerShot& shot, float dt)
{
	const int steps = (int)ceilf(fmaxf(fabsf(shot.vx), fabsf(shot.vy)) * dt / BOUNCE_STEP);
	const float stepTime = dt / (steps > 0 ? steps : 1);
	bool bounced = false;
	for (int i = 0; i < steps; ++i)
	{
		const float x = shot.x + shot.vx * stepTime;
		const float y = shot.y + shot.vy * stepTime;
		const bool blockedX = shot.vx != 0.0f && boulderBlocked(x, shot.y);
		const bool blockedY = shot.vy != 0.0f && boulderBlocked(blockedX ? shot.x : x, y);
		// Test the boulder's damage area along the traveled segment, including contact
		// with a destructible surface on the last step before the bounce.
		const float fromY = shot.y;
		shot.y = y;
		if (hitBoulderTarget(shot, shot.x, x))
			return;
		if (blockedY)
			shot.y = fromY;
		if (!blockedX)
			shot.x = x;
		else
			shot.vx = -shot.vx;
		if (blockedY)
			shot.vy = -shot.vy;
		bounced |= blockedX || blockedY;
	}
	if (bounced)
	{
		shot.targetVx = -shot.targetVx;
		audioPlaySfx(SFX_ENEMY_SOUND3);
		vfxSpawnParticle(shot.x, shot.y, -shot.vx * 0.1f, -45.0f, 120.0f, 0.2f,
		                 0xFF63FFEF, 0x0063FFEF);
	}
	shot.angle += shot.targetVx * dt;
}

void endShield(PlayerShot& shot)
{
	stopShot(&shot, shot.x, SHIELD_HIT_TIME);
	shot.angle = 0.0f;
	audioPlaySfx(SFX_SWAMP_SHIELD_END);
}

void updateShield(PlayerShot& shot, const Player& player, float dt)
{
	shot.x = player.x - PLAYER_GODOT_X_OFFSET + 20.0f;
	shot.y = player.y - 17.0f;
	shot.angle += SHIELD_SPIN * dt;
	shot.landTimer += dt;
	const float ammoInterval = gameStateDifficulty() == GameDifficulty::Easy ? 2.5f : SHIELD_AMMO_INTERVAL;
	if (shot.landTimer >= ammoInterval)
	{
		shot.landTimer -= ammoInterval;
		gameStateSpendWeaponAmmo(WEAPON_SWAMP, AMMO_COST);
	}
	if (!gameStateWeaponAvailable(WEAPON_SWAMP) || gameStateWeaponAmmo(WEAPON_SWAMP) <= 0 || player.hp <= 0)
		endShield(shot);
	else
		hitSwampShieldTargets(shot, s_shieldContacts);
}

} // namespace

void swampWeaponReset()
{
	s_standard = { vfxFindAnim("swampStart"), vfxFindAnim("swamp"), vfxFindAnim("swampHit") };
	s_shield = { vfxFindAnim("swampShieldStart"), vfxFindAnim("swampShield"), vfxFindAnim("swampShieldHit") };
	s_shieldDust = vfxFindAnim("swampShieldDust");
	s_shieldContacts = {};
}

static bool swampShootStandard(Player* p, const PlayerInput* input)
{
	if (s_specialCooldown > 0 || weaponsShotCount() >= weaponsShotLimit() ||
	    gameStateWeaponAmmo(WEAPON_SWAMP) <= 0)
		return false;
	float x, y;
	int direction;
	shotOrigin(*p, x, y, direction);
	const int aim = input && input->upHeld ? -1 : input && input->downHeld ? 1 : 0;
	PlayerShot* shot = spawnBoulder(x + (p->facing < 0 ? -1.0f : 5.0f), y, direction, aim);
	if (!shot)
		return false;
	s_specialCooldown = specialCooldownFrames();
	gameStateSpendWeaponAmmo(WEAPON_SWAMP, AMMO_COST);
	armShot(p, shot);
	return true;
}

static bool swampShootCharged(Player* p)
{
	if (gameStateWeaponAmmo(WEAPON_SWAMP) <= 0)
		return false;
	float x, y;
	int direction;
	shotOrigin(*p, x, y, direction);
	const float startupX = (direction < 0 ? -14.0f : 20.0f) + (p->facing < 0 ? 11.0f : -11.0f) - 2.0f;
	PlayerShot* shot = spawn(SHOT_SWAMP_SHIELD, x + startupX,
	                         y + (p->wallSliding ? -2.0f : 3.0f), direction, s_shield);
	if (!shot)
		return false;
	for (PlayerShot& other : s_shots)
		if (&other != shot && other.active && other.kind == SHOT_SWAMP_SHIELD && !other.hit)
			endShield(other);
	s_shieldContacts = {};
	shot->damage = SHIELD_DAMAGE;
	shot->pierces = true;
	shot->life = SHIELD_LIFE;
	shot->delay = SHIELD_START;
	shot->hitW = shot->hitH = SHIELD_HIT_RADIUS * 2.0f;
	shot->fallAnim = s_shieldDust;
	armShot(p, shot);
	return true;
}

void swampShoot(Player* p, const PlayerInput* input, int charge)
{
	if (charge == 2)
		swampShootCharged(p);
	else
		swampShootStandard(p, input);
}

bool swampCanCharge()
{
	return (gameState.upgradesUnlocked & UPGRADE_BUSTER) != 0;
}

bool swampUpdateShot(PlayerShot& shot, const Player* player, float dt)
{
	shot.life -= dt;
	if (shot.life <= 0.0f)
	{
		if (shot.hit)
			return false;
		if (shot.kind == SHOT_SWAMP_SHIELD)
			endShield(shot);
		else
		{
			stopShot(&shot, shot.x, STANDARD_HIT_TIME);
			audioPlaySfx(SFX_SWAMP_SMASH);
		}
	}
	if (!shot.hit && !shot.flying)
	{
		shot.delay -= dt;
		if (shot.delay <= 0.0f)
		{
			shot.anim = shot.flyAnim;
			shot.frame = 0;
			shot.frameTimer = 0.0f;
			shot.flying = true;
		}
	}
	if (shot.flying)
	{
		if (shot.kind == SHOT_SWAMP_SHIELD && player)
			updateShield(shot, *player, dt);
		else if (shot.kind == SHOT_SWAMP)
		{
			const float dx = shot.x - (player ? player->x - PLAYER_GODOT_X_OFFSET : 192.0f);
			const float dy = shot.y - (player ? player->y : 115.0f);
			if (dx * dx + dy * dy > MAX_DISTANCE * MAX_DISTANCE)
				return false;
			moveBoulder(shot, dt);
		}
	}
	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
	return true;
}

} // namespace weapons

void weaponsDemoSwampShot(float x, float y, int aim)
{
	weapons::spawnBoulder(x + 2.0f, y, 1, aim);
}
