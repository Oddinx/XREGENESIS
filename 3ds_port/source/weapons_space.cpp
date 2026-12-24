#include <math.h>

#include "audio.h"
#include "camera.h"
#include "enemy_shot.h"
#include "stage.h"
#include "vfx.h"
#include "weapons_internal.h"

namespace weapons {
namespace {

// Values from standard_space_shot.{tscn,gd}, standard_space_shot2.{tscn,gd}, charged_space_shot.{tscn,gd}.
constexpr int STANDARD_DAMAGE = 6;
constexpr int BOSS_DAMAGE = 2;
constexpr int WEAKNESS_BOSS_DAMAGE = 6;
constexpr int AMMO_COST = 1;
constexpr int MAX_SHIELD_DEFLECTS = 8;

constexpr float STANDARD_SPEED = 460.0f;
constexpr float SHARD_SPEED = 400.0f;
constexpr float STANDARD_LIFE = 1.0f;
constexpr float SHARD_LIFE = 1.0f;
constexpr float SHIELD_LIFE = 20.0f;
constexpr float SHIELD_AMMO_INTERVAL = 1.5f;
constexpr float START_DELAY = (0.8f + 0.4f) / 64.0f;
constexpr float SHARD_WALL_GRACE = 0.03f;
constexpr float SHARD_WALL_BACKOFF = 4.0f;
constexpr float SHIELD_RING_SPEED = 5.0f;

constexpr float STANDARD_HALF_W = 13.0f;
constexpr float STANDARD_HALF_H = 3.0f;
constexpr float SHARD_RADIUS = 3.5f;
constexpr float SHIELD_RADIUS = 27.0185f;
constexpr float SEEK_HALF_W = 240.0f;
constexpr float SEEK_HALF_H = 160.0f;

struct SpaceAnims
{
	int start, fly, hit;
	int shardFly, shardHit;
	int shieldStart, shieldFly, shieldDeflect, shieldHit, shieldRing;
	float hitTime, shardHitTime, shieldDeflectTime, shieldHitTime;
};

SpaceAnims s_anims;

bool deflectableEnemyShot(EnemyShotKind kind)
{
	switch (kind)
	{
		case SHOT_AIR_FLASH_HIGH:
		case SHOT_AIR_FLASH_LOW:
		case SHOT_WATER_BOSS_FLASH:
		case SHOT_WATER_BOSS_BUBBLE:
		case SHOT_WATER_BOSS_ROCK:
		case SHOT_SPACE_BOSS_FLASH:
		case SHOT_SPACE_BOSS_SPAWN_ELECT:
			return false;
		default:
			return true;
	}
}

bool hitsTerrain(float x, float y, float halfW, float halfH)
{
	if (!s_targetsEnabled)
		return s_demoSolid && s_demoSolid(x, y, fmaxf(halfW, halfH));
	return stageBoxSolid(x - halfW, y - halfH, x + halfW, y + halfH);
}

PlayerShot* spawnStandard(float x, float y, int direction, bool mirrored, bool counted)
{
	PlayerShot* shot = allocateShot();
	if (!shot)
		return nullptr;
	shot->kind = SHOT_SPACE;
	shot->weapon = WEAPON_SPACE;
	shot->damage = STANDARD_DAMAGE;
	shot->x = x + (mirrored ? -6.0f : 3.0f);
	shot->y = y + 2.0f;
	shot->vx = direction * STANDARD_SPEED;
	shot->vy = 0.0f;
	shot->flip = direction < 0;
	shot->hitW = STANDARD_HALF_W * 2.0f;
	shot->hitH = STANDARD_HALF_H * 2.0f;
	shot->life = STANDARD_LIFE;
	shot->delay = START_DELAY;
	shot->anim = shot->startAnim = s_anims.start;
	shot->flyAnim = s_anims.fly;
	shot->hitAnim = s_anims.hit;
	shot->counted = counted;
	audioPlaySfx(SFX_SPACE_BOSS_SHOT_5);
	return shot;
}

PlayerShot* spawnShieldCounter(float x, float y, float dx, float dy)
{
	PlayerShot* shot = allocateShotNextFrame();
	if (!shot)
		return nullptr;
	const float length = sqrtf(dx * dx + dy * dy);
	const float nx = length > 0.01f ? dx / length : 1.0f;
	const float ny = length > 0.01f ? dy / length : 0.0f;
	shot->kind = SHOT_SPACE;
	shot->weapon = WEAPON_SPACE;
	shot->damage = STANDARD_DAMAGE;
	shot->x = x;
	shot->y = y;
	shot->vx = nx * STANDARD_SPEED;
	shot->vy = ny * STANDARD_SPEED;
	shot->angle = atan2f(shot->vy, shot->vx);
	shot->flip = false;
	shot->hitW = STANDARD_HALF_W * 2.0f;
	shot->hitH = STANDARD_HALF_H * 2.0f;
	shot->life = STANDARD_LIFE;
	shot->delay = START_DELAY;
	shot->anim = shot->startAnim = s_anims.start;
	shot->flyAnim = s_anims.fly;
	shot->hitAnim = s_anims.hit;
	shot->counted = false;
	shot->iteration = 1; // Counter-shot from shield.
	audioPlaySfx(SFX_SPACE_BOSS_SHOT_5);
	return shot;
}

void spawnShards(const PlayerShot& parent, float x, float y)
{
	const int dirX = parent.flip ? 1 : (parent.vx < 0.0f ? 1 : -1);
	constexpr int dirs[2] = { 1, -1 };
	for (int dirY : dirs)
	{
		PlayerShot* shard = allocateShotNextFrame();
		if (!shard)
			return;
		shard->kind = SHOT_SPACE_SHARD;
		shard->weapon = WEAPON_SPACE;
		shard->damage = STANDARD_DAMAGE;
		shard->x = x;
		shard->y = y;
		shard->vx = dirX * SHARD_SPEED;
		shard->vy = dirY * SHARD_SPEED;
		shard->angle = atan2f(shard->vy, shard->vx);
		shard->hitW = shard->hitH = SHARD_RADIUS * 2.0f;
		shard->life = SHARD_LIFE;
		shard->flying = 1;
		shard->anim = shard->flyAnim = s_anims.shardFly;
		shard->hitAnim = s_anims.shardHit;
	}
}

void stopSpaceShot(PlayerShot& shot, float x, float y, bool split, float backoffX = 0.0f)
{
	shot.x = x;
	shot.y = y;
	if (split && shot.kind == SHOT_SPACE && !shot.spawnedNext)
	{
		shot.spawnedNext = true;
		spawnShards(shot, x + backoffX, y);
	}
	const float life = shot.kind == SHOT_SPACE_SHARD ? s_anims.shardHitTime : s_anims.hitTime;
	stopShot(&shot, x, life);
}

bool hitTarget(PlayerShot& shot, float endX, float endY, float halfW, float halfH)
{
	if (!s_targetsEnabled)
	{
		if (!s_demoTarget || !s_demoTarget(endX, endY, fmaxf(halfW, halfH)))
			return false;
		audioPlaySfx(SFX_ENEMY_HIT);
		stopSpaceShot(shot, endX, endY, shot.kind == SHOT_SPACE);
		return true;
	}

	const float xOffset = (shot.kind == SHOT_SPACE && !shot.iteration) ? 3.0f : 0.0f;
	BusterSweep sweep = {};
	sweep.fromX = shot.x + xOffset;
	sweep.toX = endX + xOffset;
	sweep.y = (shot.y + endY) * 0.5f;
	sweep.halfW = halfW;
	sweep.halfH = halfH + fabsf(endY - shot.y) * 0.5f;
	sweep.weapon = shot.weapon;
	sweep.shotKind = shot.kind;
	traceWeaponTargets(sweep);
	if (sweep.target == BUSTER_NO_TARGET)
		return false;

	const int bossDamage = sweep.target == BUSTER_AIR_BOSS ? WEAKNESS_BOSS_DAMAGE : BOSS_DAMAGE;
	const bool boss = hitWeaponTarget(shot, sweep, bossDamage, false);
	if (!sweep.armored)
		audioPlaySfx(boss ? SFX_BIG_HIT : SFX_ENEMY_HIT);
	const float dx = endX - shot.x;
	const float hitX = sweep.impactX - xOffset;
	const float fraction = fabsf(dx) > 0.001f ? fminf(1.0f, fmaxf(0.0f, (hitX - shot.x) / dx)) : 1.0f;
	const float hitY = shot.y + (endY - shot.y) * fraction;
	stopSpaceShot(shot, hitX, hitY, shot.kind == SHOT_SPACE && !sweep.armored);
	return true;
}

bool updateProjectile(PlayerShot& shot, float dt)
{
	const bool shard = shot.kind == SHOT_SPACE_SHARD;
	shot.life -= dt;
	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
	if (shot.hit)
		return shot.life > 0.0001f;
	if (shot.life <= 0.0001f)
	{
		if (shard)
		{
			stopSpaceShot(shot, shot.x, shot.y, false);
			return true;
		}
		return false;
	}
	if (!shot.flying)
	{
		shot.delay -= dt;
		if (shot.delay > 0.0f)
			return true;
		shot.flying = 1;
		shot.anim = shot.flyAnim;
		shot.frame = 0;
		shot.frameTimer = 0.0f;
	}

	const float dx = shot.vx * dt;
	const float dy = shot.vy * dt;
	const float nextX = shot.x + dx;
	const float nextY = shot.y + dy;
	if (s_targetsEnabled &&
	    (nextX < (float)cameraLeft() - 48.0f || nextX > (float)cameraRight() + 48.0f ||
	     nextY < (float)cameraTop() - 48.0f || nextY > (float)cameraBottom() + 48.0f))
		return false;

	const float halfW = shard ? SHARD_RADIUS : (shot.iteration ? 6.0f : STANDARD_HALF_W);
	const float halfH = shard ? SHARD_RADIUS : (shot.iteration ? 6.0f : STANDARD_HALF_H);
	const bool skipWall = shard && (SHARD_LIFE - shot.life) < SHARD_WALL_GRACE;
	const bool wall = !skipWall && hitsTerrain(nextX, nextY, halfW, halfH);
	float fraction = 1.0f;
	if (wall)
	{
		float blocked = 1.0f;
		fraction = 0.0f;
		for (int i = 0; i < 3; ++i)
		{
			const float mid = (fraction + blocked) * 0.5f;
			if (hitsTerrain(shot.x + dx * mid, shot.y + dy * mid, halfW, halfH))
				blocked = mid;
			else
				fraction = mid;
		}
	}
	const float endX = shot.x + dx * fraction;
	const float endY = shot.y + dy * fraction;
	if (hitTarget(shot, endX, endY, halfW, halfH))
		return true;
	shot.x = endX;
	shot.y = endY;
	if (wall)
	{
		audioPlaySfx(SFX_ENEMY_HIT);
		const float backoff = shot.vx > 0.0f ? -SHARD_WALL_BACKOFF : SHARD_WALL_BACKOFF;
		stopSpaceShot(shot, endX, endY, !shard, backoff);
	}
	return true;
}

void endShield(PlayerShot& shot)
{
	stopShot(&shot, shot.x, s_anims.shieldHitTime);
	shot.angle = 0.0f;
}

bool findCounterTarget(float x, float y, float& targetX, float& targetY)
{
	BusterHoming homing = { x, y, BUSTER_NO_TARGET, -1, INFINITY, 0.0f, 0.0f, false };
	BusterSweep search = {};
	search.fromX = x - SEEK_HALF_W;
	search.toX = x + SEEK_HALF_W;
	search.y = y;
	search.halfH = SEEK_HALF_H;
	search.homing = &homing;
	traceWeaponTargets(search);
	if (search.target == BUSTER_NO_TARGET)
		return false;
	targetX = homing.targetX;
	targetY = homing.targetY;
	return true;
}

void deflectEnemyShots(PlayerShot& shield, const Player& player)
{
	const float radiusSq = SHIELD_RADIUS * SHIELD_RADIUS;
	const int capacity = enemyShotsCapacity();
	for (int i = 0; i < capacity; ++i)
	{
		Shot& enemyShot = enemyShotAt(i);
		if (!enemyShot.active || enemyShot.hit || !deflectableEnemyShot(enemyShot.kind))
			continue;
		const float dx = enemyShot.x - shield.x;
		const float dy = enemyShot.y - shield.y;
		if (dx * dx + dy * dy > radiusSq)
			continue;

		const float sx = enemyShot.x;
		const float sy = enemyShot.y;
		const float evx = enemyShot.vx;
		const float evy = enemyShot.vy;
		enemyShot.active = false;

		if (shield.iteration < MAX_SHIELD_DEFLECTS)
		{
			++shield.iteration;
			float aimX = -evx;
			float aimY = -evy;
			float targetX, targetY;
			if (findCounterTarget(sx, sy, targetX, targetY))
			{
				aimX = targetX - sx;
				aimY = targetY - sy;
			}
			else if (fabsf(aimX) < 0.01f && fabsf(aimY) < 0.01f)
			{
				aimX = (float)player.facing;
				aimY = 0.0f;
			}
			spawnShieldCounter(sx, sy, aimX, aimY);
			audioPlaySfx(SFX_DEFLECT);
			shield.anim = s_anims.shieldDeflect;
			shield.frame = 0;
			shield.frameTimer = 0.0f;
			shield.targetVx = s_anims.shieldDeflectTime;
		}
		else
		{
			endShield(shield);
			return;
		}
	}
}

bool updateShield(PlayerShot& shot, const Player* player, float dt)
{
	shot.life -= dt;
	vfxAdvance(shot.anim, &shot.frame, &shot.frameTimer, dt);
	if (shot.hit)
	{
		if (shot.life <= 0.0001f)
		{
			audioPlaySfx(SFX_SPACE_SHIELD_END);
			return false;
		}
		return true;
	}
	if (shot.life <= 0.0001f)
	{
		endShield(shot);
		return true;
	}
	if (!shot.flying)
	{
		shot.delay -= dt;
		if (shot.delay > 0.0f)
			return true;
		shot.flying = 1;
		shot.anim = shot.flyAnim;
		shot.frame = 0;
		shot.frameTimer = 0.0f;
	}
	if (!player || player->hp <= 0 || !gameStateWeaponAvailable(WEAPON_SPACE))
	{
		endShield(shot);
		return true;
	}

	shot.x = player->x - PLAYER_GODOT_X_OFFSET + 20.0f;
	shot.y = player->y - 17.0f;
	shot.angle += SHIELD_RING_SPEED * dt;
	if (shot.anim == s_anims.shieldDeflect)
	{
		shot.targetVx -= dt;
		if (shot.targetVx <= 0.0f)
		{
			shot.anim = s_anims.shieldFly;
			shot.frame = 0;
			shot.frameTimer = 0.0f;
		}
	}
	shot.landTimer += dt;
	if (shot.landTimer >= SHIELD_AMMO_INTERVAL)
	{
		shot.landTimer -= SHIELD_AMMO_INTERVAL;
		if (!gameStateSpendWeaponAmmo(WEAPON_SPACE, AMMO_COST))
		{
			endShield(shot);
			return true;
		}
	}
	if (gameStateWeaponAmmo(WEAPON_SPACE) <= 0)
	{
		endShield(shot);
		return true;
	}
	deflectEnemyShots(shot, *player);
	return true;
}

void shootCharged(Player* player)
{
	if (gameStateWeaponAmmo(WEAPON_SPACE) <= 0)
		return;
	float x, y;
	int direction;
	shotOrigin(*player, x, y, direction);
	PlayerShot* shot = allocateShot();
	if (!shot)
		return;
	for (PlayerShot& other : s_shots)
		if (&other != shot && other.active && other.kind == SHOT_SPACE_SHIELD && !other.hit)
			endShield(other);

	const float startupX = (direction < 0 ? -14.0f : 20.0f) + (player->facing < 0 ? 11.0f : -11.0f) - 2.0f;
	shot->kind = SHOT_SPACE_SHIELD;
	shot->weapon = WEAPON_SPACE;
	shot->x = x + startupX;
	shot->y = y + (player->wallSliding ? -2.0f : 3.0f);
	shot->flip = direction < 0;
	shot->hitW = shot->hitH = SHIELD_RADIUS * 2.0f;
	shot->life = SHIELD_LIFE;
	shot->delay = START_DELAY;
	shot->anim = shot->startAnim = s_anims.shieldStart;
	shot->flyAnim = s_anims.shieldFly;
	shot->hitAnim = s_anims.shieldHit;
	shot->fallAnim = s_anims.shieldRing;
	audioPlaySfx(SFX_WATER_BOSS_DASH);
	cameraShake(0.8f);
	armShot(player, shot);
}

} // namespace

void spaceWeaponReset()
{
	s_anims.start = vfxFindAnim("spaceStart");
	s_anims.fly = vfxFindAnim("space");
	s_anims.hit = vfxFindAnim("spaceHit");
	s_anims.shardFly = vfxFindAnim("spaceShard");
	s_anims.shardHit = vfxFindAnim("spaceShardHit");
	s_anims.shieldStart = vfxFindAnim("spaceShieldStart");
	s_anims.shieldFly = vfxFindAnim("spaceShield");
	s_anims.shieldDeflect = vfxFindAnim("spaceShieldDeflect");
	s_anims.shieldHit = vfxFindAnim("spaceShieldHit");
	s_anims.shieldRing = vfxFindAnim("spaceShieldRing");
	s_anims.hitTime = vfxAnimLength(s_anims.hit);
	s_anims.shardHitTime = vfxAnimLength(s_anims.shardHit);
	s_anims.shieldDeflectTime = vfxAnimLength(s_anims.shieldDeflect);
	s_anims.shieldHitTime = vfxAnimLength(s_anims.shieldHit);
}

void spaceShoot(Player* player, const PlayerInput*, int charge)
{
	if (charge >= 2)
	{
		shootCharged(player);
		return;
	}
	if (s_specialCooldown > 0 || weaponsShotCount() >= weaponsShotLimit() ||
	    gameStateWeaponAmmo(WEAPON_SPACE) < AMMO_COST)
		return;
	float x, y;
	int direction;
	shotOrigin(*player, x, y, direction);
	if (PlayerShot* shot = spawnStandard(x, y, direction, player->facing < 0, true))
	{
		gameStateSpendWeaponAmmo(WEAPON_SPACE, AMMO_COST);
		s_specialCooldown = specialCooldownFrames();
		armShot(player, shot);
	}
}

bool spaceUpdateShot(PlayerShot& shot, const Player* player, float dt)
{
	if (shot.kind == SHOT_SPACE_SHIELD)
		return updateShield(shot, player, dt);
	return updateProjectile(shot, dt);
}

} // namespace weapons

void weaponsDemoSpaceShot(float x, float y)
{
	weapons::spawnStandard(x, y, 1, false, false);
}
