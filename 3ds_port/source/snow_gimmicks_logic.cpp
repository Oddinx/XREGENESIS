#include <math.h>

#include "audio.h"
#include "box_hit.h"
#include "camera.h"
#include "pickups.h"
#include "props.h"
#include "snow_gimmicks_data.h"
#include "snow_gimmicks.h"
#include "stage.h"
#include "weapons.h"

namespace snow { namespace gimmicks {
namespace {

constexpr collision::Rect ICE_CAST = { -25.445f, -12.75f, 25.445f, 11.58f };
constexpr collision::Rect PLATFORM_CAP = { -12.0f, 1.375f, 12.0f, 8.625f };
constexpr collision::Rect PLATFORM_BODY = { -8.0f, 9.0f, 8.0f, 55.0f };
constexpr collision::Rect BOX_BODY = { -24.0f, -24.0f, 24.0f, 22.0f };
constexpr int ICE_BREAKING_FRAME = 5; // the sprite only pauses before this frame
constexpr int ICE_GONE_FRAME = 7;
constexpr float SPIKE_SPEED = 270.0f, SPIKE_ACCEL = 0.4f, SPIKE_RAY = 169.0f;
constexpr float PLATFORM_SPEED = 260.0f;
constexpr float BOX_GRAVITY = 980.0f;
constexpr float SOUND_RANGE = 250.0f;
constexpr int SPIKE_SPARK_TICKS = 6, PLATFORM_FALL_TICKS = 48, PLATFORM_SMOKE_TICKS = 9;
constexpr int PILLAR_DAMAGED_HP = 8, PILLAR_DYING_TICKS = 78;
constexpr int PILLAR_SMOKE_A_TICKS = 20, PILLAR_SMOKE_B_TICKS = 53;
constexpr int BOX_EXPLOSION_TICKS = 12;

struct Piece { float x, y; int dir; };

const Piece ICE_PIECES[] = { {-7, 0, -1}, {-3, 0, -1}, {3, 0, 1}, {7, 0, 1}, {-3, 5, -1}, {7, 7, 1}, {-5, 5, -1} };
const Piece SPIKE_START[] = { {0, 3, 1}, {0, 8, -1}, {0, 10, 1} };
const Piece SPIKE_END[] = { {0, 4, 1}, {0, 0, -1}, {0, 4, 1}, {0, 0, -1}, {0, 4, -1} };
const Piece PILLAR_PIECES[] = { {0, -10, 1}, {0, -10, -1}, {0, -10, 1}, {0, -10, -1}, {0, -10, 1} };
const Piece PLATFORM_PIECES[] = { {-8, 10, 1}, {8, 10, -1}, {-4, 30, 1}, {4, 30, -1}, {0, 50, 1} };
// large_box.gd: x/y offsets of the six pieces, which of the five sprites each one uses.
const Piece BOX_PIECES[] = { {10, 5, 1}, {5, -10, -1}, {15, -15, 1}, {10, 0, -1}, {3, -20, 1}, {14, -5, -1} };
const int BOX_PIECE_SPRITE[] = { 0, 1, 2, 0, 4, 3 };

template <int N>
void spawnPieces(const Piece (&pieces)[N], const int* rects, float x, float y, float dx = 0.0f, float dy = 0.0f)
{
	for (int i = 0; i < N; ++i)
		vfxSpawnDebris(rects[i], x + pieces[i].x + dx, y + pieces[i].y + dy, pieces[i].dir,
		               DEBRIS_SNOW_GIMMICKS);
}

bool nearPlayer(const Player& player, float x, float y, float range)
{
	const float dx = player.x - x, dy = player.y - y;
	return dx * dx + dy * dy < range * range;
}

collision::Rect translated(const collision::Rect& bounds, float x, float y)
{
	return { bounds.left + x, bounds.top + y, bounds.right + x, bounds.bottom + y };
}

collision::Rect pixelBody(const collision::Rect& bounds, float x, float y)
{
	return { floorf(bounds.left + x), floorf(bounds.top + y), floorf(bounds.right + x),
	         floorf(bounds.bottom + y) };
}

// The first solid row at or below `from` under the span; the body's own slots are cleared by the caller.
int floorBelow(float left, float right, float from)
{
	int floor = STAGE_NO_ROW;
	for (int x = (int)left; x < (int)right; ++x)
	{
		const int row = worldColumnFloor(x, (int)from);
		if (row < floor)
			floor = row;
	}
	return floor;
}

void flashDown(int& flash)
{
	if (flash > 0)
		--flash;
}

void smokePuff(float x, float y)
{
	const u32 from = C2D_Color32(220, 235, 250, 200), to = C2D_Color32(220, 235, 250, 0);
	vfxSpawnParticle(x, y, randomRange(8.0f), -20.0f, 0.0f, 0.6f, from, to);
}

} // namespace

void chipParticles(float x, float y, bool dark)
{
	const u32 from = dark ? C2D_Color32(150, 200, 235, 255) : C2D_Color32(235, 248, 255, 255);
	const u32 to = C2D_Color32(180, 220, 245, 0);
	for (int i = 0; i < 3; ++i)
		vfxSpawnParticle(x + randomRange(14.0f), y + randomRange(4.0f), randomRange(40.0f),
		                 -50.0f - randomRange(30.0f), 120.0f, 0.5f, from, to);
}

void stepIce(Ice& ice, const Player& player)
{
	if (!ice.active)
		return;
	if (tooFar(ice.x, ice.y, player))
	{
		release(ice.spawn);
		state.solids[ICE_SOLID + (int)(&ice - state.ice)] = {};
		ice.active = false;
		return;
	}
	const bool touching = collision::overlap(collision::playerRect(player), translated(ICE_CAST, ice.x, ice.y));
	if (ice.anim.frame >= ICE_BREAKING_FRAME || touching)
		animAdvance(ice.anim, clips, steps);
	if (ice.anim.frame == ice.lastFrame)
		return;
	ice.lastFrame = ice.anim.frame;
	chipParticles(ice.x, ice.y - 10.0f, false);
	if (ice.anim.frame != ICE_GONE_FRAME)
		audioPlaySfx(SFX_ICE_BREAK2);
	else
		breakIce(ice);
}

void breakIce(Ice& ice)
{
	spawnPieces(ICE_PIECES, iceDebris, ice.x, ice.y);
	audioPlaySfx(SFX_ICE_BREAK);
	cameraShake(2.0f);
	state.solids[ICE_SOLID + (int)(&ice - state.ice)] = {};
	release(ice.spawn);
	ice.active = false;
}

void stepSpike(Spike& spike, const Player& player)
{
	if (!spike.active)
		return;
	flashDown(spike.flash);
	if (tooFar(spike.x, spike.y, player))
	{
		release(spike.spawn);
		spike.active = false;
		return;
	}
	if (!spike.falling)
	{
		const auto body = collision::playerRect(player);
		if (player.x - 7.0f < spike.x && player.x + 7.0f > spike.x && body.top < spike.y + SPIKE_RAY &&
		    body.bottom > spike.y)
		{
			spike.falling = true;
			spawnPieces(SPIKE_START, spikeDebris, spike.x, spike.y);
		}
		return;
	}
	spike.vy = spike.vy >= SPIKE_SPEED ? spike.vy + 8.0f / 60.0f
	                                   : spike.vy + (SPIKE_SPEED - spike.vy) * SPIKE_ACCEL;
	spike.y += spike.vy / 60.0f;
	if (++spike.spark >= SPIKE_SPARK_TICKS)
	{
		spike.spark = 0;
		chipParticles(spike.x, spike.y - 7.0f, true);
	}
}

void damageSpike(Spike& spike, int damage)
{
	spike.hp -= damage;
	spike.flash = FLASH_TICKS;
	if (spike.hp > 0)
	{
		audioPlaySfx(SFX_ENEMY_HIT);
		return;
	}
	breakSpike(spike);
}

void breakSpike(Spike& spike)
{
	spawnPieces(SPIKE_END, spikeDebris, spike.x, spike.y);
	if (state.player && nearPlayer(*state.player, spike.x, spike.y, SOUND_RANGE))
	{
		audioPlaySfx(SFX_ICE_BREAK2);
		cameraShake(1.0f);
	}
	release(spike.spawn);
	spike.active = false;
}

void stepPillar(Pillar& pillar, const Player& player)
{
	if (!pillar.active)
		return;
	const int slot = PILLAR_SOLID + (int)(&pillar - state.pillars);
	animAdvance(pillar.light, clips, steps);
	flashDown(pillar.flash);
	if (tooFar(pillar.x, pillar.y, player))
	{
		release(pillar.spawn);
		state.solids[slot] = {};
		pillar.active = false;
		return;
	}
	if (pillar.dying > 0)
	{
		if (pillar.cut.id == PILLAR_DAMAGED_SABER)
			animAdvance(pillar.cut, clips, steps);
		if (--pillar.dying == 0)
		{
			enemySpawnSceneExplosion(pillar.x, pillar.y);
			spawnPieces(PILLAR_PIECES, pillarDebris, pillar.x, pillar.y);
			pickupsTryDrop(pillar.x, pillar.y - 20.0f);
			release(pillar.spawn);
			pillar.active = false;
		}
		else if ((PILLAR_DYING_TICKS - pillar.dying) % ENEMY_DEATH_BURST_TICKS == 0)
			enemySpawnDeathBursts(pillar.x, pillar.y);
		return;
	}
	if (!pillar.damaged)
		return;
	if (++pillar.smokeA >= PILLAR_SMOKE_A_TICKS)
	{
		pillar.smokeA = 0;
		smokePuff(pillar.x - 5.0f, pillar.y - 10.0f);
	}
	if (++pillar.smokeB >= PILLAR_SMOKE_B_TICKS)
	{
		pillar.smokeB = 0;
		smokePuff(pillar.x + 7.0f, pillar.y - 40.0f);
	}
}

void damagePillar(Pillar& pillar, int damage)
{
	pillar.hp -= damage;
	pillar.flash = FLASH_TICKS;
	if (pillar.hp <= PILLAR_DAMAGED_HP && !pillar.damaged)
	{
		pillar.damaged = true;
		enemySpawnSceneExplosion(pillar.x, pillar.y - 23.0f);
	}
	if (pillar.hp > 0)
	{
		audioPlaySfx(SFX_ENEMY_HIT);
		return;
	}
	if (weaponsApplyingSaberHit())
		animPlay(pillar.cut, PILLAR_DAMAGED_SABER);
	pillar.dying = PILLAR_DYING_TICKS;
	state.solids[PILLAR_SOLID + (int)(&pillar - state.pillars)] = {};
	enemySpawnDeathBursts(pillar.x, pillar.y);
}

void stepPlatform(Platform& platform, const Player& player)
{
	if (!platform.active)
		return;
	const int slot = PLATFORM_SOLID + (int)(&platform - state.platforms) * 2;
	flashDown(platform.flash);
	if (tooFar(platform.x, platform.y, player))
	{
		release(platform.spawn);
		state.solids[slot] = state.solids[slot + 1] = {};
		platform.active = false;
		return;
	}
	if (!platform.broken || platform.landed)
		return;
	if (!platform.falling)
	{
		if (++platform.smoke >= PLATFORM_SMOKE_TICKS)
		{
			platform.smoke = 0;
			smokePuff(platform.x + randomRange(18.0f), platform.y + 4.0f + randomRange(10.0f));
		}
		platform.falling = ++platform.fallTimer >= PLATFORM_FALL_TICKS;
		return;
	}

	state.solids[slot] = state.solids[slot + 1] = {};
	platform.vy = platform.vy >= PLATFORM_SPEED ? platform.vy + 1.0f / 60.0f
	                                            : platform.vy + (PLATFORM_SPEED - platform.vy) * 0.4f;
	float nextY = platform.y + platform.vy / 60.0f;
	const float bottom = PLATFORM_BODY.bottom;
	const int floor = floorBelow(platform.x + PLATFORM_BODY.left, platform.x + PLATFORM_BODY.right,
	                             platform.y + bottom - 1.0f);
	if (nextY + bottom >= floor)
	{
		nextY = (float)floor - bottom;
		platform.landed = true;
		platform.vy = 0.0f;
	}
	platform.y = nextY;
	state.solids[slot] = pixelBody(PLATFORM_CAP, platform.x, platform.y);
	state.solids[slot + 1] = pixelBody(PLATFORM_BODY, platform.x, platform.y);
}

void damagePlatform(Platform& platform, int damage, WeaponId weapon)
{
	platform.hp -= weapon == WEAPON_FIRE ? damage * 2 : damage; // weakness_to_fire
	platform.flash = FLASH_TICKS;
	if (platform.hp > 0)
	{
		audioPlaySfx(SFX_ENEMY_HIT);
		return;
	}
	platform.broken = true;
	audioPlaySfx(SFX_ICE_BREAK2);
	cameraShake(3.0f);
	spawnPieces(PLATFORM_PIECES, platformDebris, platform.x, platform.y);
	for (int i = 0; i < 4; ++i)
		chipParticles(platform.x, platform.y + 10.0f + i * 10.0f, true);
}

void stepBox(Box& box)
{
	if (!box.active)
		return;
	flashDown(box.flash);
	if (box.hp > 0)
	{
		animAdvance(box.anim, clips, steps);
		const collision::Rect old = state.solids[BOX_SOLID];
		state.solids[BOX_SOLID] = {};
		box.vy = fminf(box.vy + BOX_GRAVITY / 60.0f, PLAYER_MAX_FALL_SPEED);
		float nextY = box.y + box.vy / 60.0f;
		const int floor = floorBelow(old.left, old.right, old.bottom - 1.0f);
		if (nextY + BOX_BODY.bottom >= floor)
		{
			nextY = (float)floor - BOX_BODY.bottom;
			box.vy = 0.0f;
		}
		box.y = nextY;
		state.solids[BOX_SOLID] = pixelBody(BOX_BODY, box.x, box.y);
		return;
	}
	if (box.explosion > 0 && --box.explosion == 0)
	{
		vfxSpawnExplosion(box.x - 15.0f, box.y + 30.0f, true);
		for (int i = 0; i < 6; ++i)
			vfxSpawnDebris(boxDebris[BOX_PIECE_SPRITE[i]], box.x + BOX_PIECES[i].x - 15.0f,
			               box.y + BOX_PIECES[i].y + 30.0f, BOX_PIECES[i].dir, DEBRIS_SNOW_GIMMICKS);
		pickupsTryDrop(box.x, box.y, true);
		box.active = false;
	}
}

void damageBox(Box& box, int damage)
{
	box.hp -= damage;
	startBoxHitFlash(box.flash);
	if (box.hp > 0)
	{
		audioPlaySfx(SFX_ENEMY_HIT);
		return;
	}
	state.solids[BOX_SOLID] = {};
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
	vfxSpawnExplosion(box.x - 5.0f, box.y + 5.0f, true);
	for (int i = 0; i < 6; ++i)
		vfxSpawnDebris(boxDebris[BOX_PIECE_SPRITE[i]], box.x + BOX_PIECES[i].x - 5.0f,
		               box.y + BOX_PIECES[i].y + 5.0f, BOX_PIECES[i].dir, DEBRIS_SNOW_GIMMICKS);
	box.explosion = BOX_EXPLOSION_TICKS;
}

} } // namespace snow::gimmicks
