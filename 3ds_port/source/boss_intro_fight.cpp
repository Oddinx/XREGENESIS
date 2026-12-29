/* Intro boss fight logic: guns, shots, trucks, the dying sequence and the phase tick. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "achievements.h"
#include "audio.h"
#include "boss_intro.h"
#include "boss_intro_data.h"
#include "boss_intro_internal.h"
#include "camera.h"
#include "collision_rect.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

namespace introboss {

float randomBetween(float low, float high)
{
	s_random = s_random * 1664525u + 1013904223u;
	return low + (high - low) * (float)(s_random >> 16) / 65535.0f;
}

int randomInt(int low, int high)
{
	s_random = s_random * 1664525u + 1013904223u;
	return low + (int)((s_random >> 16) % (unsigned)(high - low + 1));
}

bool advance(Playback& anim, IntroBossAnim id)
{
	const IntroBossClip& clip = introBossClips[id];
	if (++anim.ticks < introBossFrames[clip.start + anim.frame].ticks)
		return false;
	anim.ticks = 0;
	if (anim.frame + 1 < clip.count)
		++anim.frame;
	else if (clip.loop)
		anim.frame = 0;
	return true;
}

float groundRow()
{
	float best = (float)STAGE_NO_ROW;
	const int start = (int)floorf(s_b.y) - 4;
	const int columns[] = { (int)floorf(s_b.x) - 20, (int)floorf(s_b.x) + 30, (int)floorf(s_b.x) + 75 };
	for (int column : columns)
	{
		const int row = worldColumnFloor(column, start);
		if (row != STAGE_NO_ROW && (float)row < best)
			best = (float)row;
	}
	return best;
}

void smokePuff(float x, float y)
{
	vfxSpawn(s_smoke, x, y, 0.0f, -10.0f, randomInt(0, 1), 0.4f);
}

void explode(float x, float y)
{
	vfxSpawnExplosion(x, y, false);
	audioPlaySfx(SFX_ENEMY_EXPLOSION);
}

void debris(int rect, float x, float y, int dir)
{
	vfxSpawnDebris(rect, x, y, dir, DEBRIS_INTRO_BOSS);
}

void gunParts(float x, float y)
{
	debris(IB_DEBRIS_GUN, x, y, -1);
	debris(IB_DEBRIS_PART1, x + 10.0f, y - 10.0f, 1);
	debris(IB_DEBRIS_PART2, x + 5.0f, y - 30.0f, -1);
	debris(IB_DEBRIS_PART3, x + 15.0f, y + 10.0f, 1);
	debris(IB_DEBRIS_PART4, x, y + 5.0f, -1);
}

void killGun(int index)
{
	s_b.gunDead[index] = true;
	s_b.gun[index] = {};
	const float gx = s_b.x - 90.0f, gy = s_b.y + (index == 0 ? -10.0f : -40.0f);
	explode(gx, gy);
	audioPlaySfx(SFX_BIG_HIT);
	gunParts(gx, gy);
}

void spawnSmallShot(int index)
{
	for (Shot& shot : s_shots)
	{
		if (shot.life > 0)
			continue;
		shot = { SHOT_LIFE, s_b.x + (index == 0 ? -101.0f : -93.0f), s_b.y + (index == 0 ? -19.0f : -51.0f) };
		cameraShake(1.0f);
		audioPlaySfx(SFX_VILE_SHOT);
		return;
	}
}

void spawnBigShot()
{
	for (BigShot& shot : s_big)
	{
		if (shot.life > 0)
			continue;
		shot = { BIG_LIFE, 0, 0, false, s_b.x - 28.0f, s_b.y - 184.0f, 0.0f, 0.0f, {} };
		audioPlaySfx(SFX_HEAVY_MACHINE);
		return;
	}
}

void spawnTruck(float x, float y)
{
	Truck* slot = &s_trucks[0];
	for (Truck& truck : s_trucks)
		if (truck.life <= 0)
		{
			slot = &truck;
			break;
		}
	*slot = { TRUCK_LIFE, TRUCK_HP, randomInt(0, 3), 0, x, y, 0.0f, false };
}

void syncTruckSolids()
{
	for (int i = 0; i < MAX_TRUCKS; ++i)
	{
		const Truck& truck = s_trucks[i];
		propsSetExtraSolid(i, truck.life > 0 && truck.hp > 0, truck.x - 36.0f, truck.y - 16.5f,
		                   truck.x + 42.0f, truck.y + 16.5f);
	}
}

void syncBodySolids(bool active)
{
	static bool bound;
	if (!active && !bound)
		return;
	bound = active;
	int slot = MAX_TRUCKS;
	for (const WorldRect& box : IB_BODY_SOLIDS)
		propsSetExtraSolid(slot++, active, s_b.x + box.left, s_b.y + box.top,
		                   s_b.x + box.right, s_b.y + box.bottom, false);
}

void blowTruck(Truck& truck)
{
	truck.life = 0;
	syncTruckSolids();
	explode(truck.x - 8.0f, truck.y + 5.0f);
	explode(truck.x + 15.0f, truck.y + 15.0f);
	explode(truck.x - 15.0f, truck.y + 30.0f);
	audioPlaySfx(SFX_BIG_HIT);
	cameraShake(3.0f);
	debris(IB_DEBRIS_PART1, truck.x - 20.0f, truck.y, -1);
	debris(IB_DEBRIS_PART2, truck.x + 20.0f, truck.y, 1);
	debris(IB_DEBRIS_PART3, truck.x, truck.y - 10.0f, -1);
	debris(IB_DEBRIS_PART4, truck.x + 10.0f, truck.y, 1);
}

void updateTrucks(float dt)
{
	for (Truck& truck : s_trucks)
	{
		if (truck.life <= 0)
			continue;
		if (--truck.life <= 0 || truck.hp <= 0)
		{
			blowTruck(truck);
			continue;
		}
		if (truck.flash > 0)
			--truck.flash;
		if (truck.landed)
			continue;
		propsSetExtraSolid((int)(&truck - s_trucks), false, 0, 0, 0, 0);
		truck.vy = fminf(truck.vy + 700.0f * dt, 500.0f);
		const float feet = truck.y + 20.0f;
		const float nextFeet = feet + truck.vy * dt;
		const int row = worldColumnFloor((int)floorf(truck.x), (int)floorf(feet) - 4);
		if (row != STAGE_NO_ROW && (float)row <= nextFeet + 0.01f)
		{
			truck.y = (float)row - 20.0f;
			truck.landed = true;
			cameraShake(2.0f);
			audioPlaySfx(SFX_BIG_HIT);
		}
		else
			truck.y += truck.vy * dt;
	}
	syncTruckSolids();
}

void explodeBig(BigShot& shot)
{
	spawnTruck(shot.x, shot.y - 320.0f);
	shot.life = 0;
	explode(shot.x, shot.y);
	audioPlaySfx(SFX_BIG_HIT);
	cameraShake(6.0f);
}

void updateShots(float dt)
{
	advance(s_shotAnim, IB_SHOT);
	for (Shot& shot : s_shots)
	{
		if (shot.life <= 0)
			continue;
		--shot.life;
		shot.x -= IB_SHOT_SPEED * dt;
		if (worldBoxSolid(shot.x - 3.0f, shot.y - 3.0f, shot.x + 3.0f, shot.y + 3.0f))
			shot.life = 0;
	}
	for (BigShot& shot : s_big)
	{
		if (shot.life <= 0)
			continue;
		advance(shot.anim, IB_BIGSHOT);
		if (--shot.life <= 0)
		{
			explodeBig(shot);
			continue;
		}
		++shot.age;
		if (!shot.onGround && shot.vy < IB_BIG_MAX_FALL)
			shot.vy += IB_BIG_GRAVITY * dt;
		if (shot.age <= BIG_VELOCITY_TICKS)
		{
			const float target = -IB_BIG_SPEED * (shot.onGround ? 0.25f : 1.0f);
			shot.vx += (target - shot.vx) * 0.8f;
		}
		shot.x += shot.vx * dt;
		const float feet = shot.y + 15.0f;
		const float nextFeet = feet + fmaxf(shot.vy, 0.0f) * dt;
		const int row = worldColumnFloor((int)floorf(shot.x), (int)floorf(feet) - 4);
		if (shot.vy >= 0.0f && row != STAGE_NO_ROW && (float)row <= nextFeet + 0.01f)
		{
			shot.y = (float)row - 15.0f;
			shot.vy = 0.0f;
			shot.onGround = true;
			if (shot.freeTicks == 0)
			{
				shot.vx *= 0.8f; // Godot lerps 20% of the way toward zero on landing.
				shot.freeTicks = 1;
			}
		}
		else
		{
			shot.y += shot.vy * dt;
			shot.onGround = false;
		}
		if (shot.freeTicks > 0 && ++shot.freeTicks > BIG_FREE_TICKS)
			explodeBig(shot);
	}
}

void startDying()
{
	s_b.phase = Phase::Dying;
	s_b.phaseTicks = 0;
	s_b.dyingTicks = 0;
	s_b.explosions = 0;
	s_b.invuln = 0;
	s_b.vx = 0.0f;
	s_b.dir = 0;
	audioStopLoops();
	audioPlaySfx(SFX_BOSS_CRASH);
	cameraShake(4.0f);
	for (Shot& shot : s_shots)
		shot.life = 0;
	for (Truck& truck : s_trucks)
		if (truck.life > 0)
			blowTruck(truck);
}

void dyingStep(int step)
{
	switch (step)
	{
		case 0:
			s_b.showGun[0] = false;
			explode(s_b.x - 90.0f, s_b.y - 10.0f);
			gunParts(s_b.x - 90.0f, s_b.y - 10.0f);
			break;
		case 1:
			s_b.showGun[1] = false;
			explode(s_b.x - 90.0f, s_b.y - 40.0f);
			gunParts(s_b.x - 90.0f, s_b.y - 40.0f);
			break;
		case 2:
			s_b.showOrb = false;
			explode(s_b.x - 29.0f, s_b.y - 110.0f);
			debris(IB_DEBRIS_ORB, s_b.x - 29.0f, s_b.y - 110.0f, -1);
			break;
		case 3:
			s_b.showWheels = false;
			explode(s_b.x + 9.0f, s_b.y - 15.0f);
			explode(s_b.x + 49.0f, s_b.y - 15.0f);
			debris(IB_DEBRIS_WHEELS1, s_b.x + 9.0f, s_b.y - 15.0f, -1);
			debris(IB_DEBRIS_WHEELS2, s_b.x + 49.0f, s_b.y - 15.0f, 1);
			break;
		case 4:
			s_b.showFace = false;
			explode(s_b.x - 45.0f, s_b.y - 121.0f);
			debris(IB_DEBRIS_FACE1, s_b.x - 45.0f, s_b.y - 121.0f, -1);
			debris(IB_DEBRIS_FACE2, s_b.x - 35.0f, s_b.y - 110.0f, 1);
			break;
		default:
			s_b.bodyBlack = true;
			s_b.showBigGun = false;
			s_b.explosionTimer = s_b.smokeTimer = 0;
			break;
	}
	cameraShake(3.0f);
}

void updateDying()
{
	++s_b.dyingTicks;
	if (s_b.dyingTicks % PART_STEP_TICKS == 0 && s_b.dyingTicks / PART_STEP_TICKS <= 6)
		dyingStep(s_b.dyingTicks / PART_STEP_TICKS - 1);
	const int finalStart = PART_STEP_TICKS * 6;
	if (s_b.dyingTicks <= finalStart)
		return;
	if (s_b.dyingTicks > finalStart + DYING_TICKS)
	{
		s_b.phase = Phase::Done;
		achievementsUnlock(AchievementId::IntroBoss);
		audioSetBgm(-1);
		return;
	}
	if (++s_b.explosionTimer >= 12)
	{
		s_b.explosionTimer = 0;
		++s_b.explosions;
		explode(s_b.x + randomBetween(-100.0f, 95.0f), s_b.y + randomBetween(-220.0f, 20.0f));
		cameraShake(2.0f);
	}
	if (++s_b.smokeTimer >= 9)
	{
		s_b.smokeTimer = 0;
		smokePuff(s_b.x + randomBetween(-100.0f, 95.0f), s_b.y + randomBetween(-220.0f, 20.0f));
	}
}

void spawnBoss()
{
	s_b.phase = Phase::Fight;
	s_b.phaseTicks = 0;
	s_b.x = IB_SPAWN_X;
	s_b.y = IB_SPAWN_Y;
	s_b.moveTimer = MOVE_TICKS;
	s_b.shootTimer = SHOOT_TICKS;
	s_b.shootSide = 0;
	s_b.bigTimer = BIG_TICKS;
	s_barFill = 0;
	s_lastShown = 0;
	audioSetBgm(2);
}

static void tickAnimations()
{
	if (s_b.invuln > 0)
		--s_b.invuln;
	for (int i = 0; i < 2; ++i)
		if (s_b.gunFlash[i] > 0)
			--s_b.gunFlash[i];
	advance(s_b.orb, IB_ORB);
	advance(s_b.face, IB_FACE);
	advance(s_b.bigGun, IB_BIGGUN);
	advance(s_b.sparks, IB_SPARKS);
	for (int i = 0; i < 2; ++i)
		if (!s_b.gunDead[i])
			advance(s_b.gun[i], IB_GUN);
}

static void chooseDirection(const Player& player)
{
	if (s_b.moveTimer > 0 && --s_b.moveTimer == 0)
	{
		if (fabsf(s_b.x - player.x) > 200.0f)
			s_b.dir = -1;
		else
			s_b.dir = randomInt(-1, 1);
		if (s_b.dir == -1 && worldBoxSolid(s_b.x - 392.0f, s_b.y - 56.0f, s_b.x - 83.0f, s_b.y - 54.0f))
			s_b.dir = 1;
		else if (s_b.dir == 1 && worldBoxSolid(s_b.x + 84.0f, s_b.y - 121.0f, s_b.x + 164.0f, s_b.y - 119.0f))
			s_b.dir = -1;
		s_b.stopTimer = STOP_TICKS;
	}
	// While the boss is still beyond the right edge of the view it keeps walking in.
	const bool offscreen = s_b.x - 101.0f > (float)cameraRight();
	if (offscreen && s_b.moveTimer > 0)
	{
		s_b.moveTimer = 0;
		s_b.dir = -1;
		s_b.stopTimer = STOP_TICKS;
	}
	if (offscreen && s_b.stopTimer > 0)
		s_b.stopTimer = STOP_TICKS;
	if (s_b.stopTimer > 0 && --s_b.stopTimer == 0)
	{
		s_b.dir = 0;
		s_b.moveTimer = MOVE_TICKS;
	}
}

static void moveBody(float dt)
{
	if (!s_b.onGround && s_b.vy < IB_MAX_FALL)
		s_b.vy += IB_GRAVITY * dt;
	s_b.vx += (s_b.dir * IB_SPEED - s_b.vx) * IB_LERP;
	if (s_b.dir == 0 && fabsf(s_b.vx) < 0.5f)
		s_b.vx = 0.0f;
	for (Truck& truck : s_trucks)
		if (truck.life > 0 && truck.x > s_b.x - 110.0f && truck.x < s_b.x + 90.0f &&
		    truck.y + 18.0f > s_b.y - 100.0f && truck.y - 18.0f < s_b.y)
			blowTruck(truck);
	const float nextX = s_b.x + s_b.vx * dt;
	if (nextX != s_b.x && worldBoxSolid(nextX - 18.0f, s_b.y - 90.0f, nextX + 80.0f, s_b.y - 6.0f))
		s_b.vx = 0.0f;
	else
		s_b.x = nextX;
	// Stay inside the scrapyard arena limits.
	if (s_b.x < IB_ARENA_ZONE.limits.left + 110.0f)
		s_b.x = IB_ARENA_ZONE.limits.left + 110.0f;
	if (s_b.x > IB_SPAWN_X)
	{
		s_b.x = IB_SPAWN_X;
		if (s_b.vx > 0.0f)
			s_b.vx = 0.0f;
	}
	const float nextFeet = s_b.y + fmaxf(s_b.vy, 0.0f) * dt;
	const float floor = s_b.vy >= 0.0f ? groundRow() : (float)STAGE_NO_ROW;
	if (floor != (float)STAGE_NO_ROW && floor <= nextFeet + 0.01f)
	{
		s_b.y = floor;
		s_b.vy = 0.0f;
		s_b.onGround = true;
	}
	else
	{
		s_b.y += s_b.vy * dt;
		s_b.onGround = false;
	}
}

static void animateWheels()
{
	if (s_b.dir != 0)
	{
		s_b.wheelAcc += fminf(fabsf(s_b.vx) / IB_SPEED, 1.0f);
		while (s_b.wheelAcc >= 3.0f)
		{
			s_b.wheelAcc -= 3.0f;
			s_b.wheels.frame = (s_b.wheels.frame + 1) % 6;
		}
	}
}

static void tickGuns()
{
	if (s_b.shootTimer > 0 && --s_b.shootTimer == 0)
	{
		const int side = s_b.shootSide;
		if (!s_b.gunDead[side])
		{
			s_b.gun[side] = {};
			s_b.shotDelay[side] = SHOT_DELAY_TICKS;
		}
		s_b.shootSide ^= 1;
		s_b.shootTimer = SHOOT_TICKS;
	}
	for (int i = 0; i < 2; ++i)
	{
		if (s_b.shotDelay[i] > 0 && --s_b.shotDelay[i] == 0 && !s_b.gunDead[i])
			spawnSmallShot(i);
		if (s_b.gunDead[i] && s_b.phaseTicks % 36 == i * 18)
			smokePuff(s_b.x - 90.0f - 15.0f + 10.0f * i, s_b.y - 10.0f - 30.0f * i + 10.0f);
	}

	if (s_b.bigDelay > 0 && --s_b.bigDelay == 0)
		spawnBigShot();
	if (s_b.bigTimer > 0 && --s_b.bigTimer == 0)
	{
		s_b.bigGun = {};
		s_b.bigDelay = BIG_DELAY_TICKS;
		s_b.bigTimer = BIG_TICKS;
	}
}

static void resolveMovingBody(Player& player, float previousX, float previousY)
{
	if (player.hp <= 0)
		return;
	const auto body = collision::playerRect(player);
	constexpr float halfWidth = PLAYER_HITBOX_WIDTH * 0.5f;
	float leftEdge = INFINITY, rightEdge = -INFINITY;
	for (const WorldRect& solid : IB_BODY_SOLIDS)
	{
		if (body.bottom <= s_b.y + solid.top || body.top >= s_b.y + solid.bottom)
			continue;
		leftEdge = fminf(leftEdge, s_b.x + solid.left);
		rightEdge = fmaxf(rightEdge, s_b.x + solid.right);
	}
	if (body.right <= leftEdge || body.left >= rightEdge)
		return;
	const float previousMid = (leftEdge + rightEdge) * 0.5f + previousX - s_b.x;
	const float x = player.x <= previousMid ? floorf(leftEdge) - halfWidth : ceilf(rightEdge) + halfWidth;
	if (worldBoxSolid(x - halfWidth, body.top, x + halfWidth, body.bottom))
	{
		s_b.x = previousX;
		s_b.y = previousY;
		s_b.vx = s_b.vy = 0.0f;
	}
	else
		player.x = x;
}

void fightTick(Player& player, float dt)
{
	tickAnimations();
	chooseDirection(player);
	const float previousX = s_b.x, previousY = s_b.y;
	moveBody(dt);
	resolveMovingBody(player, previousX, previousY);
	animateWheels();
	tickGuns();
}

} // namespace introboss
