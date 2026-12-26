/* The weapon of Scarab/Desert boss (WEAPON_DESERT): Sand Spreader cone and charged sand bomb.
 *
 * Derived from:
 *   Regenesisresources/scripts/FX/Shots/standard_desert_shot.gd
 *   Regenesisresources/scripts/FX/Shots/charged_desert_shot.gd
 *   Regenesisresources/scripts/Player/shots.gd
 */
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "stage.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace weapons {
namespace {

constexpr int STANDARD_DAMAGE = 12;
constexpr int CHARGED_DAMAGE = 16;
constexpr int STANDARD_AMMO_COST = 2;
constexpr int CHARGED_AMMO_COST = 2;

constexpr float START_DELAY = (0.8f + 0.4f) / 64.0f;
constexpr float STANDARD_LIFE = 0.30f;
constexpr float STANDARD_HIT_W = 56.0f;
constexpr float STANDARD_HIT_H = 68.0f;

constexpr float CHARGED_SPEED_X = 300.0f;
constexpr float CHARGED_SPEED_Y = -75.0f;
constexpr float CHARGED_GRAVITY = 350.0f;
constexpr float CHARGED_RISE_TIME = 0.15f;
constexpr float CHARGED_LIFE = 5.0f;
constexpr float CHARGED_SMALL_HIT = 12.0f;
constexpr float CHARGED_BLAST_HIT = 196.0f; // CollisionShapeLarge radius of 98 px.
constexpr float CHARGED_HIT_TIME = (1.0f + 1.0f + 6.0f) / 17.0f;

int s_startAnim;
int s_hitAnim;
int s_chargedAnim;
int s_chargedHitAnim;

void detonateCharged(PlayerShot& shot, bool protectedTarget = false)
{
	shot.hit = 1;
	shot.vx = 0.0f;
	shot.vy = 0.0f;
	shot.anim = shot.hitAnim;
	shot.frame = 0;
	shot.frameTimer = 0.0f;
	shot.life = CHARGED_HIT_TIME;
	shot.landTimer = 0.0f; // Elapsed time since the impact.
	shot.hitW = CHARGED_BLAST_HIT;
	shot.hitH = CHARGED_BLAST_HIT;
	shot.drawOffsetY = -5.0f;
	audioPlaySfx(protectedTarget ? SFX_DEFLECT : SFX_ENEMY_SHOT_FIRED);
	audioPlaySfx(SFX_DESERT_BOSS_BLAST);
	cameraShake(2.5f);

	// Apply the expanded blast radius to every target in range.
	if (s_targetsEnabled)
		hitTargets(shot, shot.x, shot.x);
	else if (s_demoTarget)
		s_demoTarget(shot.x, shot.y, CHARGED_BLAST_HIT * 0.5f);
}

bool desertShootStandard(Player* p)
{
	if (s_specialCooldown > 0 || weaponsShotCount() >= weaponsShotLimit() ||
	    gameStateWeaponAmmo(WEAPON_DESERT) <= 0)
		return false;

	float x, y;
	int direction;
	shotOrigin(*p, x, y, direction);

	PlayerShot* shot = desertSpawnShot(x, y, direction, p->vx, p->vy);
	if (!shot)
		return false;

	s_specialCooldown = specialCooldownFrames();
	gameStateSpendWeaponAmmo(WEAPON_DESERT, STANDARD_AMMO_COST);
	armShot(p, shot);
	return true;
}

bool desertShootCharged(Player* p)
{
	if (gameStateWeaponAmmo(WEAPON_DESERT) <= 0)
		return false;

	PlayerShot* shot = allocateShot();
	if (!shot)
		return false;

	float x, y;
	int direction;
	shotOrigin(*p, x, y, direction);

	shot->weapon = WEAPON_DESERT;
	shot->kind = SHOT_DESERT_CHARGED;
	shot->damage = CHARGED_DAMAGE;
	shot->counted = true;
	shot->pierces = true;
	shot->x = x + (direction < 0 ? -2.0f : 6.0f);
	shot->y = y;
	shot->vx = direction * CHARGED_SPEED_X;
	shot->vy = CHARGED_SPEED_Y;
	shot->direction = direction;
	shot->flip = direction < 0;
	shot->anim = shot->startAnim = s_startAnim;
	shot->flyAnim = s_chargedAnim;
	shot->hitAnim = s_chargedHitAnim;
	shot->life = CHARGED_LIFE;
	shot->delay = START_DELAY;
	shot->landTimer = CHARGED_RISE_TIME; // Counts down the initial upward arc.
	shot->hitW = CHARGED_SMALL_HIT;
	shot->hitH = CHARGED_SMALL_HIT;

	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
	gameStateSpendWeaponAmmo(WEAPON_DESERT, CHARGED_AMMO_COST);
	armShot(p, shot);
	return true;
}

bool updateStandard(PlayerShot& shot, float dt)
{
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;

	if (!shot.flying)
	{
		shot.delay -= dt;
		if (shot.delay <= 0.0f)
		{
			shot.delay = 0.0f;
			shot.flying = 1;
			shot.landTimer = 0.0f; // Elapsed time since the sand emitters started.
		}
		else
		{
			vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
		}
		return true;
	}

	shot.landTimer += dt;

	if (!shot.hit)
	{
		const float coneX = shot.x + shot.direction * (STANDARD_HIT_W * 0.5f);
		const float savedX = shot.x;
		shot.x = coneX;
		bool struck = false;
		if (s_targetsEnabled)
			struck = hitTargets(shot, coneX, coneX);
		else if (s_demoTarget && s_demoTarget(coneX, shot.y, STANDARD_HIT_W * 0.5f))
		{
			audioPlaySfx(SFX_ENEMY_HIT);
			struck = true;
		}
		shot.x = savedX;
		if (struck)
			shot.hit = 1;
	}
	return true;
}

bool updateCharged(PlayerShot& shot, float dt)
{
	if (shot.hit)
	{
		shot.landTimer += dt;
		vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
		return true;
	}

	if (!shot.flying)
	{
		shot.delay -= dt;
		if (shot.delay <= 0.0f)
		{
			shot.delay = 0.0f;
			shot.flying = 1;
			shot.anim = shot.flyAnim;
			shot.frame = 0;
			shot.frameTimer = 0.0f;
		}
		vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
		return true;
	}

	if (shot.landTimer > 0.0f)
	{
		shot.landTimer -= dt;
		shot.vy = CHARGED_SPEED_Y;
	}
	else
	{
		shot.vy += CHARGED_GRAVITY * dt;
	}

	const float fromX = shot.x;
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	shot.angle += dt * 4.0f;
	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);

	if (s_targetsEnabled &&
	    (shot.x < (float)cameraLeft() - 32.0f ||
	     shot.x > (float)cameraRight() + 32.0f ||
	     shot.y < (float)cameraTop() - 48.0f ||
	     shot.y > (float)cameraBottom() + 48.0f))
		return false;

	constexpr float radius = CHARGED_SMALL_HIT * 0.5f;
	const bool hitSolid = s_targetsEnabled
		? stageBoxSolid(shot.x - radius, shot.y - radius, shot.x + radius, shot.y + radius)
		: (s_demoSolid && s_demoSolid(shot.x, shot.y, radius));
	if (hitSolid)
	{
		detonateCharged(shot);
		return true;
	}

	if (shot.deflected)
		return true;
	if (s_targetsEnabled)
	{
		// The orb triggers a single explosion on contact. The explosion's area, not
		// the approach sweep, applies damage to the targets it overlaps.
		BusterSweep contact = {};
		contact.fromX = fromX;
		contact.toX = shot.x;
		contact.y = shot.y;
		contact.halfW = contact.halfH = CHARGED_SMALL_HIT * 0.5f;
		contact.weapon = shot.weapon;
		contact.shotKind = shot.kind;
		traceWeaponTargets(contact);
		if (contact.target != BUSTER_NO_TARGET)
		{
			shot.x = contact.impactX;
			detonateCharged(shot, contact.armored);
		}
	}
	else if (s_demoTarget && s_demoTarget(shot.x, shot.y, CHARGED_SMALL_HIT * 0.5f))
		detonateCharged(shot);
	return true;
}

} // namespace

void desertWeaponReset()
{
	s_startAnim = vfxFindAnim("desertStart");
	s_hitAnim = vfxFindAnim("desertHit");
	s_chargedAnim = vfxFindAnim("desertCharged");
	s_chargedHitAnim = vfxFindAnim("desertChargedHit");
}

PlayerShot* desertSpawnShot(float x, float y, int direction, float vx, float vy)
{
	PlayerShot* shot = allocateShot();
	if (!shot)
		return nullptr;

	shot->weapon = WEAPON_DESERT;
	shot->kind = SHOT_DESERT;
	shot->damage = STANDARD_DAMAGE;
	shot->counted = true;
	shot->x = x + (direction < 0 ? -9.0f : 4.0f);
	shot->y = y;
	shot->vx = vx;
	shot->vy = vy;
	shot->direction = direction;
	shot->flip = direction < 0;
	shot->anim = shot->startAnim = s_startAnim;
	shot->hitAnim = s_hitAnim;
	shot->life = STANDARD_LIFE;
	shot->delay = START_DELAY;
	shot->hitW = STANDARD_HIT_W;
	shot->hitH = STANDARD_HIT_H;

	audioPlaySfx(SFX_DESERT_BOSS_BLAST);
	cameraShake(1.0f);
	return shot;
}

void desertShoot(Player* p, const PlayerInput*, int charge)
{
	if (charge == 2)
		desertShootCharged(p);
	else
		desertShootStandard(p);
}

bool desertUpdateShot(PlayerShot& shot, const Player*, float dt)
{
	shot.life -= dt;
	if (shot.life <= 0.0f)
		return false;
	return shot.kind == SHOT_DESERT_CHARGED ? updateCharged(shot, dt) : updateStandard(shot, dt);
}

} // namespace weapons
