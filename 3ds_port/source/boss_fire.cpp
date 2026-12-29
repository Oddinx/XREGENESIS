/* Fire boss (Arson Vulpine): state, load/reset, the phase machine, damage and the buster hooks.
 * The AI lives in boss_fire_fight.cpp, projectiles in boss_fire_fx.cpp, drawing in
 * boss_fire_draw.cpp. */
#include <3ds.h>
#include <math.h>

#include "audio.h"
#include "boss_death.h"
#include "boss_fire.h"
#include "boss_fire_internal.h"
#include "dialog.h"
#include "fire_boss_dialog.h"
#include "vfx.h"

namespace fireBoss {

Boss s_b;
const Player* s_pl;
uint32_t s_random;

namespace {

constexpr int FINAL_CHECKPOINT = 4;
// Match health_bar_boss.gd: 0.04 s per pip (64 * 0.04 s = 2.56 s = 154 ticks).
constexpr int INTRO_BAR_TICKS = ticks(MAX_HP * 0.04f);
constexpr int CLEAR_DELAY = 90;
constexpr WorldRect HURTBOX = { -19.0f, -46.0f, 19.0f, 0.0f };

void resetState()
{
	s_b = {};
	s_b.phase = Phase::Dormant;
	s_b.hp = MAX_HP;
	s_b.spawnX = FB_SPAWN_X;
	s_b.spawnY = FB_SPAWN_Y;
	s_b.minPlayerX = PLAYER_MIN_X;
	s_b.bgmTrack = 7;
	s_b.x = FB_SPAWN_X;
	s_b.y = FB_SPAWN_Y;
	s_b.anim = FB_TELEPORT_IN;
	s_b.pb = { 0, 0, true };
	s_b.previous = Action::Idle;
	s_b.visible = false;
	s_random = (uint32_t)svcGetSystemTick() ^ 0x4F1BBCDCu;
	if (s_random == 0)
		s_random = 0x4F1BBCDCu;
	fxReset();
}

bool overlaps(const Player& p, float l, float t, float r, float b)
{
	const float half = PLAYER_HITBOX_WIDTH * 0.5f;
	return p.x + half > l && p.x - half < r && p.y > t && p.y - PLAYER_HITBOX_HEIGHT < b;
}

void updateAppear()
{
	advance(s_b.pb, s_b.anim);
	if (s_b.anim == FB_TELEPORT_IN)
	{
		if (s_b.pb.frame == 2 && s_b.pb.entered)
			audioPlaySfx(SFX_FIRE3);
		if (s_b.pb.frame >= 6)
			setAnim(FB_IDLE);
	}
	else if (s_b.phaseTicks > 60)
	{
		if (s_b.rematch)
		{
			s_b.phase = Phase::Intro;
			s_b.phaseTicks = 0;
			audioSetBgm(-1);
			setAnim(FB_INTRO);
		}
		else
		{
			s_b.phase = Phase::Dialogue;
			s_b.phaseTicks = 0;
			audioSetBgm(9);
			dialogStart(FIRE_BOSS_DIALOG, (int)(sizeof(FIRE_BOSS_DIALOG) / sizeof(FIRE_BOSS_DIALOG[0])));
		}
	}
}

void updateIntro()
{
	advance(s_b.pb, s_b.anim);
	if (s_b.anim == FB_INTRO && s_b.pb.entered)
	{
		const int f = s_b.pb.frame;
		if (f == 7 || f == 15 || f == 23 || f == 31)
			audioPlaySfx(SFX_FIRE3);
	}
	const int shown = s_b.phaseTicks * MAX_HP / INTRO_BAR_TICKS;
	const int next = shown > MAX_HP ? MAX_HP : shown;
	if (next > s_b.barShown)
		audioPlaySfx(SFX_BAR_TICK);
	s_b.barShown = next;
	if (s_b.anim == FB_INTRO && s_b.pb.frame >= 35 && s_b.phaseTicks >= INTRO_BAR_TICKS)
	{
		setAnim(FB_IDLE);
		s_b.phase = Phase::Fight;
		s_b.phaseTicks = 0;
		s_b.action = Action::Idle;
		s_b.onGround = true;
		audioSetBgm(s_b.bgmTrack);
	}
}

void updateDying()
{
	if (!s_b.tankSpawned)
	{
		advance(s_b.pb, s_b.anim);
		if (s_b.pb.frame >= 2)
		{
			s_b.tankSpawned = true;
			vfxSpawnDebris(FB_TANK_RECT, s_b.x, s_b.y - 51.0f, 1, DEBRIS_FIRE_BOSS);
			bossDeathStart(s_b.x, s_b.y - 26.0f, 330, 48, true, true, !s_b.rematch);
		}
		return;
	}
	if (bossDeathSpriteHidden())
		s_b.visible = false;
	if (bossDeathFinished())
	{
		s_b.phase = Phase::Done;
		s_b.phaseTicks = 0;
	}
}

void updateBabyPlayer(Player& player)
{
	for (Baby& b : s_babies)
		if (b.active && overlaps(player, b.x - 10.0f, b.y - 32.0f, b.x + 10.0f, b.y))
			playerDamage(&player, BABY_DAMAGE, b.x);
}

} // namespace

} // namespace fireBoss

using namespace fireBoss;

bool fireBossLoad(TextureMemory memory)
{
	resetState();
	return drawLoad(memory);
}

void fireBossExit()
{
	drawFree();
}

void fireBossReset()
{
	audioStopLoops();
	resetState();
	cameraSetEncounterZone(nullptr, -1);
}

void fireBossStartRematch(const FireBossRematchArena& arena)
{
	bossDeathReset();
	resetState();
	s_b.rematch = true;
	s_b.spawnX = arena.spawnX;
	s_b.spawnY = arena.spawnY;
	s_b.minPlayerX = arena.minPlayerX;
	s_b.bgmTrack = arena.bgmTrack;
	s_b.x = arena.spawnX;
	s_b.y = arena.spawnY;
	s_b.phase = Phase::Warning;
	s_b.phaseTicks = 0;
	audioSetBgm(-1);
}

void fireBossClearRematch()
{
	audioStopLoops();
	resetState();
}

bool fireBossWarningActive()
{
	return s_b.phase == Phase::Warning;
}

bool fireBossFreezesWorld()
{
	return s_b.phase >= Phase::Warning && s_b.phase != Phase::Fight &&
	       s_b.phase != Phase::Done && (s_b.phase != Phase::Dying || !bossDeathActive());
}

bool fireBossRematchStartedDying()
{
	return s_b.rematch && s_b.phase == Phase::Dying;
}

bool fireBossRematchFinished()
{
	return s_b.rematch && s_b.phase == Phase::Done;
}

void fireBossOverrideInput(PlayerInput& input, const Player&)
{
	if (s_b.phase == Phase::RunIn)
	{
		input = {};
		input.scripted = true;
		input.right = 1;
	}
}

bool fireBossLocksControls()
{
	return s_b.phase == Phase::Warning || s_b.phase == Phase::Appear ||
	       s_b.phase == Phase::Dialogue || s_b.phase == Phase::Intro ||
	       s_b.phase == Phase::Dying || s_b.phase == Phase::Done;
}

void fireBossLimitPlayer(Player& player)
{
	if (player.hp > 0 && s_b.phase >= Phase::Appear && s_b.phase != Phase::Done && player.x < s_b.minPlayerX)
		player.x = s_b.minPlayerX;
}

bool fireBossStageClear()
{
	return !s_b.rematch && s_b.phase == Phase::Done && s_b.phaseTicks >= CLEAR_DELAY;
}

void fireBossUpdate(Player& player, float dt, int activeCheckpoint, bool worldFrozen)
{
	if (player.hp <= 0 && s_b.phase != Phase::Fight)
		return;
	s_pl = &player;
	++s_b.phaseTicks;
	if (!worldFrozen || s_b.phase != Phase::Fight)
		fxUpdate(dt);
	switch (s_b.phase)
	{
		case Phase::Dormant:
			if (!s_b.rematch && activeCheckpoint == FINAL_CHECKPOINT && player.hp > 0 && player.onGround &&
			    player.x > FB_RUN_IN_X)
			{
				s_b.phase = Phase::RunIn;
				s_b.phaseTicks = 0;
			}
			break;
		case Phase::RunIn:
			if (player.x >= FB_WARNING_X)
			{
				s_b.phase = Phase::Warning;
				s_b.phaseTicks = 0;
				audioSetBgm(-1);
			}
			break;
		case Phase::Warning:
			if (s_b.phaseTicks == 12 || s_b.phaseTicks == 94 || s_b.phaseTicks == 180)
				audioPlaySfx(SFX_WARNING);
			if (s_b.phaseTicks >= WARNING_TICKS)
			{
				s_b.phase = Phase::Appear;
				s_b.phaseTicks = 0;
				s_b.visible = true;
				s_b.flip = false;
				s_b.lavaCdT = ticks(FB_TIMER_LAVA_ATTACK_TIMER);
				setAnim(FB_TELEPORT_IN);
			}
			break;
		case Phase::Appear:
			if (s_b.lavaCdT > 0)
				--s_b.lavaCdT;
			updateAppear();
			break;
		case Phase::Dialogue:
			if (s_b.lavaCdT > 0)
				--s_b.lavaCdT;
			s_b.talking = dialogSpeakerTalking(DLG_ARSON);
			if (s_b.talking)
			{
				s_b.pb = { 0, 0, false };
				advance(s_b.mouthPb, FB_MOUTH);
			}
			else
			{
				s_b.mouthPb = { 0, 0, true };
				advance(s_b.pb, s_b.anim);
			}
			if (dialogFinished())
			{
				s_b.talking = false;
				s_b.phase = Phase::Intro;
				s_b.phaseTicks = 0;
				audioSetBgm(-1);
				setAnim(FB_INTRO);
			}
			break;
		case Phase::Intro:
			if (s_b.lavaCdT > 0)
				--s_b.lavaCdT;
			updateIntro();
			break;
		case Phase::Fight:
			if (!worldFrozen)
				fightTick(player, dt);
			break;
		case Phase::Dying:
			updateDying();
			break;
		case Phase::Done:
			break;
	}
}

void fireBossDamagePlayer(Player& player)
{
	if (player.hp <= 0 || s_b.phase == Phase::Dormant)
		return;
	if (s_b.phase == Phase::Fight)
	{
		if (s_b.visible && overlaps(player, s_b.x + HURTBOX.left, s_b.y + HURTBOX.top,
		                            s_b.x + HURTBOX.right, s_b.y + HURTBOX.bottom))
			playerDamage(&player, BODY_DAMAGE, s_b.x);
		for (Shot& s : s_shots)
		{
			if (s.life <= 0 || s.state != 1)
				continue;
			if (overlaps(player, s.x - FB_SHOT_RADIUS, s.y - FB_SHOT_RADIUS,
			             s.x + FB_SHOT_RADIUS, s.y + FB_SHOT_RADIUS))
			{
				playerDamage(&player, SHOT_DAMAGE, s.x);
				s.state = 2;
				s.pb = { 0, 0, true };
			}
		}
		for (const Blast& b : s_blasts)
			if (b.life > 0 && overlaps(player, b.x - FB_BLAST_HEIGHT * 0.5f, b.y - 12.0f,
			                           b.x + FB_BLAST_HEIGHT * 0.5f, b.y + 12.0f))
				playerDamage(&player, BLAST_DAMAGE, b.x);
		updateBabyPlayer(player);
	}
	if (s_lava.active && !s_lava.falling)
	{
		const WorldRect r = lavaHitRect();
		if (overlaps(player, r.left, r.top, r.right, r.bottom))
			playerDamage(&player, LAVA_DAMAGE, arenaMiddleX());
	}
}

void fireBossTraceBuster(BusterSweep& sweep)
{
	if (s_b.phase != Phase::Fight)
		return;
	if (s_b.visible)
		sweep.testBoss(s_b.x + HURTBOX.left, s_b.y + HURTBOX.top, s_b.x + HURTBOX.right,
		               s_b.y + HURTBOX.bottom, BUSTER_FIRE_BOSS, 0, s_b.protect, s_b.invuln > 0);
	for (int i = 0; i < MAX_BABIES; ++i)
	{
		const Baby& b = s_babies[i];
		if (b.active && b.hp > 0)
			sweep.test(b.x - 10.0f, b.y - 32.0f, b.x + 10.0f, b.y, BUSTER_FIRE_BOSS, 1 + i, false);
	}
}

int fireBossBusterHp(int index)
{
	return index == 0 ? s_b.hp : s_babies[index - 1].hp;
}

void fireBossApplyBuster(int index, int damage, WeaponId)
{
	audioPlaySfx(SFX_ENEMY_HIT);
	const int dealt = damage > 1 ? damage : 1;
	if (index > 0)
	{
		s_babies[index - 1].hp -= dealt;
		return;
	}
	if (s_b.hp <= 0)
		return;
	s_b.hp -= dealt;
	if (s_b.hp <= 0)
	{
		s_b.hp = 0;
		s_b.defeatedBySaber = weaponsApplyingSaberHit();
	}
	s_b.invuln = INVULN_TICKS;
	cameraShake(2.0f);
}
