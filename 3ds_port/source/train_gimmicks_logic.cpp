#include "train_gimmicks.h"

#include <algorithm>
#include <math.h>

#include "audio.h"
#include "box_hit.h"
#include "camera.h"
#include "game_state.h"
#include "pickups.h"
#include "props.h"
#include "stage.h"
#include "train_gimmicks_internal.h"
#include "train_progression.h"

namespace train { namespace gimmicks {

Body bodies[BODIES];
Cannister cannisters[CANNISTERS];
Platform platforms[PLATFORMS];
int tick;

namespace {

using Rect = collision::Rect;

constexpr float STEP = 1.0f / 60.0f;
constexpr float MARGIN = 128.0f;
constexpr int CANNISTER_HP = 24, CANNISTER_FLASH = 6, CANNISTER_STEP = 3;
constexpr int CAR_FLASH_TICKS = 18;
constexpr int EXPLOSION_TICKS = 12, PLATFORM_FUSE = 6;
constexpr float PLATFORM_ACCEL = 50.0f, FAN_BRAKE = 0.004f;
// enemyDieSmallSFX in sound_manager.tscn, the sample used by SFX_ENEMY_EXPLOSION.
constexpr float EXPLOSION_SOUND_RANGE = 442.0f;
constexpr float EXPLOSION_SOUND_ATTENUATION = 0.46651652f;

struct Spec { Rect body, hurt; int hp; float gravity, maxFall; };
constexpr Spec SPECS[] = {
	{ { -16, -16, 16, 16 }, { -15.5f, -18, 16, 15.5f }, 4, 980, 600 },
	{ { -23, -21, 23.5f, 22 }, { -22, -24, 22, 23 }, 8, 980, 600 },
	{ { -35, -9, 35, 18 }, { -19, -14, 33, 16 }, 6, 700, 500 },
};
constexpr Rect CANNISTER_BODY = { -8, -48, 8, 48 };
constexpr Rect PLATFORM_BODY = { -37, -1.5f, 39, 15.5f };
constexpr Rect PLATFORM_DETECTOR = { -26.4f, -25.5f, 26.4f, 23.5f };
constexpr Rect PLATFORM_HAZARD = { -18, -1.5f, 22, 15.5f };

Rect s_solids[BODIES + CANNISTERS + PLATFORMS];
int s_bodyOrder[BODIES];

Rect translated(const Rect& r, Point p)
{
	return { r.left + p.x, r.top + p.y, r.right + p.x, r.bottom + p.y };
}

Rect pixelBody(const Rect& r, Point p)
{
	const Rect b = translated(r, p);
	return { floorf(b.left), floorf(b.top), floorf(b.right), floorf(b.bottom) };
}

Rect pixelCeil(const Rect& r, Point p)
{
	const Rect b = translated(r, p);
	return { ceilf(b.left), ceilf(b.top), ceilf(b.right), ceilf(b.bottom) };
}

Point bodySpawn(int i)
{
	return i < BOXES ? boxSpawns[i] : i < BOXES + LARGES ? largeBoxSpawns[i - BOXES] : carSpawns[i - BOXES - LARGES];
}

bool inside(const Rect& area, Point p)
{
	return p.x >= area.left && p.x <= area.right && p.y >= area.top && p.y <= area.bottom;
}

void explode(Point pos, float dx, float dy)
{
	const float x = pos.x + dx, y = pos.y + dy;
	vfxSpawnLitEnemyExplosion(x, y, true);

	// EnemyExplosion shifts its origin up 30 px before playing the sound.
	const Camera& listener = *cameraGet();
	const float soundDx = x - listener.x, soundDy = y - 30.0f - listener.y;
	const float distanceSquared = soundDx * soundDx + soundDy * soundDy;
	if (distanceSquared >= EXPLOSION_SOUND_RANGE * EXPLOSION_SOUND_RANGE)
		return;
	const float distance = sqrtf(distanceSquared);
	const float gain = powf(1.0f - distance / EXPLOSION_SOUND_RANGE, EXPLOSION_SOUND_ATTENUATION);
	audioPlaySfxAtVolume(SFX_ENEMY_EXPLOSION, gain);
}

void debris(int rect, Point pos, float dx, float dy, int dir)
{
	vfxSpawnDebris(rect, pos.x + dx, pos.y + dy, dir, DEBRIS_TRAIN_GIMMICKS);
}

// create_broken_parts() of box.gd and large_box.gd.
void boxParts(const int* rects, const int* order, Point pos, float px, float py)
{
	constexpr Point OFFSETS[] = { {10, 5}, {5, -10}, {15, -15}, {10, 0}, {3, -20}, {14, -5} };
	for (int i = 0; i < 6; ++i)
		debris(rects[order[i]], pos, OFFSETS[i].x + px, OFFSETS[i].y + py, i % 2 ? -1 : 1);
}

constexpr int BOX_ORDER[] = { 0, 1, 2, 3, 4, 5 };
constexpr int LARGE_ORDER[] = { 0, 1, 2, 0, 4, 3 };

void carParts(Point pos)
{
	constexpr struct { float x, y; int dir, part; } PARTS[] = {
		{ -12, 11, -1, 0 }, { 30, 10, 1, 0 }, { 2, 0, -1, 1 }, { 28, 1, 1, 2 }, { 6, 13, 1, 3 }, { -30, 8, -1, 4 },
	};
	for (const auto& p : PARTS)
		debris(carDebris[p.part], pos, p.x, p.y, p.dir);
}

void cannisterParts(Point pos)
{
	constexpr struct { float x, y; int dir, part; } PARTS[] = {
		{ 5, -35, 1, 1 }, { 0, 20, 1, 0 }, { -4, -10, -1, 1 }, { 4, 0, 1, 3 }, { 0, -10, -1, 2 }, { 2, 20, 1, 2 }, { 5, 35, -1, 1 },
	};
	for (const auto& p : PARTS)
		debris(cannisterDebris[p.part], pos, p.x, p.y, p.dir);
}

void finishBody(int i)
{
	Body& b = bodies[i];
	const int kind = kindOf(i);
	explode(b.pos, -15, 30);
	if (kind == BOX)
		boxParts(boxDebris, BOX_ORDER, b.pos, -15, 30);
	else if (kind == LARGE)
		boxParts(largeDebris, LARGE_ORDER, b.pos, -15, 30);
	else
		carParts(b.pos);
	pickupsTryDrop(b.pos.x, b.pos.y, true);
	b.gone = true;
	s_solids[i] = {};
}

void killBody(int i)
{
	Body& b = bodies[i];
	b.dying = true;
	const int kind = kindOf(i);
	if (kind == BOX)
	{
		finishBody(i);
		return;
	}
	explode(b.pos, -5, 5);
	if (kind == LARGE)
		boxParts(largeDebris, LARGE_ORDER, b.pos, -5, 5);
	b.phase = 1;
	b.timer = EXPLOSION_TICKS;
}

void stepDying(int i)
{
	Body& b = bodies[i];
	if (!b.dying || --b.timer > 0)
		return;
	if (kindOf(i) == LARGE)
	{
		finishBody(i);
		return;
	}
	// truck.gd: ExplosionTimer1 -> 2 -> 3, 0.2 s apart.
	if (b.phase == 1)
		explode(b.pos, -8, 35);
	else if (b.phase == 2)
		explode(b.pos, 15, 15);
	else
	{
		finishBody(i);
		return;
	}
	++b.phase;
	b.timer = EXPLOSION_TICKS;
}

int floorUnder(const Rect& prev, int solvedCount)
{
	int floor = STAGE_NO_ROW;
	// Only lower bodies have moved this frame. Use their top even if an
	// authored box starts a few pixels inside its support.
	for (int i = 0; i < solvedCount; ++i)
	{
		const Rect& support = s_solids[s_bodyOrder[i]];
		if (support.top < support.bottom && support.top > prev.top && support.bottom > prev.bottom &&
		    support.left < prev.right && support.right > prev.left && support.top < floor)
			floor = (int)support.top;
	}
	for (int x = (int)prev.left; x < (int)prev.right; ++x)
	{
		const int row = worldColumnFloor(x, (int)prev.bottom);
		if (row < floor)
			floor = row;
	}
	return floor;
}

void carSmoke(Body& b)
{
	if (b.smoke > 0)
	{
		--b.smoke;
		return;
	}
	const u32 from = C2D_Color32(110, 110, 110, 190), to = C2D_Color32(80, 80, 80, 0);
	if (b.hp <= 2)
	{
		vfxSpawnParticle(b.pos.x, b.pos.y + 5, 0, -25, 0, 0.7f, from, to);
		vfxSpawnParticle(b.pos.x - 28, b.pos.y + 22, 0, -25, 0, 0.7f, from, to);
		b.smoke = 30;
	}
	else if (b.hp < 6 && b.hp >= 3)
	{
		vfxSpawnParticle(b.pos.x - 10, b.pos.y + 8, 0, -20, 0, 0.6f, from, to);
		b.smoke = 30;
	}
}

void stepBody(int i, int solvedCount, const Rect& vicinity, bool all)
{
	Body& b = bodies[i];
	if (b.gone)
		return;
	const Spec& spec = SPECS[kindOf(i)];
	if (b.flash > 0)
		--b.flash;
	stepDying(i);
	if (b.gone)
		return;
	Rect& solid = s_solids[i];
	if (kindOf(i) == CAR && b.dying)
	{
		solid = {};
		return;
	}
	// Enemies can spawn outside the physics vicinity and still need the
	// last settled rectangle as a floor.
	if (!all && !inside(vicinity, b.pos))
		return;
	const Rect previous = pixelBody(spec.body, b.pos);
	b.vy = fminf(b.vy + spec.gravity * STEP, spec.maxFall);
	float nextY = b.pos.y + b.vy * STEP;
	const int floor = floorUnder(previous, solvedCount);
	if (nextY + spec.body.bottom >= floor)
	{
		nextY = (float)floor - spec.body.bottom;
		b.vy = 0.0f;
	}
	b.pos.y = nextY;
	if (kindOf(i) == CAR)
		carSmoke(b);
	solid = pixelBody(spec.body, b.pos);
}

void startCannister(int i)
{
	Cannister& c = cannisters[i];
	c.hp = 0;
	c.dying = true;
	c.flash = CANNISTER_FLASH;
	explode(cannisterSpawns[i], 0, 60);
	c.timer = CANNISTER_STEP;
}

void blowNeighbors(int i)
{
	for (int j = 0; j < CANNISTERS; ++j)
	{
		const Cannister& n = cannisters[j];
		const float dx = cannisterSpawns[j].x - cannisterSpawns[i].x;
		if (j != i && fabsf(cannisterSpawns[j].y - cannisterSpawns[i].y) < 1.0f && fabsf(dx) <= 16.5f &&
		    !n.dying && !n.gone && n.count < 2)
			startCannister(j);
	}
}

void stepCannister(int i)
{
	Cannister& c = cannisters[i];
	if (c.gone)
		return;
	if (c.flash > 0)
		--c.flash;
	if (!c.dying || --c.timer > 0)
		return;
	const Point pos = cannisterSpawns[i];
	c.timer = CANNISTER_STEP;
	switch (++c.count)
	{
		case 1: explode(pos, 0, 40); break;
		case 2:
			explode(pos, 0, 20);
			c.hidden = true;
			cannisterParts(pos);
			s_solids[BODIES + i] = {};
			break;
		case 3: explode(pos, 0, 0); break;
		case 4:
			explode(pos, 0, -20);
			blowNeighbors(i);
			break;
		default:
			explode(pos, 0, -40);
			c.gone = true;
			break;
	}
}

void carry(Player& player, const Rect& old, const Rect& now)
{
	const Rect body = collision::playerRect(player);
	if (player.hp <= 0 || player.ladder || body.right <= now.left || body.left >= now.right)
		return;
	if (player.onGround && fabsf(player.y - old.top) < 1.5f)
	{
		player.y = now.top;
		player.vy = 0.0f;
	}
}

void stepPlatform(int i, Player& player)
{
	Platform& p = platforms[i];
	if (p.gone)
		return;
	p.fanPhase += p.fanSpeed * 15.0f * STEP;
	const Rect old = pixelCeil(PLATFORM_BODY, p.pos);
	if (p.dying)
	{
		if (--p.timer <= 0)
		{
			explode(p.pos, 0, 0);
			for (int k = 0; k < 5; ++k)
				debris(platformDebris[k], p.pos, 0, 0, k % 2 ? -1 : 1);
			p.gone = true;
			s_solids[BODIES + CANNISTERS + i] = {};
		}
		return;
	}
	if (!p.falling && player.hp > 0 &&
	    collision::overlap(collision::playerRect(player), translated(PLATFORM_DETECTOR, p.pos)))
		p.falling = true;
	if (p.falling)
	{
		p.pos.y += p.fall * STEP;
		p.fall += PLATFORM_ACCEL * STEP;
		p.fanSpeed = fmaxf(0.0f, p.fanSpeed - FAN_BRAKE);
		carry(player, old, pixelCeil(PLATFORM_BODY, p.pos));
	}
	const Rect hazard = translated(PLATFORM_HAZARD, p.pos);
	for (const WorldRect& kill : trainKillRects)
		if (hazard.left < kill.right && hazard.right > kill.left && hazard.top < kill.bottom && hazard.bottom > kill.top)
		{
			p.dying = true;
			p.timer = PLATFORM_FUSE;
			break;
		}
}

void refreshFixedSolids(const Rect& vicinity, bool all)
{
	for (int i = 0; i < CANNISTERS; ++i)
	{
		const Cannister& c = cannisters[i];
		const Point pos = cannisterSpawns[i];
		s_solids[BODIES + i] = !c.gone && c.count < 2 && (all || inside(vicinity, pos))
		                           ? pixelBody(CANNISTER_BODY, pos) : Rect{};
	}
	for (int i = 0; i < PLATFORMS; ++i)
	{
		const Platform& p = platforms[i];
		s_solids[BODIES + CANNISTERS + i] =
			!p.gone && !p.dying && (all || inside(vicinity, p.pos)) ? pixelCeil(PLATFORM_BODY, p.pos) : Rect{};
	}
}

Rect vicinityOf(const Player& player)
{
	const Rect body = collision::playerRect(player);
	return { fminf(body.left, (float)cameraLeft()) - MARGIN, fminf(body.top, (float)cameraTop()) - MARGIN,
	         fmaxf(body.right, (float)cameraRight()) + MARGIN, fmaxf(body.bottom, (float)cameraBottom()) + MARGIN };
}

constexpr int FIXED_SOLID_COUNT = CANNISTERS + PLATFORMS;

void stepAll(Player& player, const Rect& vicinity, bool all)
{
	++tick;
	for (int i = 0; i < PLATFORMS; ++i)
		stepPlatform(i, player);
	for (int i = 0; i < CANNISTERS; ++i)
		stepCannister(i);
	refreshFixedSolids(vicinity, all);
	// Query tiles and fixed supports through the world. Bodies provide
	// their top surfaces in bottom-to-top order instead.
	worldBindStageSolids(s_solids + BODIES, FIXED_SOLID_COUNT);
	for (int i = 0; i < BODIES; ++i)
		stepBody(s_bodyOrder[i], i, vicinity, all);
	worldBindStageSolids(s_solids, BODIES + FIXED_SOLID_COUNT);
}

} // namespace

Rect hurtBox(int body)
{
	return translated(SPECS[kindOf(body)].hurt, bodies[body].pos);
}

void reset(const Player& player)
{
	for (int i = 0; i < BODIES; ++i)
	{
		bodies[i] = { bodySpawn(i), 0.0f, SPECS[kindOf(i)].hp, 0, 0, 0, 0, false, false };
		s_bodyOrder[i] = i;
	}
	// These bodies only move along Y, so vertically stacked neighbors
	// keep their authored bottom-to-top order.
	std::sort(s_bodyOrder, s_bodyOrder + BODIES, [](int a, int b) {
		return bodies[a].pos.y + SPECS[kindOf(a)].body.bottom >
		       bodies[b].pos.y + SPECS[kindOf(b)].body.bottom;
	});
	for (Cannister& c : cannisters)
		c = { CANNISTER_HP, 0, 0, 0, false, false, false };
	for (int i = 0; i < PLATFORMS; ++i)
		platforms[i] = { platformSpawns[i], 0.0f, 1.0f, 0.0f, 0, false, false, false };
	tick = 0;
	for (Rect& solid : s_solids)
		solid = {};
	// The authored bodies settle on the floor before the first frame.
	Player settle = player;
	settle.hp = 0;
	const Rect vicinity = vicinityOf(player);
	for (int i = 0; i < 90; ++i)
		stepAll(settle, vicinity, true);
	for (int i = 0; i < PLATFORMS; ++i)
	{
		platforms[i].fanPhase = 0.0f;
		platforms[i].fanSpeed = 1.0f;
	}
	tick = 0;
	refreshFixedSolids(vicinity, false);
}

void update(Player& player, bool worldFrozen)
{
	if (!loaded() || worldFrozen)
		return;
	stepAll(player, vicinityOf(player), false);
}

void damagePlayer(Player* player)
{
	if (!loaded() || player->hp <= 0)
		return;
	Rect body = collision::playerRect(*player);
	body = { body.left + 2, body.top + 2, body.right - 2, body.bottom - 2 };
	for (int i = 0; i < PLATFORMS; ++i)
	{
		const Platform& p = platforms[i];
		if (p.falling && !p.gone && collision::overlap(body, pixelCeil(PLATFORM_BODY, p.pos)) &&
		    body.top < pixelCeil(PLATFORM_BODY, p.pos).bottom - 4 && body.bottom > pixelCeil(PLATFORM_BODY, p.pos).bottom)
		{
			playerKill(player, p.pos.x);
			return;
		}
	}
}

void dropPlatforms()
{
	for (Platform& p : platforms)
		p.falling = true;
}

void trace(BusterSweep& sweep)
{
	if (!loaded())
		return;
	const float left = fminf(sweep.fromX, sweep.toX) - sweep.halfW - 64.0f;
	const float right = fmaxf(sweep.fromX, sweep.toX) + sweep.halfW + 64.0f;
	for (int t = 0; t < TARGETS; ++t)
	{
		if (sweep.desertHits && (sweep.desertHits[t / 32] & (1u << (t % 32))))
			continue;
		Rect hurt;
		bool armor = false;
		if (t >= CANNISTER_TARGET && t < CAR_TARGET)
		{
			const int c = t - CANNISTER_TARGET;
			if (cannisters[c].hp <= 0)
				continue;
			hurt = translated(CANNISTER_BODY, cannisterSpawns[c]);
			armor = sweep.weapon != WEAPON_FIRE;
		}
		else
		{
			const int b = t >= CAR_TARGET ? t - CANNISTERS : t;
			if (bodies[b].hp <= 0 || bodies[b].gone)
				continue;
			hurt = hurtBox(b);
		}
		if (hurt.right < left || hurt.left > right)
			continue;
		sweep.test(hurt.left, hurt.top, hurt.right, hurt.bottom, BUSTER_TRAIN_GIMMICK, t, armor);
	}
}

int hp(int index)
{
	if (index >= CANNISTER_TARGET && index < CAR_TARGET)
		return cannisters[index - CANNISTER_TARGET].hp;
	return bodies[index >= CAR_TARGET ? index - CANNISTERS : index].hp;
}

bool hit(int index, int damage, WeaponId weapon)
{
	if (index >= CANNISTER_TARGET && index < CAR_TARGET)
	{
		Cannister& c = cannisters[index - CANNISTER_TARGET];
		if (c.dying || weapon != WEAPON_FIRE)
			return false;
		c.hp -= damage;
		if (c.hp <= 0)
			startCannister(index - CANNISTER_TARGET);
		else
		{
			c.flash = CANNISTER_FLASH;
			audioPlaySfx(SFX_ENEMY_HIT);
		}
		return false;
	}
	const int i = index >= CAR_TARGET ? index - CANNISTERS : index;
	Body& b = bodies[i];
	if (b.dying || b.hp <= 0)
		return false;
	b.hp -= damage;
	const bool car = kindOf(i) == CAR;
	if (!car)
		startBoxHitFlash(b.flash);
	if (b.hp <= 0)
		killBody(i);
	else
	{
		if (car)
			b.flash = CAR_FLASH_TICKS;
		audioPlaySfx(SFX_ENEMY_HIT);
	}
	return false;
}

} } // namespace train::gimmicks
