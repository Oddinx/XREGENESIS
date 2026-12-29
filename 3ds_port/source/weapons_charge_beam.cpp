#include "audio.h"
#include "boss_sigma.h"
#include "boss_swamp.h"
#include "camera.h"
#include "game_view.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace weapons {
namespace {

constexpr float START_TIME = 2.0f / 22.0f;
constexpr float BEAM_LIFE = 1.5f;
constexpr float FADE_TIME = 6.0f / 17.0f;
constexpr float DISPERSE_TIME = 4.0f / 11.0f;
constexpr float DAMAGE_INTERVAL = 0.9f;
constexpr float FLICKER_TIME = 0.1f;
int s_start, s_blast, s_core, s_fade, s_disperse;

BusterSweep beamSweep(const PlayerShot& shot, float center, float halfW, float halfH)
{
	BusterSweep sweep = {};
	sweep.fromX = sweep.toX = shot.x + center * shot.direction;
	sweep.y = shot.y;
	sweep.halfW = halfW;
	sweep.halfH = halfH;
	sweep.weapon = shot.weapon;
	return sweep;
}

void damageBossOnBeamEntry(const PlayerShot& shot, BusterTarget boss,
                           void (*traceBody)(BusterSweep&), bool& wasTouching)
{
	// The level-three beam body is active from spawn. Godot's Damage area
	// handles it on body_entered, independently of the boss's guard sensor.
	BusterSweep sweep = beamSweep(shot, 308.0f, 662.31244f * 0.5f, 14.0f);
	traceBody(sweep);
	const bool contact = sweep.target == boss;
	if (contact && !wasTouching && !sweep.armored)
		hitWeaponTarget(shot, sweep);
	wasTouching = contact;
}

void damageBeamTargets(PlayerShot& shot)
{
	BusterSweep sweep = beamSweep(shot, 311.0f, shot.hitW * 0.5f, shot.hitH * 0.5f);
	// Direct entry handles these boss bodies. Separate targets such as Bog
	// Snapper's bombs still participate in the periodic scan.
	if (sigma4::sigma::hp(0) > 0)
		sweep.skipTarget[sweep.skipCount++] = BUSTER_SIGMA_BOSS;
	if (swamp::boss::hp(0) > 0)
		sweep.skipTarget[sweep.skipCount++] = BUSTER_SWAMP_BOSS;
	while (sweep.skipCount < MAX_SHOT_HITS)
	{
		sweep.target = BUSTER_NO_TARGET;
		traceWeaponTargets(sweep);
		if (sweep.target == BUSTER_NO_TARGET)
			break;
		hitWeaponTarget(shot, sweep);
		sweep.skipTarget[sweep.skipCount] = sweep.target;
		sweep.skipIndex[sweep.skipCount++] = sweep.index;
	}
}

} // namespace

void chargeBeamReset()
{
	s_start = vfxFindAnim("chargeBeamStart");
	s_blast = vfxFindAnim("chargeBeam");
	s_core = vfxFindAnim("chargeBeamCore");
	s_fade = vfxFindAnim("chargeBeamFade");
	s_disperse = vfxFindAnim("chargeBeamDisperse");
}

void chargeBeamShoot(Player* player)
{
	if (weaponsShotCount() >= weaponsShotLimit())
		return;
	PlayerShot* shot = allocateShot();
	if (!shot)
		return;
	shotOrigin(*player, shot->x, shot->y, shot->direction);
	shot->x += shot->direction < 0 ? -28.0f : 18.0f;
	shot->flip = shot->direction < 0;
	shot->kind = SHOT_CHARGE_BEAM;
	shot->weapon = WEAPON_BUSTER;
	shot->counted = true;
	shot->damage = weaponsBusterBaseDamage(SHOT_CHARGE_BEAM);
	shot->hitW = 663.0f;
	shot->hitH = 27.0f;
	shot->life = BEAM_LIFE;
	shot->delay = START_TIME;
	shot->anim = s_start;
	shot->flyAnim = s_core;
	shot->fallAnim = s_disperse;
	audioPlaySfx(SFX_CHARGE_BEAM);
	cameraShake(2.5f);
	armShot(player, shot);
}

bool chargeBeamUpdate(PlayerShot& shot, float dt)
{
	shot.life -= dt;
	if (shot.life <= 0.0f)
	{
		if (shot.hit)
			return false;
		shot.hit = true;
		shot.flyAnim = s_fade;
		shot.life = FADE_TIME + DISPERSE_TIME;
		shot.iteration = 0;
		shot.targetVx = 0.0f;
	}
	if (!shot.flying)
	{
		shot.delay -= dt;
		if (shot.delay <= 0.0f)
		{
			shot.flying = true;
			shot.anim = s_blast;
			shot.frame = 0;
			shot.frameTimer = 0.0f;
		}
	}
	if (!shot.hit && s_targetsEnabled)
	{
		if (sigma4::sigma::hp(0) > 0)
			damageBossOnBeamEntry(shot, BUSTER_SIGMA_BOSS, sigma4::sigma::trace, shot.sigmaBeamContact);
		if (swamp::boss::hp(0) > 0)
			damageBossOnBeamEntry(shot, BUSTER_SWAMP_BOSS, swamp::boss::traceBody, shot.swampBeamContact);
	}
	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
	if (shot.flying)
	{
		if (shot.hit && shot.flyAnim != shot.fallAnim && shot.life <= DISPERSE_TIME)
		{
			shot.flyAnim = shot.fallAnim;
			shot.iteration = 0;
			shot.targetVx = 0.0f;
		}
		vfxAdvance(shot.flyAnim, &shot.iteration, &shot.targetVx, dt);
		shot.landTimer -= dt;
		if (!shot.hit && s_targetsEnabled && shot.landTimer <= 0.0f)
		{
			damageBeamTargets(shot);
			shot.landTimer = DAMAGE_INTERVAL;
		}
		shot.spawnedNext = !shot.hit && int((BEAM_LIFE - shot.life - START_TIME) / FLICKER_TIME) % 2 != 0;
	}
	return true;
}

} // namespace weapons

bool weaponsBusterPodDemo(Player& player, int ticks, const char*& pose)
{
	constexpr int RUN_TICKS = 90.0f / PLAYER_SPEED / STEP_TIME + 0.5f;
	constexpr int HOLD_TICKS = 120; // UpgradeDemos/shotTimer holds the completed charge for 2 s.
	static WeaponId previousWeapon;
	static int releaseTick;
	if (ticks == 0)
	{
		previousWeapon = gameState.currentWeapon;
		gameStateSetWeapon(WEAPON_BUSTER);
		releaseTick = -1;
	}

	PlayerInput input = {};
	input.left = ticks < RUN_TICKS;
	playerUpdate(&player, &input, STEP_TIME, false);
	input.shotHeld = ticks >= RUN_TICKS && (releaseTick < 0 || ticks < releaseTick);
	weaponsUpdate(&player, &input, STEP_TIME, WeaponControls::Active);
	if (weaponsChargeLevel() == 3 && releaseTick < 0)
		releaseTick = ticks + HOLD_TICKS;

	pose = playerAnimationName(&player);
	if (releaseTick < 0 || ticks < releaseTick + SHOT_ANIM_FRAMES)
		return false;
	gameStateSetWeapon(previousWeapon);
	return true;
}
