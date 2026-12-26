/* The weapon of Arson Vulpine: the standard fire shot and the charged fire shot.
 *
 * Everything here comes from the original game:
 *
 *   scripts/FX/Shots/standard_fire_shot_main.gd   the big fireball of the volley
 *   scripts/FX/Shots/standard_fire_shot.gd        the three small fireballs
 *   scripts/FX/Shots/charged_fire_shot.gd         the wall of pillars
 *   scripts/Player/shots.gd                       the volley, the energy and the cooldown
 *   scripts/game_manager.gd                       the damage and the energy scale
 *
 * The standard shot is a volley of four fireballs that all leave the barrel at once: one big
 * one that flies straight and three small ones that scatter and then ease back.  Holding UP or
 * DOWN tilts the whole volley.  The charged shot is a pillar of fire that drops to the floor
 * and then walks forward, leaving a new pillar every 0.18 s until fifteen of them burn.
 *
 * Nothing is allocated while the game runs: the shots live in the shared pool of weapons.cpp.
 */
#include <math.h>
#include <string.h>

#include "audio.h"
#include "camera.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"
#include "water.h"
#include "weapons.h"
#include "weapons_internal.h"

namespace weapons {

namespace {

/* GameManager.STANDARD_FIRE_SHOT_DAMAGE / CHARGED_FIRE_SHOT_DAMAGE on normal difficulty
 * (special_weapon_factor is 1.0 there). */
constexpr int FIRE_STANDARD_DAMAGE = 4;
constexpr int FIRE_CHARGED_DAMAGE = 8;

/* shots.gd: standard_fire_ammo_expense and charged_fire_ammo_expense are both -1. */
constexpr int FIRE_AMMO_COST = 1;

/* standard_fire_shot.gd: DEFAULT_SHOOT_SPEED, SPEED_VARIATION and ANGLE_SHOT_AMOUNT. */
constexpr float FIRE_SPEED = 500.0f;
constexpr float FIRE_SPEED_VARIATION = 50.0f;
constexpr float FIRE_ANGLE_SPEED = 100.0f;
/* standard_fire_shot_main.gd: shoot_speed of the big fireball. */
constexpr float FIRE_MAIN_SPEED = 310.0f;

/* The hit boxes: the capsule of the big fireball (radius 8, height 16) and the one of a small
 * fireball (radius 5, height 10), both turned sideways by the scene. */
constexpr float FIRE_MAIN_HIT_W = 16.0f;
constexpr float FIRE_MAIN_HIT_H = 16.0f;
constexpr float FIRE_HIT_W = 10.0f;
constexpr float FIRE_HIT_H = 10.0f;

/* standard_fire_shot.tscn: lifeOfShotTimer 2.0 s. */
constexpr float FIRE_LIFE = 2.0f;
/* The flash of the barrel before a fireball flies (initialShot, 0.8 + 0.4 frames at 64 fps). */
constexpr float FIRE_START_DELAY = 0.019f;

/* charged_fire_shot.gd: GRAVITY is a constant speed, not an acceleration, and the ray that
 * looks for the floor reaches eleven pixels below the pillar. */
constexpr float FIRE_PILLAR_FALL_SPEED = 200.0f;
constexpr float FIRE_PILLAR_FEET = 11.0f;
/* The hurt box of a pillar: 41.5 x 16.5 turned sideways, centred 9.25 px above its place. */
constexpr float FIRE_PILLAR_HIT_W = 16.5f;
constexpr float FIRE_PILLAR_HIT_H = 41.5f;
constexpr float FIRE_PILLAR_HIT_OFFSET_Y = -9.25f;
constexpr float FIRE_PILLAR_DRAW_OFFSET_Y = -13.0f;
/* The picture of the pillar sits thirteen pixels above its place (AnimatedSprite2D). */
constexpr float FIRE_PILLAR_NEXT_X = 21.0f;
constexpr float FIRE_PILLAR_NEXT_Y = -12.0f;
constexpr int FIRE_PILLAR_LAST_ITERATION = 14;
/* The "default" animation runs at 33 fps: the next pillar leaves at frame 4 and the pillar is
 * over at frame 17. */
constexpr float FIRE_PILLAR_NEXT_DELAY = 4.0f / 33.0f;
constexpr float FIRE_PILLAR_BURN_TIME = 17.0f / 33.0f;
/* charged_fire_shot.tscn: freeTimer 5.0 s. */
constexpr float FIRE_PILLAR_LIFE = 5.0f;

constexpr float FIRE_FLOOR_LIFE = 31.0f / 24.0f;
constexpr float FIRE_FLOOR_RAISE = 11.0f;

/* The pictures of the fire shots, the numbers are the names in the table of the animations of
 * the effects. */
struct FireAnims
{
	int start, fly, hit, fall;
};

FireAnims s_mainAnims = { -1, -1, -1, -1 };
FireAnims s_smallAnims = { -1, -1, -1, -1 };
FireAnims s_pillarAnims = { -1, -1, -1, -1 };
FireAnims s_smallUnderwater, s_pillarUnderwater;

void submergeFire(PlayerShot& shot)
{
	if (shot.underwater)
		return;
	shot.underwater = true;
	const bool pillar = shot.kind == SHOT_FIRE_CHARGED;
	const auto& anims = pillar ? s_pillarUnderwater : s_smallUnderwater;
	shot.flyAnim = anims.fly;
	shot.hitAnim = anims.hit;
	shot.fallAnim = anims.fall;
	shot.anim = pillar && !shot.grounded ? anims.fall : anims.fly;
	shot.frame = 0;
	shot.frameTimer = 0.0f;
}

void emitUnderwaterBubbles(const PlayerShot& shot)
{
	if (weaponsShotAgeTicks(shot) % 6 == 0)
		vfxSpawnParticle(shot.x, shot.y, 0.0f, -33.0f, 0.0f, 0.4f, 0, 0,
		                 VfxParticleStyle::WaterBubble, { 0.6f, 1.0f });
}

/* The GPUParticles2D of both fireballs: lifetime 0.3 s, an ellipse of 6.54 x 3.04 around the
 * ball, a slow drift up and a fade from orange to red.  The shared pool of effects is small, so
 * the 3DS keeps every second particle of the big ball and every fourth one of the small ones. */
constexpr float FIRE_TRAIL_LIFE = 0.3f;
constexpr float FIRE_TRAIL_RADIUS_X = 6.54f;
constexpr float FIRE_TRAIL_RADIUS_Y = 3.04f;
constexpr float FIRE_TRAIL_DRIFT = 20.77f;

/* A small deterministic generator, so the scatter of the volley does not need a global one. */
uint32_t s_random = 0x51ED270Bu;

float randomRange(float low, float high)
{
	s_random = s_random * 1664525u + 1013904223u;
	const float unit = (float)(s_random >> 8) / 16777216.0f;
	return low + (high - low) * unit;
}

bool outOfView(const PlayerShot& s)
{
	if (!s_targetsEnabled)
		return false;
	return s.x < (float)cameraLeft() - 48.0f || s.x > (float)cameraRight() + 48.0f ||
	       s.y < (float)cameraTop() - 64.0f || s.y > (float)cameraBottom() + 64.0f;
}

void muzzle(Player* p, float* x, float* y, int* travel)
{
	int dir = p->facing;
	int dx, dy, behind;

	if (dir == 0)
		dir = 1;
	*travel = p->wallSliding ? -dir : dir;
	muzzlePosition(p, &dx, &dy, &behind);
	*x = p->x + (float)((behind ? -dir : dir) * dx);
	*y = p->y + (float)dy;
}

/* One fireball of the volley.  main: the big one that flies straight. */
PlayerShot* spawnFireball(float x, float y, int travel, int shotType, bool main, bool counted, bool underwater)
{
	PlayerShot* s = allocateShot();
	if (!s)
		return nullptr;

	const FireAnims& anims = main ? s_mainAnims : s_smallAnims;
	s->kind = main ? SHOT_FIRE_MAIN : SHOT_FIRE;
	s->weapon = WEAPON_FIRE;
	s->damage = FIRE_STANDARD_DAMAGE;
	s->counted = counted;
	s->x = x;
	s->y = y;
	s->flip = travel < 0;
	s->direction = travel;
	s->startAnim = anims.start;
	s->flyAnim = anims.fly;
	s->hitAnim = anims.hit;
	s->fallAnim = anims.fall;
	s->anim = anims.start;
	s->frame = 0;
	s->frameTimer = 0.0f;
	s->delay = FIRE_START_DELAY;
	s->life = FIRE_LIFE;
	s->hitW = main ? FIRE_MAIN_HIT_W : FIRE_HIT_W;
	s->hitH = main ? FIRE_MAIN_HIT_H : FIRE_HIT_H;
	s->hitOffsetY = 0.0f;
	s->drawOffsetY = 0.0f;
	s->targetVx = (float)travel * (main ? FIRE_MAIN_SPEED :
	                                FIRE_SPEED + randomRange(-FIRE_SPEED_VARIATION,
	                                                         FIRE_SPEED_VARIATION));
	s->targetVy = (float)shotType * FIRE_ANGLE_SPEED;
	/* The big fireball leaves at its speed.  The small ones leave BACKWARDS (velocity.x is
	 * -initial_shoot_speed in standard_fire_shot.gd), scatter vertically and the lerp to the
	 * shoot speed carries them forward behind the big one. */
	s->vx = main ? s->targetVx :
	              -(float)travel * (FIRE_SPEED + randomRange(-FIRE_SPEED_VARIATION * 2.0f,
	                                                        FIRE_SPEED_VARIATION * 2.0f));
	s->vy = main ? 0.0f : randomRange(-FIRE_SPEED / 4.0f, FIRE_SPEED / 4.0f);
	if (underwater)
	{
		submergeFire(*s);
		s->anim = s->startAnim;
	}
	return s;
}

/* One pillar of the wall of the charged fire shot. */
PlayerShot* spawnPillar(float x, float y, int direction, int iteration, bool counted, bool underwater)
{
	PlayerShot* s = allocateShotNextFrame();
	if (!s)
		return nullptr;

	s->kind = SHOT_FIRE_CHARGED;
	s->weapon = WEAPON_FIRE;
	s->damage = FIRE_CHARGED_DAMAGE;
	s->counted = counted;
	s->pierces = true;
	s->x = x;
	s->y = y;
	s->flip = direction < 0;
	s->direction = direction;
	s->iteration = iteration;
	s->startAnim = s_pillarAnims.start;
	s->flyAnim = s_pillarAnims.fly;
	s->fallAnim = s_pillarAnims.fall;
	s->hitAnim = s_pillarAnims.hit;
	s->anim = s_pillarAnims.fall;
	s->frame = 0;
	s->frameTimer = 0.0f;
	s->life = FIRE_PILLAR_LIFE;
	s->hitW = FIRE_PILLAR_HIT_W;
	s->hitH = FIRE_PILLAR_HIT_H;
	s->hitOffsetY = FIRE_PILLAR_HIT_OFFSET_Y;
	s->drawOffsetY = FIRE_PILLAR_DRAW_OFFSET_Y;
	if (underwater)
		submergeFire(*s);
	s->vy = FIRE_PILLAR_FALL_SPEED;
	s->flying = 1;
	return s;
}

void emitTrail(PlayerShot& s)
{
	const int every = s.kind == SHOT_FIRE_MAIN ? 2 : 4;
	if (s.iteration++ % every)
		return;
	const float angle = randomRange(0.0f, 6.2831853f);
	const float radius = sqrtf(randomRange(0.0f, 1.0f));
	const float px = s.x + cosf(angle) * radius * FIRE_TRAIL_RADIUS_X;
	const float py = s.y + sinf(angle) * radius * FIRE_TRAIL_RADIUS_Y;
	vfxSpawnParticle(px, py, randomRange(-4.0f, 4.0f), -randomRange(0.0f, FIRE_TRAIL_DRIFT),
	                 0.0f, FIRE_TRAIL_LIFE, C2D_Color32(255, 160, 0, 190),
	                 C2D_Color32(229, 51, 12, 0));
}

/* One step of a fireball.  False when the shot is over. */
bool updateFireball(PlayerShot& s, float dt)
{
	if (s.delay > 0.0f)
	{
		/* The fireball waits in the barrel while the flash of the barrel is shown. */
		s.delay -= dt;
		if (s.delay > 0.0f)
		{
			vfxAdvance(s.anim, &s.frame, &s.frameTimer, dt);
			return true;
		}
		s.delay = 0.0f;
		s.flying = 1;
		s.anim = s.flyAnim;
		s.frame = 0;
		s.frameTimer = 0.0f;
	}
	else
	{
		s.flying = 1;
		s.anim = s.flyAnim;
		/* lerp(velocity.x, shoot_speed, delta * 3) and lerp(velocity.y, target, 0.1). */
		s.vx += (s.targetVx - s.vx) * (dt * 3.0f);
		s.vy += (s.targetVy - s.vy) * 0.1f;
	}

	const float fromX = s.x;
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	if (s.kind != SHOT_FIRE_MAIN && !s.underwater && water::containsPoint(s.x, s.y))
		submergeFire(s);
	vfxAdvance(s.anim, &s.frame, &s.frameTimer, dt);
	if (s.underwater)
		emitUnderwaterBubbles(s);
	else
		emitTrail(s);

	if (outOfView(s))
		return false;
	/* The ground turns the fireball into the flame that burns there for 32 frames of
	 * hitFloor, eleven pixels higher (_on_area_2d_body_entered). */
	if (worldSolidPixel((int)floorf(s.x), (int)floorf(s.y)))
	{
		stopShot(&s, s.x, s.underwater ? vfxAnimLength(s.hitAnim) : FIRE_FLOOR_LIFE);
		s.y -= FIRE_FLOOR_RAISE;
		if (!s.underwater)
			s.anim = s.fallAnim;
		return true;
	}
	/* A fireball stops where it hits; stopShot() leaves it showing the flash of the hit until
	 * its life runs out. */
	hitTargets(s, fromX, s.x);
	return true;
}

/* One step of a pillar of the wall.  False when the shot is over. */
bool updatePillar(PlayerShot& s, float dt)
{
	if (!s.underwater && water::containsPoint(s.x, s.y))
		submergeFire(s);
	if (s.underwater)
		emitUnderwaterBubbles(s);
	if (!s.grounded)
	{
		const float next = s.y + FIRE_PILLAR_FALL_SPEED * dt;
		const int column = (int)floorf(s.x);
		const int first = (int)floorf(s.y + FIRE_PILLAR_FEET);
		const int last = (int)floorf(next + FIRE_PILLAR_FEET);
		if (worldColumnSolid(column, first, last + 1))
		{
			s.y = (float)worldColumnFloor(column, first) - FIRE_PILLAR_FEET;
			s.vy = 0.0f;
			s.grounded = true;
			s.landTimer = 0.0f;
			s.anim = s.flyAnim;
			s.frame = 0;
			s.frameTimer = 0.0f;
		}
		else
		{
			s.y = next;
			if (s.anim != s.fallAnim)
			{
				s.anim = s.fallAnim;
				s.frame = 0;
				s.frameTimer = 0.0f;
			}
		}
		s.flying = 1;
	}
	else
	{
		s.landTimer += dt;
		if (!s.spawnedNext && s.landTimer >= FIRE_PILLAR_NEXT_DELAY)
		{
			s.spawnedNext = true;
			if (s.iteration < FIRE_PILLAR_LAST_ITERATION)
				spawnPillar(s.x + FIRE_PILLAR_NEXT_X * (float)s.direction,
				            s.y + FIRE_PILLAR_NEXT_Y, s.direction, s.iteration + 1, false, s.underwater);
		}
		if (s.landTimer >= FIRE_PILLAR_BURN_TIME)
			return false;
	}

	vfxAdvance(s.anim, &s.frame, &s.frameTimer, dt);
	if (outOfView(s))
		return false;
	/* The pillar burns through whatever it touches and goes on. */
	hitTargets(s, s.x, s.x);
	return true;
}

} // namespace

void fireReset()
{
	s_mainAnims = { vfxFindAnim("fireMainStart"), vfxFindAnim("fireMain"),
	                 vfxFindAnim("fireMainHit"), vfxFindAnim("fireMainFloor") };
	s_smallAnims = { vfxFindAnim("fireStart"), vfxFindAnim("fire"),
	                 vfxFindAnim("fireHit"), vfxFindAnim("fireFloor") };
	s_pillarAnims = { vfxFindAnim("firePillarStart"), vfxFindAnim("firePillar"),
	                  vfxFindAnim("firePillarHit"), vfxFindAnim("firePillarFall") };
	s_smallUnderwater = { s_smallAnims.start, vfxFindAnim("fireUnderwater"), vfxFindAnim("fireHitUnderwater"), -1 };
	s_pillarUnderwater = { s_pillarAnims.start, vfxFindAnim("firePillarUnderwater"), s_pillarAnims.hit,
	                       vfxFindAnim("firePillarFallUnderwater") };
}

static bool fireShootStandard(Player* p, const PlayerInput* input)
{
	if (gameState.currentWeapon != WEAPON_FIRE || s_specialCooldown > 0)
		return false;
	if (gameStateWeaponAmmo(WEAPON_FIRE) <= 0 || weaponsShotCount() >= weaponsShotLimit())
		return false;

	int shotType = 0;
	if (input)
	{
		if (input->upHeld)
			shotType = -1;
		else if (input->downHeld)
			shotType = 1;
	}

	float x, y;
	int travel;
	muzzle(p, &x, &y, &travel);
	PlayerShot* main = fireSpawnVolley(x, y, travel, shotType, water::contact().submerged != nullptr);
	if (!main)
		return false;

	s_specialCooldown = specialCooldownFrames();
	gameStateSpendWeaponAmmo(WEAPON_FIRE, FIRE_AMMO_COST);
	audioPlaySfx(SFX_FIRE3);
	armShot(p, main);
	return true;
}

PlayerShot* fireSpawnVolley(float x, float y, int travel, int shotType, bool underwater)
{
	/* shots.gd: one big fireball and three small ones, only the last of which holds a place of
	 * the three shots that may be on the screen. */
	PlayerShot* first = underwater ? nullptr : spawnFireball(x, y, travel, shotType, true, false, false);
	PlayerShot* last = first;
	for (int i = 0; i < 3; ++i)
	{
		PlayerShot* shot = spawnFireball(x, y, travel, shotType, false, false, underwater);
		if (!shot)
			break;
		if (!first)
			first = shot;
		last = shot;
	}
	if (last)
		last->counted = true;
	return first;
}

static bool fireShootCharged(Player* p)
{
	if (gameState.currentWeapon != WEAPON_FIRE)
		return false;
	if (gameStateWeaponAmmo(WEAPON_FIRE) <= 0 || weaponsShotCount() >= weaponsShotLimit())
		return false;

	float x, y;
	int travel;
	muzzle(p, &x, &y, &travel);

	/* charged_fire_shot.gd: the first pillar starts a little above the barrel. */
	PlayerShot* pillar = spawnPillar(x + (travel > 0 ? 6.0f : -2.0f), y - 22.0f, travel, 0, true,
	                                water::contact().submerged != nullptr);
	if (!pillar)
		return false;

	gameStateSpendWeaponAmmo(WEAPON_FIRE, FIRE_AMMO_COST);
	audioPlaySfx(SFX_FIRE3);
	armShot(p, pillar);
	return true;
}

void fireShoot(Player* p, const PlayerInput* input, int charge)
{
	if (charge == 2)
		fireShootCharged(p);
	else
		fireShootStandard(p, charge == 0 ? input : nullptr);
}

bool fireCanCharge()
{
	return (gameState.upgradesUnlocked & UPGRADE_HELMET) != 0;
}

bool fireUpdateShot(PlayerShot& s, const Player*, float dt)
{
	s.life -= dt;
	if (s.life <= 0.0f)
		return false;

	if (s.hit)
	{
		/* The fireball shows the flash of the hit until its life is over. */
		vfxAdvance(s.anim, &s.frame, &s.frameTimer, dt);
		return true;
	}

	return s.kind == SHOT_FIRE_CHARGED ? updatePillar(s, dt) : updateFireball(s, dt);
}

} // namespace weapons
