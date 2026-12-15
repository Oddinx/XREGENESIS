#include "audio.h"
#include "props.h"
#include "snow_enemy_internal.h"

namespace snow { namespace enemies {
namespace {

constexpr int SHOT_DAMAGE = 3; // damage.gd minimum for Snow on normal
constexpr float SHOT_RADIUS = 3.0f;
constexpr float ICE_SPEED = 200.0f;
constexpr int ICE_LIFE = 72;
constexpr float RAVEN_SPEED = 140.0f;
constexpr float RAVEN_GRAVITY_TARGET = RAVEN_SPEED * 4.0f;
constexpr int RAVEN_LIFE = 120;

unsigned s_rng = 0x2545F491u;

float randRange(float lo, float hi)
{
	s_rng = s_rng * 1664525u + 1013904223u;
	return lo + (hi - lo) * (float)(s_rng >> 16) / 65535.0f;
}

bool inWall(const Shot& s)
{
	return worldBoxSolid(s.x - SHOT_RADIUS, s.y - SHOT_RADIUS, s.x + SHOT_RADIUS, s.y + SHOT_RADIUS);
}

bool touches(const Shot& s, const Player& player)
{
	return enemyOverlapsPlayer({ s.x, s.y, SHOT_RADIUS, SHOT_RADIUS }, player);
}

void updateIce(Shot& s, float dt)
{
	if (s.hit)
	{
		s.active = !advance(s.anim); // ice_shot.gd frees the shot when "hit" ends
		return;
	}
	s.vx += (s.targetVx - s.vx) * 0.8f;
	s.x += s.vx * dt;
	advance(s.anim);
	if (inWall(s))
	{
		s.hit = true;
		animPlay(s.anim, ICE_SHOT_HIT);
	}
}

void touchIce(Shot& s, Player* player)
{
	if (s.hit || !touches(s, *player))
		return;
	playerDamage(player, SHOT_DAMAGE, s.x);
	s.hit = true;
	animPlay(s.anim, ICE_SHOT_HIT);
}

void updateRaven(Shot& s, float dt)
{
	s.vy += (s.targetVy - s.vy) * dt;
	s.vx += (s.targetVx - s.vx) * dt * 4.0f;
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	advance(s.anim);
	if (inWall(s))
		s.active = false;
}

void touchRaven(Shot& s, Player* player)
{
	if (!touches(s, *player))
		return;
	playerDamage(player, SHOT_DAMAGE, s.x);
	s.active = false;
}

void drawShot(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawClip(s.anim, s.x + ox, s.y + oy, s.targetVx < 0.0f);
}

}

void setShotDefs(ShotDef (&defs)[SHOT_KIND_COUNT])
{
	defs[SHOT_ICE] = { 96.0f, updateIce, touchIce, drawShot, nullptr };
	defs[SHOT_FROST_RAVEN] = { 96.0f, updateRaven, touchRaven, drawShot, nullptr };
}

void spawnIceShot(float x, float y, int dir)
{
	if (enemyShotSpawn({ true, SHOT_ICE, false, x, y, 0.0f, 0.0f, dir * ICE_SPEED, 0.0f,
	                     ICE_LIFE, { ICE_SHOT, 0, 0 } }))
		audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
}

void spawnRavenShot(float x, float y, int dir)
{
	const float speed = RAVEN_SPEED + randRange(-90.0f, 10.0f);
	if (enemyShotSpawn({ true, SHOT_FROST_RAVEN, false, x, y, 0.0f, -200.0f, dir * speed,
	                     RAVEN_GRAVITY_TARGET, RAVEN_LIFE, { RAVEN_SHOT, 0, 0 } }))
		audioPlaySfx(SFX_ENEMY_SHOT_FIRED2);
}

} }
