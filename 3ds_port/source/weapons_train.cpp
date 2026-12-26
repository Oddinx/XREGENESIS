#include <math.h>

#include "audio.h"
#include "camera.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace weapons {
namespace {

struct TrainShot
{
	ShotKind kind;
	int damage, ammo;
	float speed, life, diameter, searchHalfW;
	const char* startName;
	const char* flyName;
	const char* hitName;
	int startAnim, flyAnim, hitAnim;
};

// Range, damage area and life from the two Train shot scenes and their scripts.
TrainShot s_standard = { SHOT_TRAIN, 6, 1, 290.0f, 2.2f, 8.0f, 168.0f,
                         "trainStart", "train", "trainHit", -1, -1, -1 };
TrainShot s_charged = { SHOT_TRAIN_CHARGED, 8, 2, 310.0f, 6.0f, 28.0f, 185.5f,
                        "trainChargedStart", "trainCharged", "trainChargedHit", -1, -1, -1 };
constexpr float START_TIME = (0.8f + 0.4f) / 64.0f;
constexpr float HOMING_DELAY = 0.15f;
constexpr float SEARCH_HALF_HEIGHT = 125.0f;
constexpr float DAMAGE_INTERVAL = 1.1f;
constexpr int CHARGED_HIT_LIMIT = 4;
constexpr float HIT_TIME = 4.0f / 20.0f;
int s_trailAnim;

PlayerShot* spawn(const TrainShot& def, float x, float y, int direction, bool facingLeft)
{
	PlayerShot* shot = allocateShot();
	if (!shot)
		return nullptr;
	shot->kind = def.kind;
	shot->weapon = WEAPON_TRAIN;
	shot->counted = true;
	shot->damage = def.damage;
	shot->flip = direction < 0;
	shot->x = x + (def.kind == SHOT_TRAIN ? (facingLeft ? -4.0f : 2.0f) : (facingLeft ? 0.0f : 5.0f));
	shot->y = y;
	shot->vx = direction * def.speed;
	shot->hitW = shot->hitH = def.diameter;
	shot->life = def.life;
	shot->delay = START_TIME;
	shot->anim = def.startAnim;
	shot->flyAnim = def.flyAnim;
	shot->hitAnim = def.hitAnim;
	audioPlaySfx(SFX_TRAIN_ELECTRICAL);
	return shot;
}

bool seek(PlayerShot& shot, const TrainShot& def, float& x, float& y)
{
	if (!s_targetsEnabled)
		return s_demoSeek && s_demoSeek(shot.x, shot.y, def.searchHalfW, SEARCH_HALF_HEIGHT, x, y);

	BusterHoming homing = { shot.x, shot.y, shot.homingTarget, shot.homingIndex, INFINITY, 0, 0, false };
	BusterSweep search = {};
	search.fromX = shot.x - def.searchHalfW;
	search.toX = shot.x + def.searchHalfW;
	search.y = shot.y;
	search.halfH = SEARCH_HALF_HEIGHT;
	search.weapon = WEAPON_TRAIN;
	search.shotKind = shot.kind;
	search.homing = &homing;
	traceWeaponTargets(search);
	shot.homingTarget = search.target;
	shot.homingIndex = search.index;
	x = homing.targetX;
	y = homing.targetY;
	return search.target != BUSTER_NO_TARGET;
}

void steer(PlayerShot& shot, const TrainShot& def, float dt)
{
	float x, y;
	if (!seek(shot, def, x, y) || def.life - shot.life < HOMING_DELAY)
		return;
	const float dx = x - shot.x, dy = y - shot.y;
	const float length = sqrtf(dx * dx + dy * dy);
	if (length > 0.01f)
	{
		shot.vx += (dx * def.speed / length - shot.vx) * 3.0f * dt;
		shot.vy += (dy * def.speed / length - shot.vy) * 3.0f * dt;
	}
}

bool touchTargets(PlayerShot& shot, float fromX, float fromY)
{
	const bool charged = shot.kind == SHOT_TRAIN_CHARGED;
	if (!s_targetsEnabled)
		return s_demoTarget && s_demoTarget(shot.x + 3.0f, shot.y, shot.hitW * 0.5f);

	// The damage area's local Y offset rotates into +3 px in world X.
	BusterSweep sweep = {};
	sweep.fromX = fromX + 3.0f;
	sweep.toX = shot.x + 3.0f;
	sweep.y = (fromY + shot.y) * 0.5f;
	sweep.halfW = shot.hitW * 0.5f;
	sweep.halfH = (shot.hitH + fabsf(shot.y - fromY)) * 0.5f;
	sweep.weapon = shot.weapon;
	sweep.shotKind = shot.kind;

	uint32_t contacts[MAX_SHOT_HITS];
	const bool pulse = shot.landTimer <= 0.0f;
	bool hit = false;
	while (sweep.skipCount < MAX_SHOT_HITS)
	{
		sweep.target = BUSTER_NO_TARGET;
		traceWeaponTargets(sweep);
		if (sweep.target == BUSTER_NO_TARGET)
			break;
		const uint32_t id = (uint32_t(sweep.target) << 24) | uint32_t(sweep.index);
		bool touching = false;
		for (int i = 0; i < shot.contactCount; ++i)
			touching |= shot.contacts[i] == id;
		if (!touching || pulse)
		{
			const bool boss = hitWeaponTarget(shot, sweep, charged ? 3 : 2, true);
			if (!hit && !sweep.armored)
				audioPlaySfx(boss ? SFX_BIG_HIT : SFX_ENEMY_HIT);
			if (!charged)
			{
				shot.x = sweep.impactX - 3.0f;
				return true;
			}
			hit = true;
		}
		contacts[sweep.skipCount] = id;
		sweep.skipTarget[sweep.skipCount] = sweep.target;
		sweep.skipIndex[sweep.skipCount++] = sweep.index;
	}
	shot.contactCount = sweep.skipCount;
	for (int i = 0; i < shot.contactCount; ++i)
		shot.contacts[i] = contacts[i];
	return hit;
}

} // namespace

void trainWeaponReset()
{
	s_trailAnim = vfxFindAnim("trainTrail");
	TrainShot* const shots[] = { &s_standard, &s_charged };
	for (TrainShot* def : shots)
	{
		def->startAnim = vfxFindAnim(def->startName);
		def->flyAnim = vfxFindAnim(def->flyName);
		def->hitAnim = vfxFindAnim(def->hitName);
	}
}

void trainShoot(Player* player, const PlayerInput*, int charge)
{
	if (gameStateWeaponAmmo(WEAPON_TRAIN) <= 0 || weaponsShotCount() >= weaponsShotLimit())
		return;
	const TrainShot& def = charge >= 2 ? s_charged : s_standard;
	if (def.kind == SHOT_TRAIN && s_specialCooldown > 0)
		return;
	float x, y;
	int direction;
	shotOrigin(*player, x, y, direction);
	if (def.kind == SHOT_TRAIN_CHARGED)
	{
		// shots.gd uses (17,-31) in place of the ordinary (22,-34) barrel offset.
		x -= 5.0f;
		y += 3.0f;
	}
	if (PlayerShot* shot = spawn(def, x, y, direction, player->facing < 0))
	{
		gameStateSpendWeaponAmmo(WEAPON_TRAIN, def.ammo);
		if (def.kind == SHOT_TRAIN)
			s_specialCooldown = specialCooldownFrames();
		armShot(player, shot);
	}
}

bool trainUpdateShot(PlayerShot& shot, const Player*, float dt)
{
	shot.life -= dt;
	shot.angle -= dt;
	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
	if (shot.hit)
		return shot.life > 0.0f;
	if (shot.life <= 0.0f)
	{
		stopShot(&shot, shot.x, HIT_TIME);
		audioPlaySfx(SFX_SWAMP_SMASH);
		return true;
	}

	if (!shot.flying)
	{
		shot.delay -= dt;
		if (shot.delay > 0.0f)
		{
			const auto& def = shot.kind == SHOT_TRAIN_CHARGED ? s_charged : s_standard;
			float x, y;
			seek(shot, def, x, y);
			return true;
		}
		shot.flying = true;
		shot.anim = shot.flyAnim;
		shot.frame = 0;
		shot.frameTimer = 0.0f;
	}

	const bool charged = shot.kind == SHOT_TRAIN_CHARGED;
	const TrainShot& def = charged ? s_charged : s_standard;
	steer(shot, def, dt);
	const float fromX = shot.x, fromY = shot.y;
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	if (weaponsShotAgeTicks(shot) % (charged ? 3 : 5) == 0 && gameStateOptions().environmentParticles)
		vfxSpawn(s_trailAnim, shot.x, shot.y, 0.0f, -11.0f, shot.flip, 0.15f);
	if (s_targetsEnabled && (shot.x < cameraLeft() - 64.0f || shot.x > cameraRight() + 64.0f ||
	                         shot.y < cameraTop() - 48.0f || shot.y > cameraBottom() + 48.0f))
		return false;

	shot.landTimer -= dt;
	if (touchTargets(shot, fromX, fromY))
	{
		shot.homingTarget = BUSTER_NO_TARGET;
		shot.landTimer = DAMAGE_INTERVAL;
		if (!charged || ++shot.iteration >= CHARGED_HIT_LIMIT)
			stopShot(&shot, shot.x, HIT_TIME);
	}
	return true;
}

} // namespace weapons

void weaponsDemoTrainShot(float x, float y)
{
	weapons::spawn(weapons::s_standard, x, y, 1, false);
}
