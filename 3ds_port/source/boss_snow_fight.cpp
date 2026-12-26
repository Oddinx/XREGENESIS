#include "boss_snow.h"
#include "boss_snow_internal.h"

#include <math.h>

#include "audio.h"
#include "props.h"

namespace snow::boss {
namespace {

constexpr int IDLE_TICKS = 12;
constexpr int SNOW_TICKS = 36;       // snowTimer 0.6 s
constexpr int WALL_GAP_TICKS = 120;  // wallTimer 2.0 s
constexpr int WALL_COOLDOWN = 1500;  // wallActionTimer 25 s
constexpr int WALL_WAVES = 3;
constexpr int SPIKE_TICKS = 8;       // spikeTimer 0.13 s
constexpr int SPIKE_TOTAL = 30;
constexpr float MIDDLE_OFFSET = 97.0f;

void face(const Player& player)
{
	const float px = player.x - PLAYER_GODOT_X_OFFSET;
	tundrion.direction = px + 12.0f < tundrion.x ? -1 : 1;
}

bool clearAt(float x)
{
	return !worldBoxSolid(x - 20.0f, tundrion.y - 60.0f, x + 20.0f, tundrion.y - 4.0f);
}

void startTurnFromSnow(const Player& player)
{
	const float middle = arenaSpawnX() - MIDDLE_OFFSET;
	const float px = player.x - PLAYER_GODOT_X_OFFSET;
	const float lo = px < middle ? middle + 15.0f : middle - 160.0f;
	const float hi = px < middle ? middle + 160.0f : middle - 15.0f;
	float x = randomFloat(lo, hi);
	for (int i = 0; i < 8 && !clearAt(x); ++i)
		x = randomFloat(lo, hi);
	tundrion.x = x;
	face(player);
	tundrion.hidden = false;
	tundrion.soundPlayed = false;
	snowPuff(tundrion.x, tundrion.y);
	animPlay(tundrion.body, SNB_TURN_FROM_SNOW);
	tundrion.action = Action::TurnFromSnow;
}

void startIdle()
{
	tundrion.action = Action::Idle;
	tundrion.idleTimer = IDLE_TICKS;
	animPlay(tundrion.body, SNB_IDLE);
}

void chooseFromIdle(const Player& player)
{
	Action next;
	if (tundrion.firstAction)
	{
		tundrion.firstAction = false;
		next = Action::StartShoot1;
	}
	else
	{
		Action pool[] = { Action::TurnToSnow, Action::StartShoot1, Action::StartShoot1,
		                  Action::StartShoot2, Action::StartShoot2, Action::StartIceSpikes };
		int count = sizeof(pool) / sizeof(pool[0]);
		for (int i = 0; i < count; ++i)
		{
			if (pool[i] != tundrion.previous)
				continue;
			for (int j = i; j + 1 < count; ++j)
				pool[j] = pool[j + 1];
			--count;
			break;
		}
		next = pool[randomInt(0, count - 1)];
	}
	tundrion.previous = next;
	tundrion.action = next;
	face(player);
	tundrion.soundPlayed = false;
	tundrion.shooting = false;
	switch (next)
	{
		case Action::TurnToSnow:
			animPlay(tundrion.body, SNB_TURN_TO_SNOW);
			break;
		case Action::StartShoot1:
			animPlay(tundrion.body, SNB_STRAIGHT_SHOT);
			tundrion.moveAmount = 10.0f;
			break;
		case Action::StartShoot2:
			animPlay(tundrion.body, SNB_UP_SHOT);
			tundrion.moveAmount = 5.0f;
			break;
		case Action::StartIceSpikes:
			animPlay(tundrion.body, SNB_UP_SHOT);
			audioPlaySfx(SFX_ENEMY_SOUND2);
			spawnSpike();
			tundrion.spikeCount = SPIKE_TOTAL;
			tundrion.spikeTimer = SPIKE_TICKS;
			break;
		default:
			break;
	}
}

void chooseFromSnow(const Player& player)
{
	const bool walls = tundrion.last != Action::StartSpawnWalls && tundrion.wallActionTimer <= 0;
	const int pick = randomInt(0, walls ? 3 : 2);
	if (pick == 3)
	{
		tundrion.action = Action::StartSpawnWalls;
		tundrion.last = Action::StartSpawnWalls;
		tundrion.wallActionTimer = WALL_COOLDOWN;
		tundrion.wave = WALL_WAVES;
		tundrion.wallTimer = 0;
		audioPlaySfx(SFX_ENEMY_SOUND2);
		return;
	}
	tundrion.last = Action::TurnFromSnow;
	startTurnFromSnow(player);
}

void retreat(float dt)
{
	if (tundrion.moveAmount <= 0.0f || tundrion.body.frame < 3)
		return;
	const float nx = tundrion.x - tundrion.direction * tundrion.moveAmount * dt;
	if (clearAt(nx))
		tundrion.x = nx;
	tundrion.moveAmount = fmaxf(tundrion.moveAmount - 17.0f * dt, 0.0f);
}

} // namespace

void fight(const Player& player, float dt)
{
	Encounter& t = tundrion;
	if (t.invuln > 0)
		--t.invuln;
	if (t.wallActionTimer > 0)
		--t.wallActionTimer;
	if (t.flashActive && advance(t.flash))
		t.flashActive = false;
	updateWalls(dt);
	if (t.spikeCount > 0 && --t.spikeTimer <= 0)
	{
		spawnSpike();
		t.spikeTimer = SPIKE_TICKS;
		--t.spikeCount;
	}
	if (!t.hidden)
		advance(t.body);
	const int frame = t.body.frame;
	if (t.action == Action::StartShoot1 || t.action == Action::Shoot2 || t.action == Action::StartShoot2)
		retreat(dt);

	switch (t.action)
	{
		case Action::Idle:
			if (t.spikeCount == 0 && --t.idleTimer <= 0)
				chooseFromIdle(player);
			break;
		case Action::TurnToSnow:
			if (frame >= 5 && !t.soundPlayed)
			{
				t.soundPlayed = true;
				t.armored = true;
				audioPlaySfx(SFX_ICE_BREAK2);
				snowPuff(t.x, t.y);
			}
			if (frame >= 8)
				t.hurtOn = false;
			if (frame >= 13)
			{
				t.hidden = true;
				t.soundPlayed = false;
				t.action = Action::IdleInSnow;
				t.idleTimer = SNOW_TICKS;
			}
			break;
		case Action::IdleInSnow:
			if (t.spikeCount == 0 && --t.idleTimer <= 0)
				chooseFromSnow(player);
			break;
		case Action::TurnFromSnow:
			if (frame >= 6)
				t.hurtOn = true;
			if (frame >= 9)
			{
				t.armored = false;
				if (!t.soundPlayed)
				{
					t.soundPlayed = true;
					audioPlaySfx(SFX_ICE_BREAK2);
				}
			}
			if (frame >= 13)
				startIdle();
			break;
		case Action::StartShoot1:
			if (frame >= 3 && !t.shooting)
			{
				t.shooting = true;
				fireStraight(false);
			}
			else if (frame >= 6)
			{
				t.action = Action::Shoot2;
				t.shooting = false;
				t.moveAmount = 5.0f;
				animPlay(t.body, SNB_UP_SHOT);
			}
			break;
		case Action::Shoot2:
			if (frame >= 3 && !t.shooting)
			{
				t.shooting = true;
				fireStraight(true);
			}
			else if (frame >= 6)
			{
				t.action = Action::StartShoot3;
				t.shooting = false;
				animPlay(t.body, SNB_VERTICAL_SHOT);
			}
			break;
		case Action::StartShoot3:
			if (frame >= 3 && !t.shooting)
			{
				t.shooting = true;
				fireShot3(player.x - PLAYER_GODOT_X_OFFSET, player.y);
			}
			else if (frame >= 6)
			{
				t.shooting = false;
				animPlay(t.body, SNB_TURN_TO_SNOW);
				t.action = Action::TurnToSnow;
				t.soundPlayed = false;
			}
			break;
		case Action::StartShoot2:
			if (frame >= 3 && !t.shooting)
			{
				t.shooting = true;
				fireShot2();
			}
			else if (frame >= 6)
			{
				t.shooting = false;
				startIdle();
			}
			break;
		case Action::StartIceSpikes:
			if (frame >= 6 && t.body.id == SNB_UP_SHOT)
			{
				t.last = Action::TurnToSnow;
				animPlay(t.body, SNB_TURN_TO_SNOW);
				t.action = Action::TurnToSnow;
				t.soundPlayed = false;
			}
			break;
		case Action::StartSpawnWalls:
			t.action = Action::SpawningWalls;
			break;
		case Action::SpawningWalls:
			if (t.wave > 0 && --t.wallTimer <= 0)
			{
				spawnWallPair();
				t.wallTimer = WALL_GAP_TICKS;
				--t.wave;
			}
			else if (t.wave == 0 && !wallsActive())
			{
				t.last = Action::StartSpawnWalls;
				startTurnFromSnow(player);
			}
			break;
		default:
			startIdle();
			break;
	}
}

} // namespace snow::boss
