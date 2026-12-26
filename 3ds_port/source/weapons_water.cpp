#include <math.h>

#include "audio.h"
#include "stage.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace weapons {
namespace {

struct HydroShot
{
	ShotKind kind;
	int damage;
	float speed, radius;
	const char* start, *fly, *hit, *splash;
	int startAnim, flyAnim, hitAnim, splashAnim;
	float startTime, hitTime, splashTime;
};

HydroShot s_standard = {
	SHOT_WATER, 4, 260.0f, 6.08276f, "hydroStart", "hydro", "hydroHit", "hydroSplash", -1, -1, -1, -1, 0, 0, 0,
};
HydroShot s_charged = {
	SHOT_WATER_CHARGED, 8, 350.0f, 12.0f,
	"hydroChargedStart", "hydroCharged", "hydroChargedHit", "hydroChargedSplash", -1, -1, -1, -1, 0, 0, 0,
};

constexpr float LIFE = 5.0f, GRAVITY_DELAY = 0.15f;
constexpr float GRAVITY = 300.0f, SHARD_SPEED = 60.0f, SHARD_OFFSET = 5.0f;
constexpr float ASCENT = -260.0f / 6.0f; // Standard and split projectiles share standard_water_shot.gd.
constexpr float HALF_PI = 1.5707963f;
constexpr int AMMO_COST = 1;

void resolveAnimations(HydroShot& def)
{
	def.startAnim = vfxFindAnim(def.start);
	def.flyAnim = vfxFindAnim(def.fly);
	def.hitAnim = vfxFindAnim(def.hit);
	def.splashAnim = vfxFindAnim(def.splash);
	def.startTime = vfxAnimLength(def.startAnim);
	def.hitTime = vfxAnimLength(def.hitAnim);
	def.splashTime = vfxAnimLength(def.splashAnim);
}

PlayerShot* spawn(const HydroShot& def, float x, float y, int direction, bool mirrored, bool counted,
                  const BusterSweep* parentImpact = nullptr, bool shard = false)
{
	PlayerShot* shot = shard ? allocateShotNextFrame() : allocateShot();
	if (!shot)
		return nullptr;
	const bool charged = def.kind == SHOT_WATER_CHARGED;
	shot->kind = def.kind;
	shot->weapon = WEAPON_WATER;
	shot->damage = def.damage;
	shot->x = x + (charged ? (mirrored ? -2.0f : 4.0f) : (mirrored ? -4.0f : 2.0f));
	shot->y = y + (charged ? 0.0f : 2.0f);
	shot->vx = direction * (shard ? SHARD_SPEED : def.speed);
	shot->vy = charged ? 0.0f : ASCENT;
	shot->flip = direction < 0;
	shot->hitW = shot->hitH = def.radius * 2.0f;
	// The Area2D rotation maps its shape's (0,3) to (-3,0), cancelling its X offset.
	shot->life = LIFE;
	shot->delay = shard ? 0.0f : def.startTime;
	shot->flying = shard;
	shot->anim = shard ? def.flyAnim : def.startAnim;
	shot->counted = counted;
	shot->iteration = shard;
	if (parentImpact)
	{
		shot->homingTarget = parentImpact->target;
		shot->homingIndex = parentImpact->index;
	}
	audioPlaySfx(SFX_WATER_BOSS_SHOT);
	return shot;
}

bool hitsTerrain(float x, float y, float radius)
{
	if (!s_targetsEnabled)
		return s_demoSolid && s_demoSolid(x, y, radius);
	return stageBoxSolid(x - radius, y - radius, x + radius, y + radius);
}

void splash(PlayerShot& shot, const HydroShot& def, const BusterSweep* impact, float angle = 0.0f)
{
	if (!shot.iteration)
	{
		spawn(s_standard, shot.x + SHARD_OFFSET, shot.y, 1, false, false, impact, true);
		spawn(s_standard, shot.x - SHARD_OFFSET, shot.y, -1, false, false, impact, true);
	}
	shot.hit = true;
	shot.angle = angle;
	shot.anim = impact ? def.hitAnim : def.splashAnim;
	shot.life = impact ? def.hitTime : def.splashTime;
	shot.drawOffsetY = -5.0f;
	shot.frame = 0;
	shot.frameTimer = 0.0f;
}

bool hitTarget(PlayerShot& shot, const HydroShot& def, float x, float y, bool underGravityDelay)
{
	if (!s_targetsEnabled)
		return false;
	BusterSweep sweep = {};
	sweep.fromX = shot.x;
	sweep.toX = x;
	sweep.y = (shot.y + y) * 0.5f;
	sweep.halfW = def.radius;
	sweep.halfH = def.radius + fabsf(y - shot.y) * 0.5f;
	sweep.weapon = shot.weapon;
	sweep.shotKind = shot.kind;
	if (underGravityDelay && shot.homingTarget != BUSTER_NO_TARGET)
	{
		sweep.skipTarget[0] = shot.homingTarget;
		sweep.skipIndex[0] = shot.homingIndex;
		sweep.skipCount = 1;
	}
	traceWeaponTargets(sweep);
	if (sweep.target == BUSTER_NO_TARGET)
		return false;

	const bool charged = def.kind == SHOT_WATER_CHARGED;
	const bool weakness = sweep.target == BUSTER_FIRE_BOSS;
	const int bossDamage = weakness ? (charged ? 8 : 6) : (charged ? 3 : 2);
	if (weakness)
		shot.damage = bossDamage; // The Fire boss and its babies share the Water weakness.
	const bool boss = hitWeaponTarget(shot, sweep, bossDamage, false);
	if (!sweep.armored)
		audioPlaySfx(boss ? SFX_BIG_HIT : SFX_SPLASH);
	const float fraction = x == shot.x ? 1.0f : (sweep.impactX - shot.x) / (x - shot.x);
	shot.x = sweep.impactX;
	shot.y += (y - shot.y) * fraction;
	splash(shot, def, &sweep);
	return true;
}

} // namespace

void waterWeaponReset()
{
	resolveAnimations(s_standard);
	resolveAnimations(s_charged);
}

void waterShoot(Player* player, const PlayerInput*, int charge)
{
	const bool charged = charge >= 2;
	if ((!charged && s_specialCooldown > 0) || weaponsShotCount() >= weaponsShotLimit() ||
	    gameStateWeaponAmmo(WEAPON_WATER) < AMMO_COST)
		return;
	float x, y;
	int direction;
	shotOrigin(*player, x, y, direction);
	if (charged)
	{
		x -= 5.0f; // shots.gd uses (17,-31) for charge and (22,-34) for the standard shot.
		y += 3.0f;
	}
	if (PlayerShot* shot = spawn(charged ? s_charged : s_standard, x, y, direction, player->facing < 0, true))
	{
		gameStateSpendWeaponAmmo(WEAPON_WATER, AMMO_COST);
		if (!charged)
			s_specialCooldown = specialCooldownFrames();
		armShot(player, shot);
	}
}

bool waterUpdateShot(PlayerShot& shot, const Player*, float dt)
{
	shot.life -= dt;
	if (shot.life <= 0.0001f)
		return false;
	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
	if (shot.hit)
		return true;
	const HydroShot& def = shot.kind == SHOT_WATER_CHARGED ? s_charged : s_standard;
	if (!shot.flying && (shot.delay -= dt) <= 0.0f)
	{
		shot.flying = true;
		shot.anim = def.flyAnim;
		shot.frame = 0;
		shot.frameTimer = 0.0f;
	}
	const bool launch = shot.life > LIFE - GRAVITY_DELAY;
	if (shot.flying && !launch && def.kind == SHOT_WATER)
		shot.vy += GRAVITY * dt;
	const float dx = shot.flying ? shot.vx * dt : 0.0f;
	const float dy = shot.vy * dt;
	const float x = shot.x + dx;
	const float y = shot.y + dy;
	const bool terrain = !(launch && shot.iteration && shot.homingTarget == BUSTER_NO_TARGET) &&
	                     hitsTerrain(x, y, def.radius);
	float fraction = 1.0f;
	if (terrain)
	{
		float blocked = 1.0f;
		fraction = 0.0f;
		// Up to 6 px per frame. Three subdivisions keep the splash within a pixel of contact.
		for (int i = 0; i < 3; ++i)
		{
			const float mid = (fraction + blocked) * 0.5f;
			if (hitsTerrain(shot.x + dx * mid, shot.y + dy * mid, def.radius))
				blocked = mid;
			else
				fraction = mid;
		}
	}
	const bool vertical = terrain &&
	                      (hitsTerrain(shot.x, y, def.radius) || !hitsTerrain(x, shot.y, def.radius));
	const float endX = shot.x + dx * fraction, endY = shot.y + dy * fraction;
	if (hitTarget(shot, def, endX, endY, launch))
		return true;
	shot.x = endX;
	shot.y = endY;
	if (terrain)
	{
		audioPlaySfx(SFX_SPLASH);
		splash(shot, def, nullptr, vertical ? (shot.vy < 0.0f ? 2 * HALF_PI : 0.0f)
		                                   : (shot.vx < 0.0f ? HALF_PI : -HALF_PI));
	}
	return true;
}

} // namespace weapons

void weaponsDemoWaterShot(float x, float y)
{
	weapons::spawn(weapons::s_standard, x, y, 1, false, false);
}
