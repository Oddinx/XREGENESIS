/* Intro boss (Mega Man X1 highway boss): state, reset, the update flow and the Buster hooks.
 * The fight logic lives in boss_intro_fight.cpp and the drawing in boss_intro_draw.cpp. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "audio.h"
#include "boss_intro.h"
#include "boss_intro_data.h"
#include "boss_intro_internal.h"
#include "camera.h"
#include "props.h"
#include "stage.h"
#include "vfx.h"
#include "weapons.h"

namespace introboss {

Boss s_b;
Shot s_shots[MAX_SHOTS];
BigShot s_big[MAX_BIG_SHOTS];
Truck s_trucks[MAX_TRUCKS];
Playback s_shotAnim;
uint32_t s_random;
int s_smoke;
int s_warn = WARNING_TICKS;
int s_barFill;
int s_lastShown;

} // namespace introboss

using namespace introboss;

bool introBossLoad()
{
	if (!drawLoad())
		return false;
	s_smoke = vfxFindAnim("dashSmoke");
	return true;
}

void introBossExit()
{
	syncBodySolids(false);
	drawFree();
}

void introBossReset(bool past)
{
	audioStopLoops();
	s_b = {};
	s_b.phase = past ? Phase::Done : Phase::Dormant;
	s_b.orbHp = ORB_HP;
	s_b.gunHp[0] = s_b.gunHp[1] = GUN_HP;
	s_b.showGun[0] = s_b.showGun[1] = s_b.showOrb = s_b.showWheels = s_b.showFace = s_b.showBigGun = true;
	s_b.x = IB_SPAWN_X;
	s_b.y = IB_SPAWN_Y;
	s_random = 0x1B055EEDu;
	s_warn = WARNING_TICKS;
	s_barFill = s_lastShown = 0;
	s_shotAnim = {};
	for (Shot& shot : s_shots)
		shot = {};
	for (BigShot& shot : s_big)
		shot = {};
	for (Truck& truck : s_trucks)
		truck = {};
	syncTruckSolids();
	syncBodySolids(false);
}

bool introBossLocksControls()
{
	return s_b.phase == Phase::Warning;
}

void introBossUpdate(Player& player, float dt, int activeCheckpoint)
{
	if (player.hp <= 0 && s_b.phase != Phase::Fight)
		return;
	// The boss queries stage collision during its own turn, with its body unbound.
	syncBodySolids(false);
	if (s_warn < WARNING_TICKS)
	{
		++s_warn;
		if (s_warn == 12)
			audioSetBgm(-1);
		if (s_warn == 12 || s_warn == 94 || s_warn == 180)
			audioPlaySfx(SFX_WARNING);
	}
	updateShots(dt);
	updateTrucks(dt);
	++s_b.phaseTicks;
	const float originX = player.x - PLAYER_GODOT_X_OFFSET;
	switch (s_b.phase)
	{
		case Phase::Dormant:
			if (activeCheckpoint == 3 && player.hp > 0 &&
			    (player.y > IB_TRIGGER_Y || originX >= IB_TRIGGER_FAR_X) && originX > IB_TRIGGER_X)
			{
				s_b.phase = Phase::Warning;
				s_b.phaseTicks = 0;
				s_warn = 0;
			}
			break;
		case Phase::Warning:
			if (s_warn >= WARNING_TICKS)
				spawnBoss();
			break;
		case Phase::Fight:
			if (s_b.orbHp <= 0)
				startDying();
			else
				fightTick(player, dt);
			break;
		case Phase::Dying:
			updateDying();
			break;
		case Phase::Done:
			break;
	}
	syncBodySolids(s_b.phase == Phase::Fight && s_b.orbHp > 0);
}

void introBossDamagePlayer(Player& player)
{
	if (player.hp <= 0)
		return;
	constexpr float halfW = PLAYER_HITBOX_WIDTH * 0.5f;
	const float left = player.x - halfW, right = player.x + halfW;
	const float top = player.y - PLAYER_HITBOX_HEIGHT, bottom = player.y;

	if (s_b.phase == Phase::Fight && right > s_b.x - 75.0f && left < s_b.x + 84.0f &&
	    bottom > s_b.y - 100.5f && top < s_b.y - 3.5f)
		playerDamage(&player, BODY_DAMAGE, s_b.x);

	for (Shot& shot : s_shots)
	{
		if (shot.life <= 0)
			continue;
		const float dx = fmaxf(0.0f, fabsf(player.x - shot.x) - halfW);
		const float dy = fmaxf(0.0f, fabsf(player.y - PLAYER_HITBOX_HEIGHT * 0.5f - shot.y) -
		                       PLAYER_HITBOX_HEIGHT * 0.5f);
		if (dx * dx + dy * dy < 9.0f)
		{
			playerDamage(&player, SHOT_DAMAGE, shot.x);
			shot.life = 0;
		}
	}
	for (BigShot& shot : s_big)
	{
		if (shot.life <= 0)
			continue;
		const float dx = fmaxf(0.0f, fabsf(player.x - shot.x) - halfW);
		const float dy = fmaxf(0.0f, fabsf(player.y - PLAYER_HITBOX_HEIGHT * 0.5f - shot.y) -
		                       PLAYER_HITBOX_HEIGHT * 0.5f);
		if (dx * dx + dy * dy < 225.0f)
			playerDamage(&player, BIG_DAMAGE, shot.x);
	}
}

void introBossTraceBuster(BusterSweep& sweep)
{
	for (int i = 0; i < MAX_TRUCKS; ++i)
	{
		const Truck& truck = s_trucks[i];
		if (truck.life > 0 && truck.hp > 0)
			sweep.test(truck.x - 40.0f, truck.y - 17.0f, truck.x + 42.0f, truck.y + 17.0f, BUSTER_INTRO_BOSS, 4 + i, false);
	}
	if (s_b.phase != Phase::Fight)
		return;
	const float x = s_b.x, y = s_b.y;
	// ProtectedArea strips, the body block and the wall behind the orb deflect shots.
	sweep.test(x - 60.25f, y - 171.0f, x - 51.75f, y - 129.0f, BUSTER_INTRO_BOSS, 3, true);
	sweep.test(x - 60.25f, y - 89.75f, x - 51.75f, y - 68.25f, BUSTER_INTRO_BOSS, 3, true);
	sweep.test(x - 18.0f, y - 92.0f, x + 80.0f, y - 2.0f, BUSTER_INTRO_BOSS, 3, true);
	sweep.test(x - 18.0f, y - 403.0f, x - 10.0f, y - 91.0f, BUSTER_INTRO_BOSS, 3, true);
	sweep.testBoss(x - 47.0f, y - 127.0f, x - 11.0f, y - 91.0f,
	               BUSTER_INTRO_BOSS, 0, false, s_b.invuln > 0);
	if (!s_b.gunDead[0])
		sweep.test(x - 101.0f, y - 34.0f, x - 52.0f, y - 5.0f, BUSTER_INTRO_BOSS, 1, false);
	if (!s_b.gunDead[1])
		sweep.test(x - 93.0f, y - 66.5f, x - 45.0f, y - 37.5f, BUSTER_INTRO_BOSS, 2, false);
}

int introBossBusterHp(int slot)
{
	if (slot == 0)
		return s_b.orbHp;
	if (slot == 1 || slot == 2)
		return s_b.gunHp[slot - 1];
	if (slot >= 4 && slot < 4 + MAX_TRUCKS)
		return s_trucks[slot - 4].hp;
	return 0;
}

void introBossApplyBuster(int slot, int damage)
{
	audioPlaySfx(SFX_ENEMY_HIT);
	if (slot == 0)
	{
		s_b.orbHp -= damage;
		if (s_b.orbHp < 0)
			s_b.orbHp = 0;
		if (s_b.orbHp == 0)
			syncBodySolids(false);
		s_b.invuln = INVULN_TICKS;
		cameraShake(3.0f);
	}
	else if (slot >= 4 && slot < 4 + MAX_TRUCKS)
	{
		Truck& truck = s_trucks[slot - 4];
		truck.hp -= damage;
		truck.flash = 4;
	}
	else if (slot == 1 || slot == 2)
	{
		const int i = slot - 1;
		s_b.gunHp[i] -= damage;
		s_b.gunFlash[i] = GUN_FLASH_TICKS;
		if (s_b.gunHp[i] <= 0)
		{
			s_b.gunHp[i] = 0;
			killGun(i);
		}
	}
}

bool introBossDebug(char* out, int size)
{
	if (s_b.phase == Phase::Dormant || s_b.phase == Phase::Done)
		return false;
	static const char* const names[] = { "IDLE", "WARN", "FIGHT", "DYING", "DONE" };
	snprintf(out, size, "IB:%s %5d,%5d hp%2d %c d%+d", names[(int)s_b.phase], (int)s_b.x, (int)s_b.y,
	         s_b.orbHp, s_b.culled ? 'C' : 'V', s_b.dir);
	return true;
}
