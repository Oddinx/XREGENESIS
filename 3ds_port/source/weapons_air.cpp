#include <math.h>

#include "audio.h"
#include "camera.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace weapons {
namespace {

struct AirShot
{
	ShotKind kind;
	int ammo, damage;
	float life, fadeLife, width, height, spriteY, alpha;
	int startAnim, flyAnim;
};

// Scene hit areas are vertical capsules. The shared sweep uses their enclosing boxes.
AirShot s_standard = { SHOT_AIR, 2, 6, 0.8f, 0.0f, 14.0f, 70.0f, 0.0f, 193.0f / 255.0f, -1, -1 };
AirShot s_charged = { SHOT_AIR_CHARGED, 5, 12, 2.0f, 0.4f, 60.0f, 276.0f, -23.0f, 145.0f / 255.0f, -1, -1 };
int s_startLit[2], s_flyLit[2];
constexpr float SPEED = 150.0f;
constexpr float START_TIME = (0.8f + 0.4f) / 64.0f;
constexpr float RISE_AT_LAUNCH = 5.0f;
// airShotTimer defaults to one second. The Fire buster upgrade sets it to 0.5 s.
constexpr int COOLDOWN = 60, UPGRADE_COOLDOWN = 30;

void initializeWave(PlayerShot& shot, const AirShot& def, float x, float y, int direction)
{
	shot.kind = def.kind;
	shot.weapon = WEAPON_AIR;
	shot.damage = def.damage;
	shot.direction = direction;
	shot.flip = direction < 0;
	shot.x = x;
	shot.y = y;
	shot.vx = direction * SPEED;
	shot.hitW = def.width;
	shot.hitH = def.height;
	shot.hitOffsetY = shot.drawOffsetY = def.spriteY;
	shot.life = def.life;
	shot.fade = 1.0f - def.alpha;
	shot.delay = START_TIME;
	shot.anim = def.startAnim;
	shot.pierces = true;
}

PlayerShot* spawnPair(const AirShot& def, float x, float y, int direction, bool fromWall, bool counted)
{
	PlayerShot* forward = allocateShot();
	if (!forward)
		return nullptr;
	PlayerShot* backward = allocateShot();
	if (!backward)
	{
		forward->active = false;
		return nullptr;
	}
	const bool charged = def.kind == SHOT_AIR_CHARGED;
	// Each charged scene offsets itself toward the cannon by six px using its source facing.
	const float dx = charged ? 6.0f * direction * (fromWall ? -1 : 1) : 0.0f;
	initializeWave(*forward, def, x - dx, y, direction);
	initializeWave(*backward, def, x + dx, y, -direction);
	forward->counted = counted;
	audioPlaySfx(SFX_AIR_BOSS_WIND);
	return forward;
}

void hitDemoTargets(const PlayerShot& shot)
{
	if (!s_demoTarget)
		return;
	const float radius = shot.hitW * 0.5f;
	const float stem = shot.hitH * 0.5f - radius;
	for (float offset = -stem; offset <= stem; offset += radius * 2.0f)
		s_demoTarget(shot.x, shot.y + shot.hitOffsetY + offset, radius);
}

void hitWaveTargets(PlayerShot& shot, float fromX)
{
	BusterSweep sweep = {};
	sweep.fromX = fromX;
	sweep.toX = shot.x;
	sweep.y = shot.y + shot.hitOffsetY;
	sweep.halfW = shot.hitW * 0.5f;
	sweep.halfH = shot.hitH * 0.5f;
	sweep.weapon = shot.weapon;
	sweep.shotKind = shot.kind;
	uint32_t contacts[MAX_SHOT_HITS];
	while (sweep.skipCount < MAX_SHOT_HITS)
	{
		sweep.target = BUSTER_NO_TARGET;
		sweep.impactX = shot.direction > 0 ? INFINITY : -INFINITY;
		traceWeaponTargets(sweep);
		if (sweep.target == BUSTER_NO_TARGET)
			break;
		const uint32_t id = (uint32_t(sweep.target) << 24) | uint32_t(sweep.index);
		bool continuous = false;
		for (int i = 0; i < shot.contactCount; ++i)
			continuous |= shot.contacts[i] == id;
		if (!continuous)
		{
			const bool charged = shot.kind == SHOT_AIR_CHARGED;
			const bool weakness = sweep.target == BUSTER_DESERT_BOSS && sweep.index == 0;
			const int bossDamage = weakness ? (charged ? 8 : 6) : (charged ? 3 : 2);
			const bool boss = hitWeaponTarget(shot, sweep, bossDamage, true);
			if (!sweep.armored)
				audioPlaySfx(boss ? SFX_BIG_HIT : SFX_ENEMY_HIT);
		}
		contacts[sweep.skipCount] = id;
		sweep.skipTarget[sweep.skipCount] = sweep.target;
		sweep.skipIndex[sweep.skipCount++] = sweep.index;
	}
	shot.contactCount = sweep.skipCount;
	for (int i = 0; i < shot.contactCount; ++i)
		shot.contacts[i] = contacts[i];
}

} // namespace

void airWeaponReset()
{
	s_standard.startAnim = vfxFindAnim("airStart");
	s_standard.flyAnim = vfxFindAnim("air");
	s_charged.startAnim = vfxFindAnim("airChargedStart");
	s_charged.flyAnim = vfxFindAnim("airCharged");
	s_startLit[0] = vfxFindAnim("airStartLow");
	s_startLit[1] = vfxFindAnim("airStartHigh");
	s_flyLit[0] = vfxFindAnim("airLow");
	s_flyLit[1] = vfxFindAnim("airHigh");
}

void airShoot(Player* player, const PlayerInput*, int charge)
{
	if (weaponsShotCount() >= weaponsShotLimit() || gameStateWeaponAmmo(WEAPON_AIR) <= 0)
		return;
	const bool charged = charge >= 2;
	// Charge level 1 also uses _create_standard_shot and checks airShotTimer.
	if (!charged && s_airCooldown > 0)
		return;
	const AirShot& def = charged ? s_charged : s_standard;
	float x, y;
	int direction;
	shotOrigin(*player, x, y, direction);
	if (charged)
	{
		x -= 5.0f; // shots.gd moves the charged barrel offset from (22,-34) to (17,-31).
		y += 3.0f + 22.0f;
	}
	if (PlayerShot* shot = spawnPair(def, x, y, direction, player->wallSliding, true))
	{
		gameStateSpendWeaponAmmo(WEAPON_AIR, def.ammo);
		if (charged)
			cameraShake(2.0f);
		else
			s_airCooldown = (gameState.upgradesUnlocked & UPGRADE_BUSTER) ? UPGRADE_COOLDOWN : COOLDOWN;
		armShot(player, shot);
	}
}

bool airUpdateShot(PlayerShot& shot, const Player*, float dt)
{
	shot.life -= dt;
	if (shot.life <= 0.0001f)
		return false;
	const AirShot& def = shot.kind == SHOT_AIR_CHARGED ? s_charged : s_standard;
	shot.fade = fminf(1.0f, 1.0f - def.alpha + fmaxf(0.0f, (def.fadeLife - shot.life) * 3.0f));

	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
	if (!shot.flying && (shot.delay -= dt) <= 0.0f)
	{
		shot.flying = true;
		shot.y -= RISE_AT_LAUNCH;
		shot.frame = 0;
		shot.frameTimer = 0.0f;
	}
	shot.anim = shot.flying ? def.flyAnim : def.startAnim;
	if (shot.kind == SHOT_AIR && gameState.lightsEnabled)
	{
		// Godot's 0.01 s light timer toggles once per frame at 60 Hz.
		const int phase = (s_frame - shot.bornFrame) & 1;
		shot.anim = shot.flying ? s_flyLit[phase] : s_startLit[phase];
	}
	if (!shot.flying)
		return true;
	const float fromX = shot.x;
	shot.x += shot.vx * dt;
	if (s_targetsEnabled)
		hitWaveTargets(shot, fromX);
	else
		hitDemoTargets(shot);
	return true;
}

} // namespace weapons

void weaponsDemoAirShot(float x, float y)
{
	weapons::spawnPair(weapons::s_standard, x, y, 1, false, false);
}
