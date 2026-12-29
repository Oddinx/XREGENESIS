/* Vile fight logic: movement, attack selection, jump/dash sequences, shots and the
 * damage dealt to X. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "boss_vile.h"
#include "boss_vile_data.h"
#include "camera.h"
#include "collision_rect.h"
#include "dialog.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"
#include "vile_dialog.h"
#include "weapons.h"
#include "boss_vile_internal.h"

namespace vile {

int randomRange(int low, int high)
{
	s_random = s_random * 1664525u + 1013904223u;
	return low + (int)((s_random >> 16) % (unsigned)(high - low + 1));
}

void setAnim(VileAnim id)
{
	if (s_v.animId != id)
	{
		s_v.animId = id;
		s_v.anim = { 0, 0, true };
	}
}

void advance(Playback& anim, VileAnim id)
{
	anim.entered = false;
	const VileClip& clip = vileClips[id];
	if (++anim.ticks < vileFrames[clip.start + anim.frame].ticks)
		return;
	anim.ticks = 0;
	if (anim.frame + 1 < clip.count)
	{
		++anim.frame;
		anim.entered = true;
	}
	else if (clip.loop)
	{
		anim.frame = 0;
		anim.entered = true;
	}
}

void flip()
{
	s_v.dir = -s_v.dir;
}

void faceTowards(const Player& player)
{
	if (s_v.dir == 1 && player.x < s_v.x)
		flip();
	else if (s_v.dir == -1 && player.x > s_v.x)
		flip();
}

float groundRow(bool noClimb)
{
	// Lowest-reaching support under the three columns Vile stands on.
	float best = (float)STAGE_NO_ROW;
	const int start = (int)floorf(s_v.y + FEET) - 4;
	const int columns[] = { (int)floorf(s_v.x) - 18, (int)floorf(s_v.x), (int)floorf(s_v.x) + 18 };
	for (int column : columns)
	{
		const int row = worldColumnFloor(column, start);
		// After the fight he walks into the door gap; wall tiles above must not lift him.
		if (noClimb && (float)row < s_v.y + FEET - 1.0f)
			continue;
		if (row >= 0 && row != STAGE_NO_ROW && (float)row < best)
			best = (float)row;
	}
	return best;
}

void physics(float dt, bool bounded)
{
	if (!s_v.onGround && s_v.vy < VILE_MAX_FALL)
		s_v.vy += VILE_GRAVITY * dt;

	float nextX = s_v.x + s_v.vx * dt;
	if (bounded)
	{
		if (nextX < MIN_X) { nextX = MIN_X; s_v.vx = 0.0f; }
		if (nextX > MAX_X) { nextX = MAX_X; s_v.vx = 0.0f; }
	}
	if (bounded && nextX != s_v.x && worldBoxSolid(nextX - HALF_W, s_v.y - 28.0f, nextX + HALF_W, s_v.y + 26.0f))
		s_v.vx = 0.0f;
	else
		s_v.x = nextX;

	const float feet = s_v.y + FEET;
	const float nextFeet = feet + fmaxf(s_v.vy, 0.0f) * dt;
	const float floor = s_v.vy >= 0.0f ? groundRow(!bounded) : (float)STAGE_NO_ROW;
	if (floor != (float)STAGE_NO_ROW && floor <= nextFeet + 0.01f)
	{
		s_v.y = floor - FEET;
		s_v.vy = 0.0f;
		s_v.onGround = true;
	}
	else
	{
		s_v.y += s_v.vy * dt;
		s_v.onGround = false;
	}
}

void walkSfx()
{
	if (s_v.anim.entered && (s_v.anim.frame == 0 || s_v.anim.frame == 4))
		audioPlaySfx(SFX_HEAVY_STEP);
}

void dashSmoke()
{
	if (!s_v.canDashSmoke)
		return;
	s_v.canDashSmoke = false;
	s_v.dashSmokeTimer = 3;
	vfxSpawn(s_smoke, s_v.x - 22.0f - (s_v.dir == 1 ? 20.0f : 0.0f), s_v.y + 26.0f,
	         0.0f, -6.0f, s_v.dir == -1, 0.4f);
}

void landingSmoke()
{
	vfxSpawn(s_smoke, s_v.x - 45.0f, s_v.y + 44.0f, 0.0f, -10.0f, 0, 0.4f);
	vfxSpawn(s_smoke, s_v.x - 4.0f, s_v.y + 44.0f, 0.0f, -10.0f, 1, 0.4f);
}

void spawnShot(int type)
{
	for (Shot& shot : s_shots)
	{
		if (shot.life > 0)
			continue;
		shot = { SHOT_LIFE, type, s_v.dir, s_v.x + (s_v.dir == -1 ? -29.0f : 7.0f),
		         s_v.y - 35.0f, 0.0f, 0.0f, 0.0f };
		cameraShake(1.5f);
		audioPlaySfx(SFX_VILE_SHOT);
		return;
	}
}

static bool playerInFront(const collision::Rect& body)
{
	// leftRayCast and rightRayCast in vile_ride_armour.tscn.
	const bool right = s_v.dir > 0;
	const float rayX = s_v.x + (right ? 15.0f : -16.0f);
	const float rayY = s_v.y + (right ? -23.0f : -22.0f);
	const float dy = right ? 49.0f : 51.0f;
	const float slope = right ? 18.0f / 49.0f : -15.0f / 51.0f;
	const float top = fmaxf(body.top, rayY), bottom = fminf(body.bottom, rayY + dy);
	if (top > bottom)
		return false;
	const float x0 = rayX + (top - rayY) * slope;
	const float x1 = rayX + (bottom - rayY) * slope;
	return fminf(x0, x1) <= body.right && fmaxf(x0, x1) >= body.left;
}

static bool playerAbove(const collision::Rect& body)
{
	// upCast sweeps a 40 x 10.45 rectangle from (0, -52) to (0, -232).
	return collision::overlap(body, { s_v.x - 20.0f, s_v.y - 237.225f,
	                                  s_v.x + 20.0f, s_v.y - 46.775f });
}

static bool wallHit(int direction)
{
	const bool right = direction > 0;
	const float tip = s_v.x + (right ? 28.0f : -29.0f);
	if (right ? tip >= RIGHT_EDGE : tip <= LEFT_EDGE)
		return true;
	const float start = tip - direction * 10.0f;
	const float y = s_v.y + (right ? 0.0f : 2.0f);
	return worldBoxSolid(fminf(start, tip), y, fmaxf(start, tip), y + 1.0f);
}

void startJump(Action action)
{
	s_v.action = action;
	s_v.jumpStart = s_v.y;
	s_v.jumping = true;
}

static void setRandomAction(bool front, bool wall)
{
	if (!s_v.onGround)
		return;
	if (wall)
	{
		s_v.action = Action::Idle;
		return;
	}
	if (!s_v.firstActionUsed)
	{
		// Godot consumes first_action even if dashPunch is invalid at this distance.
		s_v.firstActionUsed = true;
		if (!front)
		{
			s_v.action = Action::DashPunch;
			s_v.canDashSmoke = true;
			return;
		}
	}
	const int roll = randomRange(0, 2);
	if (front)
	{
		if (roll <= 1)
			s_v.action = Action::Punch;
		else
			startJump(Action::Jump);
	}
	else if (roll == 0)
		s_v.action = Action::Walk;
	else if (roll == 1)
		s_v.action = Action::Dash;
	else
		s_v.action = Action::DashPunch;
}

static void wallEscapeAttack(bool wallLeft, bool wallRight)
{
	s_v.idleTimer = -1;
	if (randomRange(0, 1) == 0)
	{
		startJump(Action::Jump);
		if ((wallLeft && s_v.dir == 1) || (wallRight && s_v.dir == -1))
			flip();
	}
	else
		startJump(Action::JumpStraight);
}

void lerpVx(float target)
{
	s_v.vx += (target - s_v.vx) * 0.8f;
}

void landSequence()
{
	s_v.vx = 0.0f;
	setAnim(VILE_LAND);
	if (s_v.anim.entered && s_v.anim.frame == 2)
	{
		audioPlaySfx(SFX_LAND);
		cameraShake(2.0f);
		landingSmoke();
	}
	if (s_v.animId == VILE_LAND && s_v.anim.frame == 8)
		s_v.action = Action::Idle;
}

void jumpSequence(bool shoots)
{
	if (s_v.jumping)
		setAnim(VILE_JUMP);
	if (s_v.animId == VILE_JUMP && s_v.anim.entered && s_v.anim.frame == 1)
		audioPlaySfx(SFX_JUMP);

	if (s_v.y > s_v.jumpStart + VILE_JUMP_HEIGHT && s_v.jumping)
	{
		s_v.vy += (VILE_JUMP_VELOCITY - s_v.vy) * 0.8f;
		if (shoots)
		{
			lerpVx(VILE_WALK_SPEED * -s_v.dir);
			if (!s_v.justShot)
			{
				spawnShot(0);
				s_v.justShot = true;
				s_v.shot2 = SHOT_GAP_TICKS;
			}
		}
		else
			s_v.vx = 0.0f;
	}
	else if (s_v.jumping)
		s_v.jumping = false;
	else if (s_v.onGround)
	{
		landSequence();
		if (s_v.action == Action::Idle)
			s_v.justShot = false;
	}
}

void endFight(const Player& player, bool xLost)
{
	(void)player;
	// vile_ride_armour.gd stops the battle music on either outcome.
	audioSetBgm(-1);
	// intro_level.gd stops the charge for the post-fight walk and dialogue.
	weaponsCancelCharge();
	s_v.phase = Phase::Retreat;
	s_v.phaseTicks = 0;
	s_v.loserIsX = xLost;
	s_postDone = s_postStarted = false;
	s_zeroStarted = s_zeroDone = false;
	s_outro = s_endTicks = 0;
	s_xReady = false;
	s_v.action = Action::Idle;
	s_v.jumping = false;
	s_v.punchOffset = 0.0f;
	s_v.invuln = 0;
	s_v.vx = 0.0f;
	if (s_v.vy < 0.0f)
		s_v.vy = 0.0f;
}

static void tickTimers()
{
	if (s_v.dashSmokeTimer > 0 && --s_v.dashSmokeTimer == 0)
		s_v.canDashSmoke = true;
	if (s_v.shot2 > 0 && --s_v.shot2 == 0)
	{
		spawnShot(1);
		s_v.shot3 = SHOT_GAP_TICKS;
	}
	if (s_v.shot3 > 0 && --s_v.shot3 == 0)
		spawnShot(2);
}

static void actionIdle(const collision::Rect& body, bool front, bool wallLeft, bool wallRight)
{
	setAnim(VILE_IDLE);
	s_v.vx = 0.0f;
	if (s_v.onGround && (wallLeft || wallRight) && playerAbove(body))
		wallEscapeAttack(wallLeft, wallRight);
	else if (s_v.idleTimer < 0)
		s_v.idleTimer = IDLE_TICKS;
	else if (--s_v.idleTimer == 0)
	{
		s_v.idleTimer = -1;
		const bool wall = s_v.dir > 0 ? wallRight : wallLeft;
		// Reuse the wall escape if the arena still blocks the normal attack selection.
		if (s_v.onGround && wall)
			wallEscapeAttack(wallLeft, wallRight);
		else
			setRandomAction(front, wall);
	}
}

static void actionWalk(bool front, bool wall)
{
	setAnim(VILE_WALK);
	if (front || wall)
	{
		s_v.vx = 0.0f;
		setRandomAction(front, wall);
	}
	else
	{
		lerpVx(VILE_WALK_SPEED * s_v.dir);
		walkSfx();
	}
}

static void actionDash(bool front, bool wall)
{
	setAnim(VILE_DASH);
	if (s_v.anim.entered && s_v.anim.frame == 0)
		audioPlaySfx(SFX_VILE_DASH);
	dashSmoke();
	if (front || wall)
	{
		s_v.vx = 0.0f;
		setAnim(VILE_END_DASH);
		setRandomAction(front, wall);
	}
	else
		lerpVx(VILE_DASH_SPEED * s_v.dir);
}

static void actionDashPunch(bool wall)
{
	if (s_v.animId != VILE_DASH_PUNCH && s_v.animId != VILE_END_DASH)
		audioPlaySfx(SFX_VILE_DASH);
	if (wall)
	{
		s_v.vx = 0.0f;
		s_v.punchOffset = 0.0f;
		setAnim(VILE_END_DASH);
		s_v.action = Action::Idle;
		return;
	}
	lerpVx(VILE_DASH_SPEED * s_v.dir);
	setAnim(VILE_DASH_PUNCH);
	dashSmoke();
	const int frame = s_v.anim.frame;
	if (frame > 0 && frame < 4)
	{
		if (frame == 1 && s_v.anim.entered)
			audioPlaySfx(SFX_VILE_PUNCH);
		s_v.punchOffset = PUNCH_REACH * s_v.dir;
	}
	else if (frame == 4)
		s_v.punchOffset = 0.0f;
}

static void actionPunch()
{
	setAnim(VILE_PUNCH);
	const int frame = s_v.anim.frame;
	if (frame == 1)
	{
		if (s_v.anim.entered)
			audioPlaySfx(SFX_VILE_PUNCH);
	}
	else if (frame > 1 && frame < 5)
		s_v.punchOffset = PUNCH_REACH * s_v.dir;
	else if (frame == 6)
	{
		s_v.action = Action::Idle;
		s_v.punchOffset = 0.0f;
	}
}

void fightTick(const Player& player)
{
	if (s_v.action == Action::Idle)
		faceTowards(player);

	tickTimers();

	const collision::Rect body = collision::playerRect(player);
	const bool front = playerInFront(body);
	const bool wall = wallHit(s_v.dir);
	switch (s_v.action)
	{
		case Action::Idle:
		{
			const bool otherWall = wallHit(-s_v.dir);
			actionIdle(body, front, s_v.dir < 0 ? wall : otherWall, s_v.dir > 0 ? wall : otherWall);
			break;
		}
		case Action::Walk: actionWalk(front, wall); break;
		case Action::Dash: actionDash(front, wall); break;
		case Action::DashPunch: actionDashPunch(wall); break;
		case Action::Jump: jumpSequence(true); break;
		case Action::JumpStraight: jumpSequence(false); break;
		case Action::Punch: actionPunch(); break;
	}

	if (s_v.invuln > 0)
		--s_v.invuln;

	if (s_v.hp <= 0)
		endFight(player, false);
	else if (player.hp > 0 && player.hp < (int)VILE_LOSS_HP)
		endFight(player, true);
}

void updateShots(float dt)
{
	advance(s_shotAnim, VILE_SHOT);
	for (Shot& shot : s_shots)
	{
		if (shot.life <= 0)
			continue;
		const float vyTarget = shot.type == 0 ? VILE_SHOT_SPEED * 0.5f :
		                       (shot.type == 1 ? 0.0f : -VILE_SHOT_SPEED * 0.5f);
		shot.vx += (shot.dir * VILE_SHOT_SPEED - shot.vx) * 0.8f;
		shot.vy += (vyTarget - shot.vy) * 0.8f;
		shot.x += shot.vx * dt;
		shot.y += shot.vy * dt;
		shot.angle += ROTATION_SPEED * dt;
		--shot.life;
	}
}

int safeDamage(const Player& player, int damage)
{
	// X cannot be knocked out: the scripted fight ends once his HP is below 4.
	return damage >= player.hp ? player.hp - 1 : damage;
}

} // namespace vile

using namespace vile;

void vileDamagePlayer(Player& player)
{
	if (player.hp <= 0 || s_v.phase != Phase::Fight)
		return;
	constexpr float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
	const float left = player.x - halfW, right = player.x + halfW;
	const float top = player.y - PLAYER_HITBOX_HEIGHT, bottom = player.y;

	if (s_v.punchOffset != 0.0f &&
	    right > s_v.x + s_v.punchOffset - 16.0f && left < s_v.x + s_v.punchOffset + 16.0f &&
	    bottom > s_v.y - 9.0f && top < s_v.y + 11.0f)
		playerDamage(&player, safeDamage(player, PUNCH_DAMAGE), s_v.x);
	else if (right > s_v.x + HURTBOX.left && left < s_v.x + HURTBOX.right &&
	         bottom > s_v.y + HURTBOX.top && top < s_v.y + HURTBOX.bottom)
		playerDamage(&player, safeDamage(player, BODY_DAMAGE), s_v.x);

	for (Shot& shot : s_shots)
	{
		if (shot.life <= 0)
			continue;
		const float dx = fmaxf(0.0f, fabsf(player.x - shot.x) - halfW);
		const float dy = fmaxf(0.0f, fabsf(player.y - PLAYER_HITBOX_HEIGHT * 0.5f - (shot.y - 1.0f)) -
		                       PLAYER_HITBOX_HEIGHT * 0.5f);
		if (dx * dx + dy * dy < 9.0f)
		{
			playerDamage(&player, safeDamage(player, SHOT_DAMAGE), shot.x);
			shot.life = 0;
		}
	}
}

void vileTraceBuster(BusterSweep& sweep)
{
	if (s_v.phase != Phase::Fight)
		return;
	// During the 1 s hit window Vile's armor deflects the buster.
	sweep.testBoss(s_v.x + HURTBOX.left, s_v.y + HURTBOX.top, s_v.x + HURTBOX.right,
	               s_v.y + HURTBOX.bottom, BUSTER_VILE, 0, false, s_v.invuln > 0);
}

int vileBusterHp()
{
	return s_v.hp;
}

void vileApplyBuster(int damage, WeaponId weapon)
{
	/* No weakness is ported yet: Vile takes the damage the shot carries. */
	(void)weapon;
	audioPlaySfx(SFX_ENEMY_HIT);
	s_v.hp -= damage > 1 ? damage : 1;
	if (s_v.hp < 0)
		s_v.hp = 0;
	s_v.invuln = INVULN_TICKS;
	cameraShake(2.0f);
}
