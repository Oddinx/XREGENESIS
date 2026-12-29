/* Vile boss: state, load/reset, the phase machine and the cutscene flow. The fight logic lives in
 * boss_vile_fight.cpp and the drawing in boss_vile_draw.cpp. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "achievements.h"
#include "audio.h"
#include "boss_vile.h"
#include "boss_vile_data.h"
#include "camera.h"
#include "dialog.h"
#include "props.h"
#include "stage.h"
#include "stage_respawn.h"
#include "vfx.h"
#include "vile_dialog.h"
#include "weapons.h"
#include "boss_vile_internal.h"

namespace vile {

Vile s_v;
Shot s_shots[MAX_SHOTS];
Playback s_shotAnim;
uint32_t s_random;
int s_smoke;
int s_warn = WARNING_TICKS;
bool s_preDone, s_postDone;
bool s_zeroDone, s_zeroStarted, s_postStarted, s_xReady;
int s_outro, s_endTicks;

namespace {

constexpr int POSTFIGHT_DIALOG_TRACK = 3; // DialogSong
int s_musicDelay;
bool s_preStarted;
float s_exitBeamX, s_exitBeamY;
int s_exitBeamAge;

} // namespace

} // namespace vile

using namespace vile;

bool vileLoad()
{
	if (!drawLoad())
		return false;
	s_smoke = vfxFindAnim("dashSmoke");
	return true;
}

void vileExit()
{
	drawFree();
}

void vileReset()
{
	audioStopLoops();
	s_musicDelay = 0;
	s_preDone = s_postDone = false;
	s_preStarted = s_postStarted = false;
	s_zeroStarted = s_zeroDone = false;
	s_outro = s_endTicks = 0;
	s_exitBeamAge = -1;
	s_v = {};
	s_v.phase = Phase::Dormant;
	s_v.hp = MAX_HP;
	s_v.dir = -1;
	s_v.idleTimer = -1;
	s_v.canDashSmoke = true;
	s_v.animId = VILE_IDLE;
	s_v.anim = { 0, 0, true };
	s_v.x = VILE_SPAWN_X;
	s_v.y = VILE_SPAWN_Y;
	s_random = 0x5A17C0DEu;
	s_warn = WARNING_TICKS;
	s_shotAnim = {};
	for (Shot& shot : s_shots)
		shot = {};
	cameraSetEncounterZone(nullptr, -1);
}

void vileOverrideInput(PlayerInput& input, const Player& player)
{
	if (s_v.phase == Phase::Retreat || s_v.phase == Phase::Standoff)
	{
		// Godot walks X to 8600..8640 before the closing dialogue starts.
		const float originX = player.x - PLAYER_GODOT_X_OFFSET;
		input = {};
		input.scripted = true;
		s_xReady = (originX >= 8600.0f && originX <= 8640.0f) || s_v.phaseTicks > 240 + 300;
		if (originX < 8600.0f)
			input.right = 1;
		else if (originX > 8640.0f)
			input.left = 1;
		return;
	}
	if (s_v.phase == Phase::RunIn)
	{
		input = {};
		input.scripted = true;
		input.right = 1;
	}
}

bool vileLocksControls()
{
	// X walks to the dialogue spot under vileOverrideInput, so he is not frozen until he is there.
	if (s_v.phase == Phase::Retreat || s_v.phase == Phase::Standoff)
		return s_xReady;
	return s_v.phase == Phase::Intro || s_v.phase == Phase::Clear;
}

void vileLimitPlayer(Player& player)
{
	if (player.hp <= 0)
		return;
	if (s_v.phase == Phase::Standoff && s_xReady)
		player.facing = 1;
	if (s_v.phase == Phase::Dormant)
		return;
	if (player.x < PLAYER_MIN_X)
		player.x = PLAYER_MIN_X;
	else if (player.x > PLAYER_MAX_X)
		player.x = PLAYER_MAX_X;
}

static void updateDormant(Player& player, float originX)
{
	if (player.hp > 0 && player.onGround && originX > VILE_TRIGGER_X)
	{
		s_v.phase = Phase::RunIn;
		s_v.phaseTicks = 0;
	}
}

static void updateRunIn(Player& player, float originX)
{
	if (originX >= VILE_RUN_TARGET_X || s_v.phaseTicks >= RUN_IN_TICKS)
	{
		s_v.phase = Phase::Intro;
		s_v.phaseTicks = 0;
		s_v.visible = false;
		s_v.x = VILE_SPAWN_X;
		// Godot's spawn y drops him through the baked floor, so stand on X's floor.
		{
			const int floorRow = worldColumnFloor(8800, (int)player.y - 48);
			s_v.y = (floorRow != STAGE_NO_ROW ? (float)floorRow : player.y) - FEET;
		}
		s_warn = 0;
		s_preDone = s_preStarted = false;
		s_v.vy = 0.0f;
		s_v.onGround = true;
		s_v.dir = -1;
		propsSetTallDoor(false);
		playerHeal(&player, player.maxHp);
		cameraSetEncounterZone(&VILE_ARENA_ZONE, -1);
	}
}

static void updateIntro(Player& player, float dt)
{
	if (s_warn < WARNING_TICKS)
	{
		s_v.phaseTicks = 0;
		s_v.visible = false;
		return;
	}
	s_v.visible = true;
	propsSetTallDoor(s_v.x < VILE_TALL_DOOR_X - 24.0f);
	if (s_v.phaseTicks <= INTRO_WALK_TICKS)
	{
		setAnim(VILE_WALK);
		lerpVx(-VILE_WALK_SPEED);
		walkSfx();
	}
	else
	{
		if (!s_preDone)
		{
			if (!s_preStarted)
			{
				s_preStarted = true;
				dialogStart(VILE_DIALOG_PRE, (int)(sizeof(VILE_DIALOG_PRE) / sizeof(VileLine)));
			}
			else if (dialogFinished())
				s_preDone = true;
			s_v.phaseTicks = INTRO_WALK_TICKS + 1;
		}
		s_v.vx = 0.0f;
		setAnim(VILE_IDLE);
		faceTowards(player);
	}
	advance(s_v.anim, s_v.animId);
	physics(dt, false);
	if (s_v.phaseTicks >= INTRO_TICKS)
	{
		s_v.phase = Phase::Fight;
		s_musicDelay = 30;
		s_v.phaseTicks = 0;
		s_v.action = Action::Idle;
	}
}

static void updateFight(Player& player, float dt)
{
	if (s_musicDelay > 0 && --s_musicDelay == 0 && player.hp > 0)
		audioSetBgm(1);
	fightTick(player);
	advance(s_v.anim, s_v.animId);
	physics(dt, true);
}

static void updateRetreat(float dt)
{
	const float toTarget = VILE_RETREAT_X - s_v.x;
	if (fabsf(toTarget) <= 2.6f)
	{
		s_v.x = VILE_RETREAT_X;
		s_v.vx = 0.0f;
		setAnim(VILE_IDLE);
		if (s_v.dir == 1)
			flip();
		s_v.phase = Phase::Standoff;
		s_v.phaseTicks = 0;
	}
	else
	{
		if ((toTarget > 0.0f) != (s_v.dir == 1))
			flip();
		setAnim(VILE_WALK);
		lerpVx(VILE_WALK_SPEED * s_v.dir);
		walkSfx();
	}
	advance(s_v.anim, s_v.animId);
	physics(dt, false);
}

static void updateStandoff(float dt)
{
	if (!s_postDone)
	{
		if (!s_xReady)
		{
			advance(s_v.anim, s_v.animId);
			physics(dt, false);
			return;
		}
		if (!s_postStarted)
		{
			s_postStarted = true;
			if (s_v.loserIsX)
				dialogStart(VILE_DIALOG_VILE_WINS, (int)(sizeof(VILE_DIALOG_VILE_WINS) / sizeof(VileLine)));
			else
			{
				dialogStart(VILE_DIALOG_X_WINS, (int)(sizeof(VILE_DIALOG_X_WINS) / sizeof(VileLine)));
				achievementsUnlock(AchievementId::IntroVile);
			}
			if (!dialogSkipsStory())
				audioSetBgm(POSTFIGHT_DIALOG_TRACK);
		}
		else if (dialogFinished())
			s_postDone = true;
		s_v.phaseTicks = 0;
	}
	advance(s_v.anim, s_v.animId);
	physics(dt, false);
	if (s_v.phaseTicks >= STANDOFF_TICKS)
	{
		s_v.phase = Phase::Clear;
		s_v.phaseTicks = 0;
		propsSetTallDoor(false);
		if (s_v.dir == -1)
			flip();
	}
}

static void updateClear(float dt)
{
	// The tall door opens first; Vile only starts walking once it is open.
	if (s_v.phaseTicks <= DOOR_OPEN_TICKS)
	{
		setAnim(VILE_IDLE);
		s_v.vx = 0.0f;
	}
	else if (s_v.phaseTicks <= OUTRO_TICKS + DOOR_OPEN_TICKS)
	{
		setAnim(VILE_WALK);
		lerpVx(VILE_WALK_SPEED);
		walkSfx();
	}
	else
	{
		s_v.visible = false;
		s_v.vx = 0.0f;
	}
	advance(s_v.anim, s_v.animId);
	physics(dt, false);
}

void vileUpdate(Player& player, float dt)
{
	if (player.hp <= 0 && s_v.phase != Phase::Fight)
		return;
	if (s_warn < WARNING_TICKS)
	{
		++s_warn;
		if (s_warn == 12)
			audioSetBgm(-1);
		if (s_warn == 12 || s_warn == 94 || s_warn == 180)
			audioPlaySfx(SFX_WARNING);
	}
	updateShots(dt);
	const float originX = player.x - PLAYER_GODOT_X_OFFSET;
	++s_v.phaseTicks;
	if (s_postDone && (s_v.phase == Phase::Standoff || s_v.phase == Phase::Clear))
		++s_outro;
	if (s_v.phase == Phase::Clear)
	{
		if (s_outro == OUTRO_DOOR_CLOSE)
			propsSetTallDoor(true);
		if (!s_zeroStarted && s_outro >= OUTRO_ZERO_START)
		{
			s_zeroStarted = true;
			dialogStart(VILE_DIALOG_OUTRO, (int)(sizeof(VILE_DIALOG_OUTRO) / sizeof(VileLine)));
		}
		else if (s_zeroStarted && !s_zeroDone && dialogFinished())
		{
			// intro_level.gd fades DialogSong out after the conversation with Zero.
			s_zeroDone = true;
			audioSetBgm(-1);
		}
		if (s_zeroDone)
			++s_endTicks;
		if (s_exitBeamAge >= 0)
			++s_exitBeamAge;
	}

	switch (s_v.phase)
	{
		case Phase::Dormant: updateDormant(player, originX); return;
		case Phase::RunIn: updateRunIn(player, originX); return;
		case Phase::Intro: updateIntro(player, dt); return;
		case Phase::Fight: updateFight(player, dt); return;
		case Phase::Retreat: updateRetreat(dt); return;
		case Phase::Standoff: updateStandoff(dt); return;
		case Phase::Clear: updateClear(dt); return;
	}
}

int vileOutroPose()
{
	if (!s_postDone)
		return 0;
	if (!s_zeroDone)
		return s_outro < OUTRO_KNEEL_TICKS ? 1 : 2;
	if (s_endTicks < END_STAND_TICKS)
		return 3;
	if (vileOutroTeleporting())
		return 4;
	return 0;
}

bool vileOutroTeleporting()
{
	return s_v.phase == Phase::Clear && s_zeroDone && s_endTicks >= END_TELEPORT_TICK && s_exitBeamAge < 0;
}

void vileUpdateOutroSprite(const Player& player, int frame, int lastFrame)
{
	if (!vileOutroTeleporting() || frame < lastFrame)
		return;
	s_exitBeamAge = 0;
	s_exitBeamX = player.x - PLAYER_GODOT_X_OFFSET + 22.0f;
	s_exitBeamY = player.y - 26.0f + 7.0f;
	audioPlaySfx(SFX_TELEPORT_OUT);
}

bool vileOutroPlayerHidden()
{
	return s_v.phase == Phase::Clear && s_exitBeamAge >= 0;
}

bool vileExitBeamPosition(float& x, float& y)
{
	if (!vileOutroPlayerHidden() || s_exitBeamAge >= END_BEAM_LIFETIME)
		return false;
	x = s_exitBeamX;
	y = s_exitBeamY - stageRespawn::BEAM_STEP * s_exitBeamAge;
	return true;
}

void vileDrawExitBeam()
{
	float x, y;
	if (vileExitBeamPosition(x, y))
		stageRespawn::drawTeleportBeam(x, y, gameStateIsZeroActive());
}

bool vileStageClear()
{
	return vileOutroPlayerHidden() && s_exitBeamAge >= END_RESULTS_TICKS;
}
