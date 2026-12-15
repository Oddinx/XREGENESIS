#include "audio.h"
#include "props.h"
#include "swamp_enemy_internal.h"

namespace swamp { namespace enemies {
namespace {

constexpr int SHOT_DAMAGE = 3; // damage.gd minimum for Swamp on normal
constexpr int CANNON_BOLT_LIFE = 108;
constexpr int CANNON_GRAVITY_DELAY = 6;
constexpr float CANNON_GRAVITY = 241.0f;
constexpr float CANNON_BOLT_SPEED = -200.0f;
constexpr float HOPPER_SHOT_SPEED = 255.0f;
constexpr float DRIVER_BALL_SPEED = 13500.0f / 60.0f;
constexpr float TOMBORT_SHOT_SPEED = 145.0f;
constexpr float DRIVER_BALL_OFFSET = -4.0f;
constexpr float DRIVER_BALL_RADIUS = 6.0f;

bool touches(const Shot& s, const Player& player, float dx, float dy, float radius)
{
	return enemyOverlapsPlayer({ s.x + dx, s.y + dy, radius, radius }, player);
}

void updateBolt(Shot& s, float dt)
{
	if (s.hit)
	{
		advance(s.anim);
		s.active = s.anim.frame < 2; // hopper_shot.gd frees on frame 2 of "hit"
		return;
	}
	s.vx += (s.targetVx - s.vx) * 0.8f;
	s.vy += (s.targetVy - s.vy) * 0.8f;
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	advance(s.anim);
}

void touchHopper(Shot& s, Player* player)
{
	if (s.hit || !touches(s, *player, 0.0f, 0.0f, 3.0f))
		return;
	playerDamage(player, SHOT_DAMAGE, s.x);
	s.hit = true;
	animPlay(s.anim, HOPPER_BOLT_HIT);
}

void touchTombort(Shot& s, Player* player)
{
	if (touches(s, *player, 0.0f, 0.0f, 3.0f))
		playerDamage(player, SHOT_DAMAGE, s.x);
}

void drawBolt(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawClip(s.anim, s.x + ox, s.y + oy, s.kind == SHOT_HOPPER && s.targetVx > 0.0f);
}

void burstDriverBall(Shot& s)
{
	vfxSpawnExplosion(s.x - 6.0f, s.y + 23.0f, true);
	s.active = false;
}

void updateDriverBall(Shot& s, float dt)
{
	s.vx += (s.targetVx - s.vx) * 0.8f;
	const float cx = s.x + DRIVER_BALL_OFFSET + s.vx * dt;
	if (worldBoxSolid(cx - DRIVER_BALL_RADIUS, s.y - DRIVER_BALL_RADIUS,
	                  cx + DRIVER_BALL_RADIUS, s.y + DRIVER_BALL_RADIUS))
		burstDriverBall(s);
	else
		s.x += s.vx * dt;
}

void touchDriverBall(Shot& s, Player* player)
{
	if (touches(s, *player, DRIVER_BALL_OFFSET, 0.0f, DRIVER_BALL_RADIUS))
		playerDamage(player, SHOT_DAMAGE, s.x);
}

void drawDriverBall(const Shot& s, const C2D_Image*, float ox, float oy)
{
	const C2D_Image sprite = image(DRIVER_BALL_RECT);
	C2D_DrawImageAt(sprite, roundf(s.x + ox + DRIVER_BALL_OFFSET) - sprite.subtex->width * 0.5f,
	                roundf(s.y + oy) - sprite.subtex->height * 0.5f, 0.0f);
}

void updateCannonBolt(Shot& s, float dt)
{
	if (s.life <= CANNON_BOLT_LIFE - CANNON_GRAVITY_DELAY)
		s.vy += CANNON_GRAVITY * dt;
	s.y += s.vy * dt;
	advance(s.anim);
}

void touchCannonBolt(Shot& s, Player* player)
{
	if (!touches(s, *player, 0.0f, s.vy > 0.0f ? 4.0f : -3.0f, 7.0f))
		return;
	playerDamage(player, SHOT_DAMAGE, s.x);
	s.active = false;
}

void drawCannonBolt(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawClip(s.anim, s.x + ox, s.y + oy, false, nullptr, s.vy > 0.0f);
}

}

void setShotDefs(ShotDef (&defs)[SHOT_KIND_COUNT])
{
	defs[SHOT_HOPPER] = { 96.0f, updateBolt, touchHopper, drawBolt, nullptr };
	defs[SHOT_CANNON_DRIVER] = { 96.0f, updateDriverBall, touchDriverBall, drawDriverBall, burstDriverBall };
	defs[SHOT_GROUND_CANNON] = { 96.0f, updateCannonBolt, touchCannonBolt, drawCannonBolt, nullptr };
	defs[SHOT_TOMBORT] = { 96.0f, updateBolt, touchTombort, drawBolt, nullptr };
}

void spawnHopperBolt(float x, float y, int dir)
{
	if (enemyShotSpawn({ true, SHOT_HOPPER, false, x, y, 0.0f, 0.0f,
	                     dir * HOPPER_SHOT_SPEED, 0.0f, 60, { HOPPER_BOLT, 0, 0 } }))
		audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
}

void spawnDriverBall(float x, float y, int dir, bool bottomGun)
{
	if (enemyShotSpawn({ true, SHOT_CANNON_DRIVER, false, x, y, 0.0f, 0.0f,
	                     dir * DRIVER_BALL_SPEED, 0.0f, 60, {} }))
	{
		audioPlaySfx(bottomGun ? SFX_ENEMY_SHOT_FIRED3 : SFX_ENEMY_SHOT_FIRED2);
		smoke(x, y, dir > 0);
	}
}

void spawnCannonBolt(float x, float y)
{
	if (enemyShotSpawn({ true, SHOT_GROUND_CANNON, false, x, y, 0.0f, CANNON_BOLT_SPEED,
	                     0.0f, 0.0f, CANNON_BOLT_LIFE, { CANNON_BOLT, 0, 0 } }))
		audioPlaySfx(SFX_ENEMY_SMALL_SHOT);
}

void spawnTombortBolts(float x, float y, int dir)
{
	// Godot only keeps the steep and shallow bolts on normal.
	const bool steep = enemyShotSpawn({ true, SHOT_TOMBORT, false, x, y, 0.0f, 0.0f,
	                                    dir * TOMBORT_SHOT_SPEED, TOMBORT_SHOT_SPEED,
	                                    180, { TOMBORT_BOLT, 0, 0 } });
	const bool shallow = enemyShotSpawn({ true, SHOT_TOMBORT, false, x, y, 0.0f, 0.0f,
	                                      dir * TOMBORT_SHOT_SPEED, TOMBORT_SHOT_SPEED * 0.25f,
	                                      180, { TOMBORT_BOLT, 0, 0 } });
	if (steep || shallow)
		audioPlaySfx(SFX_ENEMY_SOUND2);
}

} }
