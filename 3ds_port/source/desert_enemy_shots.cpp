#include <math.h>

#include "audio.h"
#include "camera.h"
#include "desert_enemy_internal.h"
#include "gameplay_anims.h"
#include "props.h"

namespace desert { namespace enemies {
namespace {

constexpr int HUNTER_DAMAGE = 3;
constexpr int MISSILE_DAMAGE = 3;
constexpr int HOPPER_DAMAGE = 3;
constexpr int HOPPER_BOLT_LIFE_TICKS = 60; // hopper_shot.tscn Timer, 1 s
constexpr float HOPPER_BOLT_SPEED = 255.0f;
constexpr float HOPPER_BOLT_RADIUS = 3.0f;
constexpr int TURN_CANNON_DAMAGE = 3;
constexpr int ASPIS_DAMAGE = 3;
// The instance in aspis_shot.tscn overrides the script defaults.
constexpr float ASPIS_SHOT_SPEED = 110.0f;
constexpr float ASPIS_SHOT_AMPLITUDE = 120.0f;
constexpr float ASPIS_SHOT_FREQUENCY = 3.0f;
constexpr float ASPIS_SHOT_ROTATION_SPEED = 9.0f;
constexpr float ASPIS_SHOT_Y_RESPONSE = 10.0f;
constexpr float ASPIS_ORB_RADIUS = 4.1231055f;
constexpr int ASPIS_SHOT_LIFE_TICKS = 180;
constexpr int ASPIS_HIT_EMPTY_FRAME = 4;
constexpr float SHOT_STEP_TIME = 1.0f / 60.0f;

struct AspisOrb { float x, y; int animOffsetTicks; };

// Damage areas are one pixel left of their sprites in the shot scene.
constexpr AspisOrb ASPIS_ORBS[] = {
	{ 0.0f, -15.0f, 1 }, { 0.0f, 15.0f, 4 }, { 15.0f, 0.0f, 0 }, { -15.0f, 0.0f, 4 },
};

void accelerate(Shot& s, float dt)
{
	s.vx += (s.targetVx - s.vx) * 0.8f;
	s.vy += (s.targetVy - s.vy) * 0.8f;
	s.x += s.vx * dt;
	s.y += s.vy * dt;
}

void updateHunter(Shot& s, float dt)
{
	if (animAdvance(s.anim, gameplayAnims, gameplaySteps))
	{
		s.active = false;
		return;
	}
	if (s.anim.id == HUNTER_SHOT)
		accelerate(s, dt);
}

void touchHunter(Shot& s, Player* player)
{
	if (s.anim.id == HUNTER_SHOT && enemyOverlapsPlayer({ s.x, s.y, 3.0f, 3.0f }, *player))
	{
		playerDamage(player, HUNTER_DAMAGE, s.x);
		animPlay(s.anim, HUNTER_SHOT_HIT);
	}
}

void drawHunter(const Shot& s, const C2D_Image* images, float ox, float oy)
{
	const GameplayStep& step = gameplaySteps[gameplayAnims[s.anim.id].start + s.anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = images[step.rect];
	C2D_DrawImageAt(sprite, roundf(s.x + ox) + (step.centerX2 - sprite.subtex->width) * 0.5f,
	                roundf(s.y + oy) + (step.centerY2 - sprite.subtex->height) * 0.5f, 0.0f);
}

void explodeMissile(const Shot& s)
{
	if (s.targetVy >= 0.0f)
		vfxSpawnExplosion(s.x, s.y + 17.0f);
}

void expireMissile(Shot& s)
{
	if (enemyNearView(s.x, s.y, 24.0f))
		explodeMissile(s);
}

void updateMissile(Shot& s, float dt)
{
	accelerate(s, dt);
	const bool vertical = s.targetVy != 0.0f;
	const float halfW = vertical ? 2.0f : 9.0f;
	const float halfH = vertical ? 9.0f : 2.0f;
	if (worldBoxSolid(s.x - halfW, s.y - halfH, s.x + halfW, s.y + halfH))
	{
		explodeMissile(s);
		s.active = false;
	}
}

void touchMissile(Shot& s, Player* player)
{
	const bool vertical = s.targetVy != 0.0f;
	if (!enemyOverlapsPlayer({ s.x, s.y, vertical ? 2.0f : 9.0f, vertical ? 9.0f : 2.0f }, *player))
		return;
	playerDamage(player, MISSILE_DAMAGE, s.x);
	explodeMissile(s);
	s.active = false;
}

void drawMissile(const Shot& s, const C2D_Image*, float ox, float oy)
{
	if (!enemyNearView(s.x, s.y, 16.0f))
		return;
	const float angle = s.targetVy > 0.0f ? -1.5707963f : s.targetVy < 0.0f ? 1.5707963f : 0.0f;
	drawRect(STORMER_MISSILE_RECT, s.x + ox, s.y + oy, false, nullptr, angle);
}

void updateHopper(Shot& s, float dt)
{
	if (s.hit)
	{
		advance(s.anim);
		s.active = s.anim.frame < 2; // hopper_shot.gd frees on the empty hit frame
		return;
	}
	accelerate(s, dt);
	advance(s.anim);
}

void touchHopper(Shot& s, Player* player)
{
	if (!s.hit && enemyOverlapsPlayer({ s.x, s.y, HOPPER_BOLT_RADIUS, HOPPER_BOLT_RADIUS }, *player))
	{
		playerDamage(player, HOPPER_DAMAGE, s.x);
		s.hit = true;
		animPlay(s.anim, HOPPER_BOLT_HIT);
	}
}

void updateTurnCannon(Shot& s, float dt)
{
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	if (worldBoxSolid(s.x - 4.0f, s.y - 4.0f, s.x + 4.0f, s.y + 4.0f))
		s.active = false;
}

void touchTurnCannon(Shot& s, Player* player)
{
	if (enemyOverlapsPlayer({ s.x, s.y, 4.0f, 4.0f }, *player))
	{
		playerDamage(player, TURN_CANNON_DAMAGE, s.x);
		s.active = false;
	}
}

void drawTurnCannon(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawRect(TURN_CANNON_SHOT_RECT, s.x + ox, s.y + oy);
}

void updateAspis(Shot& s, float dt)
{
	if (s.hit)
	{
		advance(s.anim);
		s.active = s.anim.frame < ASPIS_HIT_EMPTY_FRAME;
		return;
	}
	const float t = (++s.motionTicks) * SHOT_STEP_TIME;
	const float targetY = s.targetVy + ASPIS_SHOT_AMPLITUDE * sinf(t * ASPIS_SHOT_FREQUENCY);
	s.vy = (targetY - s.y) * ASPIS_SHOT_Y_RESPONSE;
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	advance(s.anim);
}

float aspisShotAngle(const Shot& s)
{
	return s.motionTicks * SHOT_STEP_TIME * ASPIS_SHOT_ROTATION_SPEED;
}

void touchAspis(Shot& s, Player* player)
{
	if (s.hit)
		return;
	const float angle = aspisShotAngle(s);
	const float c = cosf(angle), sn = sinf(angle);
	for (const AspisOrb& orb : ASPIS_ORBS)
	{
		const float x = s.x + orb.x * c - orb.y * sn;
		const float y = s.y + orb.x * sn + orb.y * c;
		const float dx = fmaxf(0.0f, fabsf(player->x - x) - PLAYER_HITBOX_WIDTH * 0.5f);
		const float dy = fmaxf(0.0f, fabsf(player->y - PLAYER_HITBOX_HEIGHT * 0.5f - y) - PLAYER_HITBOX_HEIGHT * 0.5f);
		if (dx * dx + dy * dy <= ASPIS_ORB_RADIUS * ASPIS_ORB_RADIUS)
		{
			playerDamage(player, ASPIS_DAMAGE, x);
			s.hit = true;
			animPlay(s.anim, ASPIS_BOLT_HIT);
			return;
		}
	}
}

void drawAspis(const Shot& s, const C2D_Image*, float ox, float oy)
{
	if (!enemyNearView(s.x, s.y, 26.0f))
		return;
	const float angle = aspisShotAngle(s);
	const float c = cosf(angle), sn = sinf(angle);
	for (const AspisOrb& orb : ASPIS_ORBS)
	{
		SpriteAnim anim = s.anim;
		if (!s.hit)
			animAdvance(anim, clips, steps, orb.animOffsetTicks);
		const float spriteX = orb.x + 1.0f;
		const float x = s.x + spriteX * c - orb.y * sn;
		const float y = s.y + spriteX * sn + orb.y * c;
		drawClip(anim, x + ox, y + oy, false, nullptr, angle);
	}
}

void drawHopper(const Shot& s, const C2D_Image*, float ox, float oy)
{
	if (enemyNearView(s.x, s.y, 16.0f))
		drawClip(s.anim, s.x + ox, s.y + oy, s.targetVx > 0.0f, nullptr, 0.0f, terrainBrightness());
}

} // namespace

void setShotDefs(ShotDef* shots)
{
	shots[SHOT_HUNTER] = { ENEMY_SPAWN_MARGIN, updateHunter, touchHunter, drawHunter, nullptr };
	shots[SHOT_CITY_STORMER_MISSILE] = { 272.0f, updateMissile, touchMissile, drawMissile, expireMissile };
	shots[SHOT_HOPPER] = { INFINITY, updateHopper, touchHopper, drawHopper, nullptr };
	shots[SHOT_TURN_CANNON] = { ENEMY_SPAWN_MARGIN, updateTurnCannon, touchTurnCannon, drawTurnCannon, nullptr };
	shots[SHOT_ASPIS] = { INFINITY, updateAspis, touchAspis, drawAspis, nullptr };
}

void spawnHopperBolt(float x, float y, int dir)
{
	if (!enemyNearView(x, y, ENEMY_SPAWN_MARGIN))
		return;
	if (enemyShotSpawn({ true, SHOT_HOPPER, false, x, y, 0.0f, 0.0f, dir * HOPPER_BOLT_SPEED, 0.0f,
	                    HOPPER_BOLT_LIFE_TICKS, { HOPPER_BOLT, 0, 0 }, 0 }))
		audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
}

void spawnTurnCannonShot(float x, float y, float vx, float vy)
{
	if (!enemyNearView(x, y, ENEMY_SPAWN_MARGIN))
		return;
	enemyShotSpawn({ true, SHOT_TURN_CANNON, false, x, y, vx, vy, 0.0f, 0.0f, 72, {}, 0 });
	audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
}

void spawnAspisShot(float x, float y, int dir)
{
	if (!enemyShotSpawn({ true, SHOT_ASPIS, false, x, y, dir * ASPIS_SHOT_SPEED, 0.0f, 0.0f, y,
	                     ASPIS_SHOT_LIFE_TICKS, { ASPIS_BOLT, 0, 0 }, 0 }))
		return;
	audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
	if (enemyNearView(x, y, 0.0f))
		cameraShake(2.0f);
}

} }
