#include "boss_sigma1_vile_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "collision_rect.h"
#include "dialog.h"
#include "game_state.h"
#include "props.h"
#include "sigma1_stage.h"
#include "vfx.h"

namespace sigma1::vileBoss {

State g_vile;

namespace {

constexpr int CONTACT_DAMAGE = 4;
constexpr int PUNCH_DAMAGE = 6;
constexpr int SHOT_DAMAGE = 4;
constexpr int CONTACT_COOLDOWN = 48;
constexpr int START_WALK_TICKS = 60;
constexpr int IDLE_TICKS = 30;
constexpr int SHOT_DELAY_TICKS = 18;
constexpr int DASH_SMOKE_TICKS = 3;
constexpr int SHOT_LIFE_TICKS = 180;
constexpr int DYING_EXPLODE_TICKS = 240;
constexpr int POST_WHITE_DELAY_TICKS = 22; // sigma1_level.tscn midBossDefeated: 7.367s - 7.000s after white fade-out

constexpr float WALK_SPEED = 150.0f;
constexpr float DASH_SPEED = 300.0f;
constexpr float JUMP_VELOCITY = -200.0f;
constexpr float JUMP_HEIGHT = -70.0f;
constexpr float GRAVITY = 700.0f;
constexpr float MAX_GRAVITY_SPEED = 500.0f;
constexpr float VILE_SHOT_SPEED = 115.0f;
constexpr float BODY_HALF_W = 21.0f;
constexpr float BODY_FEET_Y = 32.0f; // CapsuleShape2D pos(0, 1) radius=21 height=62 -> bottom +32
constexpr float HURT_HALF_W = 22.0f;
constexpr float HURT_HALF_H = 29.0f;
constexpr float HURT_OFFSET_Y = -2.0f;
constexpr float PUNCH_OFFSET_X = 39.0f;
constexpr float PUNCH_OFFSET_Y = 1.0f;
constexpr float PUNCH_HALF_W = 16.0f;
constexpr float PUNCH_HALF_H = 10.0f;
constexpr float DEATH_STOP_X = VB_SPAWN_X - 160.0f; // 1975.0f

u32 s_rng = 0x51a11337u;

unsigned randomBelow(unsigned count)
{
	s_rng = s_rng * 1664525u + 1013904223u;
	return (s_rng >> 8) % count;
}

bool advanceClip(SpriteAnim& anim)
{
	return animAdvance(anim, vileBossAnims, vileBossSteps, VB_TICK_UNITS);
}

void setPhase(Phase p)
{
	g_vile.phase = p;
	g_vile.ticks = 0;
}

void clearShots()
{
	for (VileShot& s : g_vile.shots)
		s.active = false;
	g_vile.shot2Timer = 0;
	g_vile.shot3Timer = 0;
}

void spawnShot(int spawnType)
{
	for (VileShot& s : g_vile.shots)
	{
		if (s.active)
			continue;
		s = {};
		s.active = true;
		s.direction = g_vile.direction;
		s.spawnType = spawnType;
		s.life = SHOT_LIFE_TICKS;
		s.x = g_vile.x + (g_vile.direction < 0 ? -29.0f : 7.0f);
		s.y = g_vile.y - 35.0f;
		s.anim = { VB_SHOT, 0, 0 };
		cameraShake(1.5f);
		audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
		return;
	}
}

void spawnLandingSmoke()
{
	if (g_vile.smallSmokeAnim < 0)
		return;
	const int len = vfxAnimLength(g_vile.smallSmokeAnim);
	vfxSpawn(g_vile.smallSmokeAnim, g_vile.x - 45.0f, g_vile.y + 48.0f, 0.0f, 0.0f, false, len);
	vfxSpawn(g_vile.smallSmokeAnim, g_vile.x - 4.0f, g_vile.y + 48.0f, 0.0f, 0.0f, false, len);
}

void spawnDashSmoke()
{
	if (g_vile.dashSmokeAnim < 0)
		return;
	const float sx = g_vile.x - 22.0f + (g_vile.direction > 0 ? -20.0f : 0.0f);
	const float sy = g_vile.y + 30.0f;
	vfxSpawn(g_vile.dashSmokeAnim, sx, sy, 0.0f, 0.0f, g_vile.direction < 0, vfxAnimLength(g_vile.dashSmokeAnim));
	g_vile.dashSmokeTimer = DASH_SMOKE_TICKS;
}

void spawnVentSmoke()
{
	const float dx0 = g_vile.direction < 0 ? -50.0f : -17.0f;
	const float dx1 = g_vile.direction < 0 ? -66.0f : -33.0f;
	const float offsets[2] = { dx0, dx1 };
	for (float dx : offsets)
	{
		for (VentSmoke& v : g_vile.vents)
		{
			if (v.active)
				continue;
			v.active = true;
			v.flip = g_vile.direction < 0;
			v.x = g_vile.x + dx;
			v.y = g_vile.y + 15.0f;
			v.anim = { VB_VENT_SMOKE, 0, 0 };
			break;
		}
	}
}

void playWalkingSfx()
{
	if (g_vile.body.id != VB_WALK)
		return;
	if (g_vile.body.frame == 0 && !g_vile.stepSfx0)
	{
		audioPlaySfx(SFX_SUIT_LAND);
		g_vile.stepSfx0 = true;
		g_vile.stepSfx4 = false;
	}
	else if (g_vile.body.frame == 4 && !g_vile.stepSfx4)
	{
		audioPlaySfx(SFX_HEAVY_STEP);
		g_vile.stepSfx4 = true;
		g_vile.stepSfx0 = false;
	}
	else if (g_vile.body.frame != 0 && g_vile.body.frame != 4)
	{
		if (g_vile.body.frame > 0 && g_vile.body.frame < 4)
			g_vile.stepSfx0 = false;
		if (g_vile.body.frame > 4)
			g_vile.stepSfx4 = false;
	}
}

bool leftWallHit()
{
	return g_vile.x - 29.0f <= VB_ARENA_LEFT;
}

bool rightWallHit()
{
	return g_vile.x + 28.0f >= VB_ARENA_RIGHT;
}

bool playerInFront(const Player& player)
{
	const collision::Rect pr = collision::playerRect(player);
	if (g_vile.direction > 0)
	{
		// rightRayCast: (15, -23) -> (33, 26)
		const collision::Rect ray = { g_vile.x + 15.0f, g_vile.y - 23.0f, g_vile.x + 33.0f, g_vile.y + 26.0f };
		return collision::overlap(pr, ray);
	}
	// leftRayCast: (-16, -22) -> (-31, 29)
	const collision::Rect ray = { g_vile.x - 31.0f, g_vile.y - 22.0f, g_vile.x - 16.0f, g_vile.y + 29.0f };
	return collision::overlap(pr, ray);
}

bool playerAbove(const Player& player)
{
	const collision::Rect pr = collision::playerRect(player);
	const collision::Rect up = { g_vile.x - 26.0f, g_vile.y - 232.0f, g_vile.x + 26.0f, g_vile.y - 38.0f };
	return collision::overlap(pr, up);
}

void moveBody(float dt, bool clampArena)
{
	if (!g_vile.onGround && g_vile.vy < MAX_GRAVITY_SPEED)
		g_vile.vy = std::min(g_vile.vy + GRAVITY * dt, MAX_GRAVITY_SPEED);

	g_vile.x += g_vile.vx * dt;
	g_vile.y += g_vile.vy * dt;

	if (clampArena)
	{
		const float minX = VB_ARENA_LEFT + BODY_HALF_W;
		const float maxX = VB_ARENA_RIGHT - BODY_HALF_W;
		if (g_vile.x < minX)
		{
			g_vile.x = minX;
			g_vile.vx = 0.0f;
		}
		else if (g_vile.x > maxX)
		{
			g_vile.x = maxX;
			g_vile.vx = 0.0f;
		}
	}

	const float minY = VB_CEILING_Y + 32.0f;
	if (g_vile.y < minY)
	{
		g_vile.y = minY;
		if (g_vile.vy < 0.0f)
			g_vile.vy = 0.0f;
	}

	const float floorY = VB_FLOOR_Y - BODY_FEET_Y;
	if (g_vile.y >= floorY)
	{
		g_vile.y = floorY;
		if (g_vile.vy > 0.0f)
			g_vile.vy = 0.0f;
		g_vile.onGround = true;
	}
	else
	{
		g_vile.onGround = false;
	}
}

void pickWallEscapeAttack()
{
	if (randomBelow(2) == 0)
	{
		g_vile.action = Action::Jump;
		g_vile.jumpStartY = g_vile.y;
		g_vile.jumping = true;
		g_vile.justShot = false;
		g_vile.landFxDone = false;
		if (leftWallHit() && g_vile.direction == 1)
			g_vile.direction = -1;
		else if (rightWallHit() && g_vile.direction == -1)
			g_vile.direction = 1;
	}
	else
	{
		g_vile.action = Action::JumpStraight;
		g_vile.jumpStartY = g_vile.y;
		g_vile.jumping = true;
		g_vile.landFxDone = false;
	}
}

void pickRandomAction(bool inFront, bool wallFront)
{
	if (!g_vile.onGround)
		return;
	if (wallFront)
	{
		g_vile.action = Action::Idle;
		return;
	}
	// first_action = "dashPunch" in vile_ride_armour.tscn (valid when !playerInFront).
	if (!g_vile.firstActionDone && !inFront)
	{
		g_vile.firstActionDone = true;
		g_vile.action = Action::DashPunch;
		g_vile.dashSoundPossible = true;
		return;
	}

	const unsigned r = randomBelow(3);
	if (inFront)
	{
		if (r <= 1)
			g_vile.action = Action::Punch;
		else
		{
			g_vile.action = Action::Jump;
			g_vile.jumpStartY = g_vile.y;
			g_vile.jumping = true;
			g_vile.justShot = false;
			g_vile.landFxDone = false;
		}
	}
	else
	{
		if (r == 0)
			g_vile.action = Action::Walk;
		else if (r == 1)
			g_vile.action = Action::Dash;
		else
		{
			g_vile.action = Action::DashPunch;
			g_vile.dashSoundPossible = true;
		}
	}
}

void updateShotsAndVents(float dt)
{
	for (VileShot& s : g_vile.shots)
	{
		if (!s.active)
			continue;
		if (--s.life <= 0)
		{
			s.active = false;
			continue;
		}
		const float targetVx = s.direction * VILE_SHOT_SPEED;
		const float targetVy = s.spawnType == 0 ? (VILE_SHOT_SPEED * 0.5f)
		                                        : (s.spawnType == 1 ? 0.0f : -VILE_SHOT_SPEED * 0.5f);
		s.vx += (targetVx - s.vx) * 0.8f;
		s.vy += (targetVy - s.vy) * 0.8f;
		s.x += s.vx * dt;
		s.y += s.vy * dt;
		s.angle += 300.0f * dt;
		advanceClip(s.anim);
		if (s.x < VB_ARENA_LEFT - 16.0f || s.x > VB_ARENA_RIGHT + 16.0f ||
		    s.y > VB_FLOOR_Y + 8.0f || s.y < VB_CEILING_Y - 8.0f)
			s.active = false;
	}

	for (VentSmoke& v : g_vile.vents)
	{
		if (!v.active)
			continue;
		if (advanceClip(v.anim))
			v.active = false;
	}
}

void updateArrival(float dt)
{
	if (g_vile.walkingIntro)
	{
		animPlay(g_vile.body, VB_WALK);
		g_vile.vx += (-WALK_SPEED - g_vile.vx) * 0.8f;
		playWalkingSfx();
		if (g_vile.ticks >= START_WALK_TICKS)
		{
			g_vile.walkingIntro = false;
			g_vile.vx = 0.0f;
			animPlay(g_vile.body, VB_IDLE);
		}
	}
	moveBody(dt, false);
	advanceClip(g_vile.body);

	if (g_vile.ticks >= VB_DIALOG_DELAY_TICKS)
	{
		sigma1::closeTallDoor();
		if (!g_vile.dialogSeen)
		{
			dialogStart(sigma1VilePrefightDialog,
			            sizeof(sigma1VilePrefightDialog) / sizeof(*sigma1VilePrefightDialog));
			setPhase(Phase::Dialogue);
		}
		else
		{
			audioSetBgm(-1);
			setPhase(Phase::Intro);
		}
	}
}

void updateFight(const Player& player, float dt)
{
	if (g_vile.invuln > 0)
		--g_vile.invuln;
	if (g_vile.contactCooldown > 0)
		--g_vile.contactCooldown;
	if (g_vile.dashSmokeTimer > 0)
		--g_vile.dashSmokeTimer;

	if (g_vile.shot2Timer > 0 && --g_vile.shot2Timer == 0)
	{
		spawnShot(1);
		g_vile.shot3Timer = SHOT_DELAY_TICKS;
	}
	if (g_vile.shot3Timer > 0 && --g_vile.shot3Timer == 0)
		spawnShot(2);

	g_vile.punchActive = false;

	const float playerOriginX = player.x - PLAYER_GODOT_X_OFFSET;
	if (g_vile.action == Action::Idle)
	{
		if (g_vile.direction > 0 && playerOriginX < g_vile.x)
			g_vile.direction = -1;
		else if (g_vile.direction < 0 && playerOriginX > g_vile.x)
			g_vile.direction = 1;
	}

	const bool inFront = playerInFront(player);
	const bool wallFront = (g_vile.direction > 0 && rightWallHit()) || (g_vile.direction < 0 && leftWallHit());

	switch (g_vile.action)
	{
		case Action::Idle:
			animPlay(g_vile.body, VB_IDLE);
			g_vile.vx = 0.0f;
			if (playerAbove(player) && g_vile.onGround && (leftWallHit() || rightWallHit()))
			{
				g_vile.idleTimer = 0;
				pickWallEscapeAttack();
			}
			else if (g_vile.idleTimer <= 0)
			{
				g_vile.idleTimer = IDLE_TICKS;
			}
			else if (--g_vile.idleTimer == 0)
			{
				pickRandomAction(inFront, wallFront);
			}
			break;

		case Action::Walk:
			animPlay(g_vile.body, VB_WALK);
			if (inFront || wallFront)
			{
				g_vile.vx = 0.0f;
				pickRandomAction(inFront, wallFront);
			}
			else
			{
				g_vile.vx += (WALK_SPEED * g_vile.direction - g_vile.vx) * 0.8f;
				playWalkingSfx();
			}
			break;

		case Action::Dash:
			if (g_vile.body.id != VB_DASH)
			{
				animPlay(g_vile.body, VB_DASH);
				audioPlaySfx(SFX_VILE_DASH);
			}
			if (g_vile.dashSmokeTimer == 0)
				spawnDashSmoke();
			if (inFront || wallFront)
			{
				g_vile.vx = 0.0f;
				animPlay(g_vile.body, VB_END_DASH);
				pickRandomAction(inFront, wallFront);
			}
			else
			{
				g_vile.vx += (DASH_SPEED * g_vile.direction - g_vile.vx) * 0.8f;
			}
			break;

		case Action::DashPunch:
			if (g_vile.dashSoundPossible)
			{
				audioPlaySfx(SFX_VILE_DASH);
				g_vile.dashSoundPossible = false;
			}
			if (wallFront)
			{
				g_vile.vx = 0.0f;
				animPlay(g_vile.body, VB_END_DASH);
				g_vile.action = Action::Idle;
			}
			else
			{
				g_vile.vx += (DASH_SPEED * g_vile.direction - g_vile.vx) * 0.8f;
				const int prevFrame = g_vile.body.id == VB_DASH_PUNCH ? g_vile.body.frame : -1;
				animPlay(g_vile.body, VB_DASH_PUNCH);
				if (g_vile.dashSmokeTimer == 0)
					spawnDashSmoke();
				if (g_vile.body.frame == 1 && prevFrame != 1)
					audioPlaySfx(SFX_VILE_PUNCH);
				if (g_vile.body.frame > 0 && g_vile.body.frame < 4)
					g_vile.punchActive = true;
			}
			break;

		case Action::Jump:
		case Action::JumpStraight:
		{
			const bool backJump = g_vile.action == Action::Jump;
			if (g_vile.jumping)
			{
				const int prevFrame = g_vile.body.id == VB_JUMP ? g_vile.body.frame : -1;
				animPlay(g_vile.body, VB_JUMP);
				if (g_vile.body.frame == 1 && prevFrame != 1)
					audioPlaySfx(SFX_SUIT_JUMP);
			}
			if (g_vile.y > g_vile.jumpStartY + JUMP_HEIGHT && g_vile.jumping)
			{
				g_vile.vy += (JUMP_VELOCITY - g_vile.vy) * 0.8f;
				g_vile.vx = backJump ? (g_vile.vx + (WALK_SPEED * -g_vile.direction - g_vile.vx) * 0.8f) : 0.0f;
				if (backJump && !g_vile.justShot)
				{
					spawnShot(0);
					g_vile.shot2Timer = SHOT_DELAY_TICKS;
					g_vile.justShot = true;
				}
			}
			else if (g_vile.jumping)
			{
				g_vile.jumping = false;
			}
			else if (g_vile.onGround)
			{
				g_vile.vx = 0.0f;
				animPlay(g_vile.body, VB_LAND);
				if (g_vile.body.frame == 2 && !g_vile.landFxDone)
				{
					g_vile.landFxDone = true;
					audioPlaySfx(SFX_SUIT_LAND);
					cameraShake(1.0f);
					spawnLandingSmoke();
					spawnVentSmoke();
				}
				if (g_vile.body.id == VB_LAND && g_vile.body.frame == 8)
				{
					g_vile.action = Action::Idle;
					g_vile.justShot = false;
					g_vile.landFxDone = false;
				}
			}
			break;
		}

		case Action::Punch:
		{
			const int prevFrame = g_vile.body.id == VB_PUNCH ? g_vile.body.frame : -1;
			animPlay(g_vile.body, VB_PUNCH);
			g_vile.vx = 0.0f;
			if (g_vile.body.frame == 1 && prevFrame != 1)
				audioPlaySfx(SFX_VILE_PUNCH);
			if (g_vile.body.frame > 1 && g_vile.body.frame < 5)
				g_vile.punchActive = true;
			else if (g_vile.body.frame == 6)
				g_vile.action = Action::Idle;
			break;
		}
	}

	moveBody(dt, true);
	advanceClip(g_vile.body);
	if (g_vile.invuln > 0)
		advanceClip(g_vile.sparks);
	updateShotsAndVents(dt);
}

void updateDying(float dt)
{
	advanceClip(g_vile.sparks);
	if (g_vile.movingToDeathPos)
	{
		if (std::fabs(g_vile.x - DEATH_STOP_X) <= 3.0f)
		{
			g_vile.x = DEATH_STOP_X;
			g_vile.vx = 0.0f;
			g_vile.direction = -1;
			g_vile.movingToDeathPos = false;
			animPlay(g_vile.body, VB_DYING);
		}
		else if (g_vile.x < DEATH_STOP_X)
		{
			g_vile.direction = 1;
			animPlay(g_vile.body, VB_WALK);
			g_vile.vx += (WALK_SPEED - g_vile.vx) * 0.8f;
			playWalkingSfx();
		}
		else
		{
			g_vile.direction = -1;
			animPlay(g_vile.body, VB_WALK);
			g_vile.vx += (-WALK_SPEED - g_vile.vx) * 0.8f;
			playWalkingSfx();
		}
		moveBody(dt, true);
		advanceClip(g_vile.body);
		bossDeathSetCenter(g_vile.x, g_vile.y - 4.0f);
	}
	if (bossDeathFinished())
	{
		// Godot _boss_died() reveals VileSprite when dyingTimer finishes, while BossDeathWhite
		// fades out and lingering explosions finish before _mid_boss_defeated() opens the dialog.
		if (!g_vile.fleeVisible)
		{
			g_vile.movingToDeathPos = false;
			g_vile.fleeVisible = true;
			g_vile.fleeX = VB_VILE_FLEE_X;
			g_vile.fleeY = VB_VILE_FLEE_Y;
			g_vile.fleeFlip = true;
			g_vile.flee = { VB_VILE_FLEE_IDLE, 0, 0 };
			g_vile.fleeDashSfx = false;
			g_vile.ticks = 0;
		}
		advanceClip(g_vile.flee);
		if (bossDeathActive())
			g_vile.ticks = 0;
		else if (g_vile.ticks >= POST_WHITE_DELAY_TICKS)
			setPhase(Phase::PostFight);
	}
	updateShotsAndVents(dt);
}

void updateFleeing(float dt)
{
	if (g_vile.fleeFlip)
	{
		g_vile.fleeFlip = false;
		g_vile.fleeX += 16.0f;
	}
	if (g_vile.flee.id == VB_VILE_FLEE_IDLE)
	{
		animPlay(g_vile.flee, VB_VILE_FLEE_START_DASH);
	}
	else if (g_vile.flee.id == VB_VILE_FLEE_START_DASH && g_vile.flee.frame >= 4)
	{
		animPlay(g_vile.flee, VB_VILE_FLEE_DASHING);
		g_vile.fleeX += 300.0f * dt;
		if (!g_vile.fleeDashSfx)
		{
			g_vile.fleeDashSfx = true;
			audioPlaySfx(SFX_ENEMY_DASH);
		}
	}
	else if (g_vile.flee.id == VB_VILE_FLEE_DASHING)
	{
		g_vile.fleeX += 300.0f * dt;
		if (g_vile.fleeX > VB_VILE_FLEE_END_X)
		{
			g_vile.fleeVisible = false;
			setPhase(Phase::Exit);
			return;
		}
	}
	advanceClip(g_vile.flee);
}

} // namespace

void reset(bool clearDialogSeen)
{
	const bool seen = clearDialogSeen ? false : g_vile.dialogSeen;
	g_vile = {};
	g_vile.dialogSeen = seen;
	g_vile.hp = MAX_HP;
	g_vile.direction = -1;
	g_vile.body = { VB_WALK, 0, 0 };
	g_vile.sparks = { VB_SPARKS, 0, 0 };
	g_vile.flee = { VB_VILE_FLEE_IDLE, 0, 0 };
	g_vile.smallSmokeAnim = vfxFindAnim("smallSmoke");
	g_vile.dashSmokeAnim = vfxFindAnim("dashSmoke");
	s_rng = (u32)svcGetSystemTick();
}

void startEncounter()
{
	reset(false);
	audioStopLoops();
	audioSetBgm(-1);
	setPhase(Phase::Warning);
}

void startFlee()
{
	if (g_vile.phase == Phase::PostFight)
		setPhase(Phase::Fleeing);
}

bool active()
{
	return g_vile.phase != Phase::Dormant && g_vile.phase != Phase::Exit;
}

bool warningActive()
{
	return g_vile.phase == Phase::Warning;
}

bool locksControls()
{
	return g_vile.phase != Phase::Dormant && g_vile.phase != Phase::Fight && g_vile.phase != Phase::Exit;
}

bool freezesWorld()
{
	return g_vile.phase == Phase::Warning || g_vile.phase == Phase::Dialogue;
}

bool startedDying()
{
	return g_vile.phase == Phase::Dying;
}

bool deathFinished()
{
	return g_vile.phase == Phase::PostFight;
}

bool fleeFinished()
{
	return g_vile.phase == Phase::Exit;
}

bool talking()
{
	return g_vile.phase == Phase::Dialogue || g_vile.phase == Phase::PostFight;
}

void update(Player& player, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		clearShots();
		return;
	}
	if (g_vile.phase == Phase::Fight && worldFrozen)
		return;

	++g_vile.ticks;
	switch (g_vile.phase)
	{
		case Phase::Dormant:
		case Phase::Exit:
			break;

		case Phase::Warning:
			if (bossHud::updateWarning(g_vile.ticks))
			{
				g_vile.x = VB_SPAWN_X;
				g_vile.y = VB_FLOOR_Y - BODY_FEET_Y;
				g_vile.vx = g_vile.vy = 0.0f;
				g_vile.direction = -1;
				g_vile.onGround = true;
				g_vile.walkingIntro = true;
				animPlay(g_vile.body, VB_WALK);
				setPhase(Phase::Arrival);
			}
			break;

		case Phase::Arrival:
			updateArrival(dt);
			break;

		case Phase::Dialogue:
			advanceClip(g_vile.body);
			if (dialogFinished())
			{
				g_vile.dialogSeen = true;
				audioSetBgm(-1);
				setPhase(Phase::Intro);
			}
			break;

		case Phase::Intro:
			advanceClip(g_vile.body);
			if (bossHud::updateBarFill(g_vile.ticks, MAX_HP, g_vile.shownHp, 1))
			{
				g_vile.action = Action::Idle;
				g_vile.idleTimer = IDLE_TICKS;
				setPhase(Phase::Fight);
			}
			break;

		case Phase::Fight:
			updateFight(player, dt);
			break;

		case Phase::Dying:
			updateDying(dt);
			break;

		case Phase::PostFight:
			advanceClip(g_vile.flee);
			break;

		case Phase::Fleeing:
			updateFleeing(dt);
			break;
	}
}

void damagePlayer(Player& player)
{
	if (g_vile.phase != Phase::Fight || player.hp <= 0)
		return;

	for (VileShot& s : g_vile.shots)
	{
		if (!s.active)
			continue;
		if (collision::playerBodyOverlaps(player, { s.x - 6.0f, s.y - 6.0f, s.x + 6.0f, s.y + 6.0f }))
		{
			playerDamage(&player, SHOT_DAMAGE, s.x);
			s.active = false;
		}
	}

	if (g_vile.punchActive)
	{
		const float px = g_vile.x + (g_vile.direction > 0 ? PUNCH_OFFSET_X : -PUNCH_OFFSET_X);
		const float py = g_vile.y + PUNCH_OFFSET_Y;
		if (collision::playerBodyOverlaps(player, { px - PUNCH_HALF_W, py - PUNCH_HALF_H,
		                                            px + PUNCH_HALF_W, py + PUNCH_HALF_H }))
		{
			playerDamage(&player, PUNCH_DAMAGE, px);
			return;
		}
	}

	if (!g_vile.contactCooldown)
	{
		const float cy = g_vile.y + HURT_OFFSET_Y;
		if (collision::playerBodyOverlaps(player, { g_vile.x - HURT_HALF_W, cy - HURT_HALF_H,
		                                            g_vile.x + HURT_HALF_W, cy + HURT_HALF_H }))
		{
			const int before = player.hp;
			playerDamage(&player, CONTACT_DAMAGE, g_vile.x);
			if (player.hp < before)
				g_vile.contactCooldown = CONTACT_COOLDOWN;
		}
	}
}

void trace(BusterSweep& sweep)
{
	if (g_vile.phase != Phase::Fight)
		return;
	const float cy = g_vile.y + HURT_OFFSET_Y;
	sweep.test(g_vile.x - HURT_HALF_W, cy - HURT_HALF_H,
	           g_vile.x + HURT_HALF_W, cy + HURT_HALF_H,
	           BUSTER_VILE_BOSS, 0, g_vile.invuln > 0);
}

int hp(int)
{
	return g_vile.phase == Phase::Fight ? g_vile.hp : 0;
}

int shotDamage(int, const PlayerShot& shot)
{
	if (shot.kind == SHOT_NONE)
		return shot.damage;
	// vile_ride_armour.gd: weakness_to_train = true.
	if (shot.weapon == WEAPON_TRAIN)
		return (shot.kind == SHOT_TRAIN_CHARGED || shot.pierces) ? 8 : 6;
	if (shot.weapon != WEAPON_BUSTER)
	{
		switch (shot.kind)
		{
			case SHOT_FIRE_CHARGED:
			case SHOT_SWAMP_SHIELD:
			case SHOT_SNOW_CHARGED:
			case SHOT_DESERT_CHARGED:
			case SHOT_AIR_CHARGED:
			case SHOT_WATER_CHARGED:
			case SHOT_SPACE_SHIELD:
				return 3;
			default:
				return shot.pierces ? 3 : 2;
		}
	}
	switch (shot.kind)
	{
		case SHOT_CHARGE1: return 3;
		case SHOT_CHARGE2: return (gameState.upgradesUnlocked & UPGRADE_BUSTER) ? 5 : 4;
		case SHOT_CHARGE_BEAM: return 5;
		default: return shot.damage > 2 ? 3 : 2;
	}
}

void hit(int, int damage, WeaponId weapon)
{
	if (g_vile.phase != Phase::Fight || g_vile.invuln > 0)
		return;

	g_vile.hp = g_vile.hp > damage ? g_vile.hp - damage : 0;
	g_vile.invuln = INVULN_TICKS;
	g_vile.weakHit = weapon == WEAPON_TRAIN;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);

	if (g_vile.hp == 0)
	{
		clearShots();
		g_vile.vx = 0.0f;
		g_vile.vy = 10.0f;
		g_vile.punchActive = false;
		g_vile.movingToDeathPos = true;
		g_vile.deathStarted = true;
		audioStopLoops();
		animPlay(g_vile.body, VB_WALK);
		setPhase(Phase::Dying);
		// vile_ride_armour.gd: _boss_destroyed() triggers hitstop & BGM fade immediately on lethal hit.
		bossDeathStart(g_vile.x, g_vile.y - 4.0f, DYING_EXPLODE_TICKS, 48, true, true, false);
	}
}

} // namespace sigma1::vileBoss
