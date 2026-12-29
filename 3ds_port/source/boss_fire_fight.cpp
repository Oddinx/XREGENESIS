/* Fire boss (Arson Vulpine) AI: idle choice, dash, hover + shots, rising lava, wall + babies,
 * fire blast.  Timers are in ticks (60 per second), 0 means stopped. */
#include <math.h>

#include "audio.h"
#include "boss_fire.h"
#include "boss_fire_internal.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"

namespace fireBoss {

namespace {

constexpr float HALF_W = 14.0f;
constexpr float BODY_H = 38.0f;
constexpr int FIRST_DELAY = ticks(FB_FIRST_ACTION_DELAY);
constexpr int HOVER_SHOTS = 23;

bool expire(int& t)
{
	return t > 0 && --t == 0;
}

void lerpV(float& v, float target)
{
	v += (target - v) * 0.8f;
}

bool wallLeft()
{
	return worldBoxSolid(s_b.x - 28.0f, s_b.y - 22.0f, s_b.x - 11.0f, s_b.y - 20.0f);
}

bool wallRight()
{
	return worldBoxSolid(s_b.x + 11.0f, s_b.y - 22.0f, s_b.x + 27.0f, s_b.y - 20.0f);
}

void hide() { s_b.visible = false; }
void show() { s_b.visible = true; }

void fireSfx() { audioPlaySfx(SFX_FIRE3); }

void gravity(float dt)
{
	if (s_b.vy < FB_MAX_FALL)
		s_b.vy += FB_GRAVITY * dt;
}

void shootPos(float& px, float& py)
{
	const float d = s_b.flip ? -1.0f : 1.0f;
	static const float offs[6][2] = { { -11, -19 }, { -7, -16 }, { 0, -15 }, { 12, -15 },
	                                  { 18, -16 }, { 22, -19 } };
	const int f = s_b.pb.frame;
	px = 22.0f * d;
	py = -19.0f;
	if (s_b.anim == FB_HOVER_ATTACK && f >= 0 && f < 6)
	{
		px = offs[f][0] * d;
		py = offs[f][1];
	}
	else if (s_b.anim == FB_HOVER_ATTACK2 && f >= 0 && f < 6)
	{
		px = offs[5 - f][0] * d;
		py = offs[5 - f][1];
	}
}

void hoverShot(int dir)
{
	if (s_b.shotT == 0)
	{
		float px, py;
		shootPos(px, py);
		spawnShot(s_b.shotCount, dir, s_b.x + px, s_b.y + py);
		++s_b.shotCount;
		s_b.shotT = ticks(FB_TIMER_FIRE_SHOT_TIMER);
	}
	if (s_b.shotCount == HOVER_SHOTS)
	{
		s_b.shotCount = 0;
		s_b.action = Action::StopHover;
		setAnim(FB_TELEPORT_OUT_HOVER);
		fireSfx();
	}
}

void pickAction()
{
	if (!s_b.firstDone)
	{
		s_b.firstDone = true;
		s_b.action = Action::StartDash;
		s_b.previous = s_b.action;
		return;
	}
	static const Action list[7] = { Action::StartDash, Action::StartDash, Action::StartDash,
	                                Action::StartDash, Action::Hover, Action::MoveToWall,
	                                Action::FireBlast };
	Action pool[7];
	int n = 0;
	bool erased = false;
	for (const Action a : list)
	{
		if (!erased && a == s_b.previous)
		{
			erased = true;
			continue;
		}
		pool[n++] = a;
	}
	s_b.action = pool[randomRange(0, n - 1)];
	s_b.previous = s_b.action;
	if (s_b.action == Action::Hover || s_b.action == Action::MoveToWall)
	{
		setAnim(FB_TELEPORT_OUT);
		fireSfx();
	}
}

void tickTimers()
{
	if (s_b.shotT > 0)
		--s_b.shotT;
	if (s_b.lavaCdT > 0)
		--s_b.lavaCdT;
	if (expire(s_b.blastT))
		spawnBlast(s_b.blastDir, s_pl->y);
	if (expire(s_b.blastActT))
	{
		s_b.protect = false;
		s_b.action = Action::Resuming;
		setAnim(FB_IDLE);
		s_b.resumeT = ticks(FB_TIMER_RESUME_AFTER_FIRE_BLAST_TIMER);
	}
	if (expire(s_b.resumeT))
	{
		s_b.action = Action::Idle;
		setAnim(FB_IDLE);
		s_b.protect = false;
	}
	if (expire(s_b.baby1T) && s_pl->hp > 0)
	{
		spawnBaby(140.0f);
		s_b.baby2T = ticks(FB_TIMER_SPAWN_BABY2_TIMER);
	}
	if (expire(s_b.baby2T) && s_pl->hp > 0)
	{
		spawnBaby(180.0f);
		s_b.baby3T = ticks(FB_TIMER_SPAWN_BABY3_TIMER);
	}
	if (expire(s_b.baby3T))
	{
		s_b.action = Action::ReturnToSpawn;
		setAnim(FB_TELEPORT_OUT_WALL);
		fireSfx();
	}
	if (expire(s_b.lavaT))
	{
		s_b.action = Action::StopHover;
		setAnim(FB_TELEPORT_OUT_HOVER);
		s_b.lavaCdT = ticks(FB_TIMER_LAVA_ATTACK_TIMER);
	}
	if (expire(s_b.partT) && s_b.action == Action::RisingLava)
	{
		s_b.action = Action::WaitLava;
		setAnim(FB_HOVER);
	}
	if (expire(s_b.hoverT))
		s_b.action = Action::HoverAttack;
	if (expire(s_b.idleT) && s_b.action == Action::Idle)
		pickAction();
}

void fallToSpawnSide(const Player& player, float dt, bool& landed)
{
	hide();
	gravity(dt);
	s_b.x = player.x > arenaMiddleX() ? arenaMiddleX() - 125.0f : arenaSpawnX();
	landed = s_b.onGround;
}

void actIdleLike(const Player& player, float dt)
{
	if (!s_b.onGround)
		gravity(dt);
	s_b.vx = 0.0f;
	setAnim(FB_IDLE);
	if (s_b.idleT == 0)
		s_b.idleT = s_b.firstDone ? ticks(FB_TIMER_IDLE_TIMER) : FIRST_DELAY;
	s_b.flip = player.x >= s_b.x;
}

void actMoveToWall(const Player& player)
{
	if (s_b.pb.frame != 6 || s_b.anim != FB_TELEPORT_OUT)
		return;
	hide();
	const bool left = wallLeft(), right = wallRight();
	if ((!left && !right) || s_b.y > arenaWallY())
	{
		if (s_b.x < arenaMiddleX())
			lerpV(s_b.vx, left ? 0.0f : -FB_WALK_SPEED);
		else
			lerpV(s_b.vx, right ? 0.0f : FB_WALK_SPEED);
		if (s_b.y > arenaWallY())
			lerpV(s_b.vy, -FB_WALK_SPEED);
		else
			s_b.vy = 0.0f;
		return;
	}
	s_b.vx = s_b.vy = 0.0f;
	s_b.action = Action::SpawnBabies;
	s_b.y = arenaWallY();
	if (player.x < arenaMiddleX())
	{
		s_b.flip = true;
		s_b.x = arenaMiddleX() + FB_WALL_RIGHT_OFFSET;
	}
	else
	{
		s_b.flip = false;
		s_b.x = arenaMiddleX() - FB_WALL_LEFT_OFFSET;
	}
	show();
	setAnim(FB_TELEPORT_WALL_IN);
	fireSfx();
}

void actHover(float dt)
{
	if (s_b.anim != FB_TELEPORT_OUT || s_b.pb.frame != 6)
		return;
	hide();
	if (fabsf(s_b.x - arenaMiddleX()) < 5.0f && fabsf(s_b.y - arenaOffFloorY()) < 5.0f)
	{
		s_b.vx = s_b.vy = 0.0f;
		setAnim(FB_TELEPORT_IN_HOVER);
		fireSfx();
		show();
		s_b.action = Action::StartIdleHover;
		return;
	}
	if (s_b.x < arenaMiddleX())
		lerpV(s_b.vx, FB_WALK_SPEED);
	else if (s_b.x > arenaMiddleX())
		lerpV(s_b.vx, -FB_WALK_SPEED);
	if (s_b.y < arenaOffFloorY())
		lerpV(s_b.vy, FB_WALK_SPEED);
	else if (s_b.y > arenaOffFloorY())
		lerpV(s_b.vy, -FB_WALK_SPEED);
	(void)dt;
}

void actHoverAttack(const Player& player)
{
	const int dir = player.x < arenaMiddleX() ? -1 : 1;
	hoverShot(dir);
	s_b.attackDir = dir;
	const bool alt = (dir == -1) == s_b.flip;
	setAnim(alt ? FB_HOVER_ATTACK2 : FB_HOVER_ATTACK);
	s_b.action = Action::HoverIdle;
}

void actDash(float dt)
{
	(void)dt;
	switch (s_b.action)
	{
		case Action::StartDash:
			if (wallLeft())
				s_b.dashDir = 1;
			else if (wallRight())
				s_b.dashDir = -1;
			else
				s_b.dashDir = (s_pl->x + 12.0f <= s_b.x) ? -1 : 1;
			s_b.flip = s_b.dashDir == 1;
			setAnim(FB_PRE_DASH);
			s_b.action = Action::StartDash2;
			break;
		case Action::StartDash2:
			if (s_b.pb.frame == 3)
			{
				s_b.action = Action::Dashing;
				audioPlaySfx(SFX_ENEMY_SOUND5);
				setAnim(FB_DASH);
				s_b.protect = true;
			}
			break;
		default:
			if ((s_b.dashDir == -1 && !wallLeft()) || (s_b.dashDir == 1 && !wallRight()))
				s_b.vx += (FB_DASH_SPEED * s_b.dashDir - s_b.vx) * 0.1f;
			else
			{
				s_b.vx = 0.0f;
				s_b.action = Action::Idle;
				setAnim(FB_IDLE);
				s_b.protect = false;
			}
			break;
	}
}

void actFireBlast()
{
	if (s_b.anim != FB_START_BLAST && s_b.anim != FB_SUMMON_BLAST)
		setAnim(FB_START_BLAST);
	else if (s_b.anim == FB_START_BLAST && s_b.pb.frame == 3)
	{
		setAnim(FB_SUMMON_BLAST);
		s_b.protect = true;
	}
	if (s_b.blastActT == 0)
	{
		s_b.blastActT = ticks(FB_TIMER_FIRE_BLAST_ACTION_TIMER);
		s_b.blastDir = s_b.x > arenaMiddleX() ? -1 : 1;
	}
	if (s_b.blastT == 0)
		s_b.blastT = ticks(FB_TIMER_FIRE_BLAST_TIMER);
}

} // namespace

int randomRange(int low, int high)
{
	s_random = s_random * 1664525u + 1013904223u;
	return low + (int)((s_random >> 16) % (unsigned)(high - low + 1));
}

void setAnim(FireBossAnim id)
{
	if (s_b.anim != id)
	{
		s_b.anim = id;
		s_b.pb = { 0, 0, true };
	}
}

void advance(Playback& pb, int id)
{
	pb.entered = false;
	const FireBossClip& clip = fireBossClips[id];
	if (++pb.ticks < fireBossFrames[clip.start + pb.frame].ticks)
		return;
	pb.ticks = 0;
	if (pb.frame + 1 < clip.count)
	{
		++pb.frame;
		pb.entered = true;
	}
	else if (clip.loop)
	{
		pb.frame = 0;
		pb.entered = true;
	}
}

static float groundRow()
{
	const int start = (int)floorf(s_b.y) - 4;
	float best = (float)STAGE_NO_ROW;
	const int columns[] = { (int)floorf(s_b.x) - 10, (int)floorf(s_b.x), (int)floorf(s_b.x) + 10 };
	for (int column : columns)
	{
		const int row = worldColumnFloor(column, start);
		if (row != STAGE_NO_ROW && (float)row < best)
			best = (float)row;
	}
	return best;
}

void moveBoss(float dt)
{
	float nx = s_b.x + s_b.vx * dt;
	if (nx != s_b.x && worldBoxSolid(nx - HALF_W, s_b.y - BODY_H + 4.0f, nx + HALF_W, s_b.y - 2.0f))
		s_b.vx = 0.0f;
	else
		s_b.x = nx;
	if (s_b.vy >= 0.0f)
	{
		const float floor = groundRow();
		const float next = s_b.y + s_b.vy * dt;
		if (floor != (float)STAGE_NO_ROW && floor <= next + 0.01f)
		{
			s_b.y = floor;
			s_b.vy = 0.0f;
			s_b.onGround = true;
			return;
		}
		s_b.y = next;
		s_b.onGround = false;
		return;
	}
	s_b.y += s_b.vy * dt;
	s_b.onGround = false;
}

void enterDying()
{
	s_b.phase = Phase::Dying;
	s_b.phaseTicks = 0;
	s_b.protect = false;
	s_b.visible = true;
	s_b.vx = s_b.vy = 0.0f;
	setAnim(s_b.defeatedBySaber ? FB_DYING_SABER : FB_DYING);
	fxBossDied();
}

void fightTick(const Player& player, float dt)
{
	if (s_b.invuln > 0)
		--s_b.invuln;
	if (s_b.hp <= 0)
	{
		enterDying();
		return;
	}
	if (s_b.vx < 0.0f)
		s_b.flip = false;
	else if (s_b.vx > 0.0f)
		s_b.flip = true;
	tickTimers();

	bool landed = false;
	switch (s_b.action)
	{
		case Action::Idle:
			actIdleLike(player, dt);
			break;
		case Action::MoveToWall:
			actMoveToWall(player);
			break;
		case Action::SpawnBabies:
			if (s_b.pb.frame == 5 && s_b.anim == FB_TELEPORT_WALL_IN)
			{
				setAnim(FB_ON_WALL);
				if (s_b.baby1T == 0)
				{
					s_b.action = Action::Spawning;
					setAnim(FB_SPAWN_BABIES);
					if (player.hp > 0)
					{
						s_b.baby1T = ticks(FB_TIMER_SPAWN_BABY1_TIMER);
						spawnBaby(70.0f);
					}
				}
			}
			break;
		case Action::ReturnToSpawn:
			if (s_b.anim == FB_TELEPORT_OUT_WALL && s_b.pb.frame == 5)
			{
				fallToSpawnSide(player, dt, landed);
				if (landed)
				{
					show();
					setAnim(FB_TELEPORT_IN);
					fireSfx();
					s_b.vx = 0.0f;
					s_b.action = Action::ReturnToIdle;
				}
			}
			break;
		case Action::ReturnToIdle:
			if (s_b.pb.frame == 4)
				s_b.action = Action::Idle;
			break;
		case Action::Hover:
			actHover(dt);
			break;
		case Action::StartIdleHover:
			if (s_b.pb.frame == 6)
			{
				setAnim(FB_HOVER);
				if (s_b.lavaCdT == 0)
					s_b.action = Action::StartRisingLava;
				else if (s_b.hoverT == 0)
					s_b.hoverT = ticks(FB_TIMER_HOVER_TIMER);
			}
			break;
		case Action::HoverAttack:
			actHoverAttack(player);
			break;
		case Action::HoverIdle:
			hoverShot(s_b.attackDir);
			break;
		case Action::StartRisingLava:
			startLava();
			s_b.lavaT = ticks(FB_TIMER_RISING_LAVA_TIMER);
			s_b.partT = ticks(FB_TIMER_RISING_LAVA_PARTICLES_TIMER);
			s_b.action = Action::RisingLava;
			break;
		case Action::RisingLava:
			setAnim(FB_HOVER_LAVA);
			break;
		case Action::StopHover:
			if (s_b.anim == FB_TELEPORT_OUT_HOVER && s_b.pb.frame == 6)
			{
				fallToSpawnSide(player, dt, landed);
				if (landed)
				{
					setAnim(FB_TELEPORT_IN);
					fireSfx();
					show();
					s_b.action = Action::EndHover;
				}
			}
			break;
		case Action::EndHover:
			if (s_b.pb.frame == 6)
				s_b.action = Action::Idle;
			break;
		case Action::StartDash:
		case Action::StartDash2:
		case Action::Dashing:
			actDash(dt);
			break;
		case Action::FireBlast:
			actFireBlast();
			break;
		default:
			break;
	}
	advance(s_b.pb, s_b.anim);
	moveBoss(dt);
}

} // namespace fireBoss
