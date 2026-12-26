#include "boss_swamp.h"
#include "boss_swamp_internal.h"

#include <math.h>

#include "audio.h"
#include "camera.h"

namespace swamp::boss {
namespace {

constexpr float STOP_OFFSETS[] = { -780.0f, -504.0f, -72.0f, 230.0f };
constexpr float CHARGE_SPEED = 200.0f;
constexpr float GRAVITY = 350.0f;
// Godot CollisionShape2D at (0, -11), size (50.8438, 24.25), floor_snap_length = 4.
constexpr WalkerBody BODY = { 25.4219f, 24, 1.125f, 0.0f, false, 4 };
constexpr int LASER_PREP_TICKS = 36;
constexpr int LASER_FIRE_TICKS = 90;
constexpr int IDLE_TICKS = 12;

void face(int direction)
{
	if (direction != bog.direction)
		bog.shellOffset = -22 * direction;
	bog.direction = direction;
}

int aimDirection(float playerX)
{
	return playerX > bog.x ? 1 : -1;
}

void startLaser(float playerX)
{
	face(aimDirection(playerX));
	animPlay(bog.body, SB_LASER_PREP);
	animPlay(bog.beam, SB_BEAM_START);
	animPlay(bog.beamPart, SB_BEAM_PART_START);
	audioPlaySfx(SFX_SWAMP_LASER_CHARGE);
}

void chooseAction(float playerX)
{
	Action choices[] = { Action::Charge, Action::Charge, Action::Bombs, Action::Bombs,
	                    Action::LaserPrep, Action::Shoot };
	int count = sizeof(choices) / sizeof(choices[0]);
	// Array.erase in Godot removes only the first copy of the previous action.
	for (int i = 0; i < count; ++i)
	{
		if (choices[i] != bog.previous)
			continue;
		for (int j = i; j + 1 < count; ++j)
			choices[j] = choices[j + 1];
		--count;
		break;
	}
	bog.action = bog.firstAction ? Action::LaserPrep : choices[randomInt(0, count - 1)];
	bog.firstAction = false;
	bog.previous = bog.action;
	bog.attackTicks = 0;
	switch (bog.action)
	{
		case Action::Charge:
		{
			// At the same X, a charge goes right and an aimed attack goes left.
			const bool left = bog.location == 3 || (bog.location != 0 && playerX < bog.x);
			face(left ? -1 : 1);
			bog.destination = bog.direction < 0 ? randomInt(0, bog.location - 1) :
			                                     randomInt(bog.location + 1, 3);
			animPlay(bog.body, SB_WALK);
			break;
		}
		case Action::LaserPrep:
			startLaser(playerX);
			break;
		case Action::Shoot:
			animPlay(bog.body, SB_SHOOT);
			bog.shots = 0;
			break;
		default:
			break;
	}
}

void charge(float dt)
{
	const float distance = (arenaSpawnX() + STOP_OFFSETS[bog.destination] - bog.x) * bog.direction;
	if (distance <= 5.0f)
	{
		bog.vx = 0.0f;
		bog.location = bog.destination;
		bog.action = Action::Idle;
		return;
	}
	if (distance <= 100.0f)
	{
		bog.vx += (bog.direction * CHARGE_SPEED / 5.0f - bog.vx) * dt * 3.0f;
		animPlay(bog.body, SB_SLIDE);
	}
	else
	{
		bog.vx += (bog.direction * CHARGE_SPEED - bog.vx) * dt * 2.0f;
		if (!bog.dropTimer)
			bog.dropTimer = randomInt(30, 180);
	}
}

void emitSlideParticle()
{
	// SlideParticlesLeft/Right in swamp_boss.tscn. One pixel per tick fits the shared pool.
	constexpr float EMITTER_ANGLE = -0.463648f; // atan2(-0.5, 1)
	constexpr float SPREAD = 0.174533f; // 10 degrees
	const float angle = EMITTER_ANGLE + randomFloat(-SPREAD, SPREAD);
	const float speed = randomFloat(80.0f, 150.0f);
	const float x = bog.x - 10.0f * bog.direction + randomFloat(-20.0f, 20.0f);
	vfxSpawnParticle(x, bog.y + 5.0f + randomFloat(-1.0f, 1.0f),
	                 -bog.direction * cosf(angle) * speed, sinf(angle) * speed, 200.0f, 0.5f,
	                 C2D_Color32(239, 185, 151, 255), C2D_Color32(83, 42, 5, 80));
}

void laser()
{
	if (bog.action == Action::LaserPrep && bog.attackTicks >= LASER_PREP_TICKS)
	{
		bog.action = Action::LaserFire;
		bog.attackTicks = 0;
		animPlay(bog.body, SB_LASER);
		animPlay(bog.beam, SB_BEAM_FIRE);
		animPlay(bog.beamPart, SB_BEAM_PART_FIRE);
		audioPlaySfx(SFX_SWAMP_LASER);
		cameraShake(5.0f);
	}
	else if (bog.action == Action::LaserFire && bog.attackTicks >= LASER_FIRE_TICKS)
	{
		bog.action = Action::LaserEnd;
		animPlay(bog.beam, SB_BEAM_END);
		animPlay(bog.beamPart, SB_BEAM_PART_END);
	}
	advance(bog.beam);
	advance(bog.beamPart);
	if (bog.action == Action::LaserEnd && bog.beam.frame >= 15)
		bog.action = Action::Idle;
}

void shoot(float playerX, int previousFrame)
{
	face(aimDirection(playerX));
	if (bog.body.frame == 2 && previousFrame != 2)
	{
		fireHomingShot();
		++bog.shots;
	}
	else if (bog.body.frame == 5)
	{
		if (bog.shots == 3)
			bog.action = Action::Idle;
		else
			bog.body = { SB_SHOOT, 0, 0 };
	}
}

} // namespace

bool move(float dt)
{
	return enemyMoveWalker(bog.x, bog.y, bog.vy, bog.grounded, bog.direction, bog.vx, dt, BODY,
	                       false, false, GRAVITY);
}

void fight(const Player& player, float dt)
{
	const float playerX = player.x - PLAYER_GODOT_X_OFFSET;
	if (bog.invuln > 0)
		--bog.invuln;
	if (bog.dropTimer > 0 && --bog.dropTimer == 0 &&
	    bog.x > arenaSpawnX() - 600.0f && bog.x < arenaSpawnX() + 40.0f)
		dropCopterBomb(playerX, player.y);
	if (bog.flashActive && advance(bog.flash))
		bog.flashActive = false;
	++bog.attackTicks;
	bog.targetX = playerX + 16.0f;
	bog.targetY = player.y - 16.0f;
	const int oldFrame = bog.body.frame;
	advance(bog.body);
	switch (bog.action)
	{
		case Action::Idle:
			animPlay(bog.body, SB_IDLE);
			if (++bog.idle >= IDLE_TICKS)
			{
				bog.idle = 0;
				chooseAction(playerX);
			}
			break;
		case Action::Charge:
			charge(dt);
			break;
		case Action::Bombs:
			dropParachutes();
			bog.action = Action::Idle;
			break;
		case Action::LaserPrep:
		case Action::LaserFire:
		case Action::LaserEnd:
			laser();
			break;
		case Action::Shoot:
			shoot(playerX, oldFrame);
			break;
	}
	const bool blocked = move(dt);
	if (blocked && bog.action == Action::Charge)
	{
		const float distance = (arenaSpawnX() + STOP_OFFSETS[bog.destination] - bog.x) * bog.direction;
		if (distance <= 16.0f)
		{
			bog.vx = 0.0f;
			bog.location = bog.destination;
			bog.action = Action::Idle;
		}
	}
	if (bog.action == Action::Charge && bog.body.id == SB_SLIDE && bog.grounded)
		emitSlideParticle();
}

} // namespace swamp::boss
