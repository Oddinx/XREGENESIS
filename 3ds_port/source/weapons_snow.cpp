/* The weapon of Tundrion (WEAPON_SNOW): standard 3-way ice shards and charged ice blast.
 *
 * Derived from:
 *   Regenesisresources/scripts/FX/Shots/standard_snow_shot.gd
 *   Regenesisresources/scripts/FX/Shots/charged_snow_shot.gd
 *   Regenesisresources/scripts/Player/shots.gd
 */
#include <math.h>

#include "audio.h"
#include "camera.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace weapons {
namespace {

constexpr int STANDARD_DAMAGE = 4;
constexpr int CHARGED_DAMAGE = 10;
constexpr int STANDARD_AMMO_COST = 1;
constexpr int CHARGED_AMMO_COST = 2;

constexpr float STANDARD_X_SPEED = 500.0f;
constexpr float STANDARD_Y_SPEED = 300.0f;
constexpr float CHARGED_SPEED = SHOT_SPEED; // STANDARD_SHOT_SPEED = 550.0f

constexpr float SHOT_LIFE = 0.8f;
constexpr float STANDARD_START_DELAY = (0.8f + 0.4f) / 64.0f;
constexpr float CHARGED_START_DELAY = 0.1f;
constexpr float HIT_TIME = 4.3f / 15.0f; // frames 0..3 of shotHit before frame 4 (null)

constexpr float STANDARD_HIT_SIZE = 8.0f;  // CircleShape2D radius 4.0
constexpr float CHARGED_HIT_W = 36.0f;     // RectangleShape2D(23, 36) rotated 90 deg
constexpr float CHARGED_HIT_H = 23.0f;

int s_startAnim;
int s_straightAnim;
int s_angleAnim;
int s_hitAnim;
int s_chargedAnim;

void muzzle(const Player& player, float& x, float& y, int& direction)
{
	int dx, dy, behind;
	muzzlePosition(&player, &dx, &dy, &behind);
	direction = player.wallSliding ? -player.facing : player.facing;
	x = player.x + (behind ? -player.facing : player.facing) * dx;
	y = player.y + dy;
}

} // namespace

void snowWeaponReset()
{
	s_startAnim = vfxFindAnim("snowStart");
	s_straightAnim = vfxFindAnim("snowStraight");
	s_angleAnim = vfxFindAnim("snowAngle");
	s_hitAnim = vfxFindAnim("snowHit");
	s_chargedAnim = vfxFindAnim("snowCharged");
}

PlayerShot* snowSpawnShot(float x, float y, int direction, int aim, bool counted)
{
	PlayerShot* shot = allocateShot();
	if (!shot)
		return nullptr;

	shot->weapon = WEAPON_SNOW;
	shot->kind = SHOT_SNOW;
	shot->damage = STANDARD_DAMAGE;
	shot->counted = counted;
	shot->x = x + direction * 5.0f;
	shot->y = y + 2.0f;
	shot->vx = direction * STANDARD_X_SPEED;
	shot->vy = aim * STANDARD_Y_SPEED;
	shot->flip = (direction < 0) ^ (aim > 0);
	shot->anim = shot->startAnim = s_startAnim;
	shot->flyAnim = aim == 0 ? s_straightAnim : s_angleAnim;
	shot->hitAnim = s_hitAnim;
	shot->life = SHOT_LIFE;
	shot->delay = STANDARD_START_DELAY;
	shot->hitW = shot->hitH = STANDARD_HIT_SIZE;
	return shot;
}

bool snowShootStandard(Player* p)
{
	if (s_specialCooldown > 0 || weaponsShotCount() >= weaponsShotLimit() ||
	    gameStateWeaponAmmo(WEAPON_SNOW) <= 0)
		return false;

	float x, y;
	int direction;
	muzzle(*p, x, y, direction);

	PlayerShot* up = snowSpawnShot(x, y, direction, -1, true);
	if (!up)
		return false;
	snowSpawnShot(x, y, direction, 0, false);
	snowSpawnShot(x, y, direction, 1, false);

	audioPlaySfx(SFX_ICE_BREAK2);
	s_specialCooldown = specialCooldownFrames();
	gameStateSpendWeaponAmmo(WEAPON_SNOW, STANDARD_AMMO_COST);
	armShot(p, up);
	return true;
}

bool snowShootCharged(Player* p)
{
	if (gameStateWeaponAmmo(WEAPON_SNOW) <= 0)
		return false;

	PlayerShot* shot = allocateShot();
	if (!shot)
		return false;

	float x, y;
	int direction;
	muzzle(*p, x, y, direction);

	shot->weapon = WEAPON_SNOW;
	shot->kind = SHOT_SNOW_CHARGED;
	shot->damage = CHARGED_DAMAGE;
	shot->counted = true;
	shot->x = x + direction * 8.0f;
	shot->y = y + (p->wallSliding ? -5.0f : 0.0f);
	shot->vx = direction * CHARGED_SPEED;
	shot->vy = 0.0f;
	shot->flip = direction < 0;
	shot->anim = shot->startAnim = s_startAnim;
	shot->flyAnim = s_chargedAnim;
	shot->hitAnim = s_hitAnim;
	shot->life = SHOT_LIFE;
	shot->delay = CHARGED_START_DELAY;
	shot->hitW = CHARGED_HIT_W;
	shot->hitH = CHARGED_HIT_H;

	audioPlaySfx(SFX_ICE_BREAK2);
	cameraShake(1.0f);
	gameStateSpendWeaponAmmo(WEAPON_SNOW, CHARGED_AMMO_COST);
	armShot(p, shot);
	return true;
}

bool snowUpdateShot(PlayerShot& shot, float dt)
{
	shot.life -= dt;
	if (shot.life <= 0.0f)
		return false;

	if (shot.hit)
	{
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

	const float fromX = shot.x;
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);

	if (s_targetsEnabled &&
	    (shot.x < (float)cameraLeft() - 32.0f ||
	     shot.x > (float)cameraRight() + 32.0f ||
	     shot.y < (float)cameraTop() - 32.0f ||
	     shot.y > (float)cameraBottom() + 32.0f))
		return false;

	if (!shot.deflected)
	{
		bool struck = false;
		if (s_targetsEnabled)
			struck = hitTargets(shot, fromX, shot.x);
		else if (s_demoTarget && s_demoTarget(shot.x, shot.y, shot.hitW * 0.5f))
		{
			stopShot(&shot, shot.x, HIT_TIME);
			audioPlaySfx(SFX_ENEMY_HIT);
			struck = true;
		}
		if (struck)
		{
			if (shot.hit)
				shot.life = fminf(shot.life, HIT_TIME);
			else
				return false;
		}
	}
	return true;
}

} // namespace weapons
