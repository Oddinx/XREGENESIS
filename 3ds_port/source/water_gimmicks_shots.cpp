#include "water_gimmicks_internal.h"

#include <cmath>

#include "audio.h"
#include "camera.h"
#include "stage.h"
#include "water_progression.h"

namespace water { namespace gimmicks {
namespace {

constexpr float BOMB_RADIUS = 6, BOLT_RADIUS = 3;
constexpr float BOMB_GRAVITY = 700, BOMB_MAX_FALL = 500, BOMB_WATER_FALL = 30, BOMB_LAUNCH_Y = -200;
constexpr int BOMB_LAUNCH_TICKS = 12;
constexpr float BOLT_SPEED = 240, BOLT_Y = -1;
constexpr int BOLT_LIFE = 180, BOMB_LIFE = 1800;
constexpr int CONTACT_DAMAGE = 3;
// sound_manager.tscn heavyMachine1SFX and the default SFX bus from game_manager.gd.
constexpr float BOMB_SOUND_RANGE = 800.0f, BOMB_SOUND_ATTENUATION = 3.24901f;
constexpr float SHIP_MONO_GAIN = 0.39716412f; // Stereo downmix with the SFX bus at -2 dB.
static_assert(FIRST_BOMB + MAX_WATER_ENEMY_SHOTS <= DESERT_SHOT_HIT_WORDS * 32,
              "Water targets must fit the projectile hit mask");

Point s_player;
Point s_bombSoundPos;
SfxId s_bombSound = SFX_COUNT;
ShotDef s_shotDefs[SHOT_KIND_COUNT];

collision::Rect projectileBox(float x, float y, float radius)
{
	return { x - radius, y - radius, x + radius, y + radius };
}

void updateBomb(Shot& shot, float dt)
{
	if (shot.motionTicks > 0)
	{
		--shot.motionTicks;
		shot.vy = BOMB_LAUNCH_Y;
	}
	else if (shot.hit)
		shot.vy = BOMB_WATER_FALL;
	else if (shot.vy < BOMB_MAX_FALL)
		shot.vy += BOMB_GRAVITY * dt;
	const float x = shot.x + shot.vx * dt, y = shot.y + shot.vy * dt;
	const auto body = projectileBox(x, y, BOMB_RADIUS);
	if (stageBoxSolid(body.left, body.top, body.right, body.bottom))
	{
		detonateBomb(shot);
		return;
	}
	for (const auto& zone : waterZones)
		if (collision::overlap(body, zone.surface))
		{
			if (!shot.hit)
				shot.vx = shot.vy = 0;
			shot.hit = true;
			break;
		}
	shot.x = x;
	shot.y = y;
	animAdvance(shot.anim, anims, animSteps);
}

void touchBomb(Shot& shot, Player* player)
{
	if (!collision::playerBodyOverlaps(*player, projectileBox(shot.x, shot.y, BOMB_RADIUS)))
		return;
	// Godot uses X's facing when ship_bomb has no directional damage source.
	playerDamage(player, CONTACT_DAMAGE, player->x);
	detonateBomb(shot);
}

void updateBolt(Shot& shot, float dt)
{
	if (shot.hit)
	{
		if (animAdvance(shot.anim, anims, animSteps))
			shot.active = false;
		return;
	}
	shot.vx += 0.8f * (shot.targetVx - shot.vx);
	const float x = shot.x + shot.vx * dt;
	const auto body = projectileBox(x, shot.y + BOLT_Y, BOLT_RADIUS);
	if (stageBoxSolid(body.left, body.top, body.right, body.bottom))
	{
		shot.hit = true;
		animPlay(shot.anim, BOLT_IMPACT);
		return;
	}
	shot.x = x;
	animAdvance(shot.anim, anims, animSteps);
}

void touchBolt(Shot& shot, Player* player)
{
	if (!shot.hit && collision::playerBodyOverlaps(*player, projectileBox(shot.x, shot.y + BOLT_Y, BOLT_RADIUS)))
		playerDamage(player, CONTACT_DAMAGE, 99999);
}

void drawShot(const Shot& shot, const C2D_Image*, float ox, float oy)
{
	const float angle = shot.kind == SHOT_WATER_RIDER && shot.targetVx < 0 ? 3.14159265f : 0.0f;
	drawAnim(shot.anim, shot.x + ox, shot.y + oy, angle);
}

} // namespace

void bindShots()
{
	// Both ships can keep launching while older bombs cross the deep water.
	enemyShotsReset(MAX_WATER_ENEMY_SHOTS);
	s_bombSound = SFX_COUNT;
	s_shotDefs[SHOT_WATER_BOMB] = { 1024, updateBomb, touchBomb, drawShot, nullptr };
	s_shotDefs[SHOT_WATER_RIDER] = { 400, updateBolt, touchBolt, drawShot, nullptr };
}

void launchBomb(Point pos, int type)
{
	constexpr int MIN_X[] = { -70, -40, -90 }, MAX_X[] = { -50, -20, -15 };
	constexpr SfxId SOUNDS[] = { SFX_WATER_BOMB_HIGH, SFX_WATER_BOMB_LOW, SFX_HEAVY_MACHINE };
	Shot shot{};
	shot.kind = SHOT_WATER_BOMB;
	shot.x = pos.x;
	shot.y = pos.y;
	shot.vx = randomBetween(MIN_X[type], MAX_X[type]);
	shot.motionTicks = BOMB_LAUNCH_TICKS;
	shot.life = BOMB_LIFE;
	shot.anim.id = BOMB_IDLE;
	if (enemyShotSpawn(shot))
	{
		// Godot's single heavyMachine1SFX emitter takes the last launch's position.
		s_bombSound = SOUNDS[type];
		s_bombSoundPos = pos;
	}
}

float shipSoundGain(Point pos, float maxDistance, float attenuation)
{
	const Camera& listener = *cameraGet();
	const float dx = pos.x - listener.x, dy = pos.y - listener.y;
	const float distanceSquared = dx * dx + dy * dy;
	if (distanceSquared >= maxDistance * maxDistance)
		return 0.0f;
	return SHIP_MONO_GAIN * std::pow(1.0f - std::sqrt(distanceSquared) / maxDistance, attenuation);
}

bool launchBolt(Point pos, int direction)
{
	const float dx = pos.x - s_player.x, dy = pos.y - s_player.y;
	if (dx * dx + dy * dy > 400 * 400)
		return false;
	Shot shot{};
	shot.kind = SHOT_WATER_RIDER;
	shot.x = pos.x;
	shot.y = pos.y;
	shot.targetVx = direction * BOLT_SPEED;
	shot.life = BOLT_LIFE;
	shot.anim.id = BOLT_IDLE;
	return enemyShotSpawn(shot);
}

void detonateBomb(Shot& shot)
{
	shot.active = false;
	const float dx = shot.x - s_player.x, dy = shot.y - s_player.y;
	if (dx * dx + dy * dy < 230 * 230)
		spawnExplosion(shot.x, shot.y + 25, false);
}

void traceBombs(BusterSweep& sweep)
{
	for (int i = 0; i < MAX_WATER_ENEMY_SHOTS; ++i)
	{
		const Shot& shot = enemyShotAt(i);
		if (!shot.active || shot.kind != SHOT_WATER_BOMB)
			continue;
		const auto b = projectileBox(shot.x, shot.y, BOMB_RADIUS);
		sweep.test(b.left, b.top, b.right, b.bottom, BUSTER_WATER_GIMMICK, FIRST_BOMB + i, false);
	}
}

void updateShots(const Player* player, float dt, int)
{
	s_player = { player->x - WATER_PLAYER_ORIGIN_X, player->y };
	if (s_bombSound != SFX_COUNT)
	{
		audioPlaySfxAtVolume(s_bombSound, shipSoundGain(s_bombSoundPos, BOMB_SOUND_RANGE, BOMB_SOUND_ATTENUATION));
		s_bombSound = SFX_COUNT;
	}
	enemyShotsUpdate(s_shotDefs, dt);
}

void touchShots(Player* player)
{
	enemyShotsTouch(s_shotDefs, player);
}

void drawShots(float ox, float oy)
{
	enemyShotsDraw(s_shotDefs, nullptr, ox, oy);
}

} }
