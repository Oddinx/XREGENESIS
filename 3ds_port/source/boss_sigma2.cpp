#include "boss_sigma2_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "audio_manifest.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "game_state.h"
#include "vfx.h"

namespace sigma2::boss {

State g_boss;

namespace {

constexpr int FIRST_PHASE_IN_TICKS = 90;  // sigma_boss2.tscn firstPhaseInTimer: 1.5 s
constexpr int IDLE_TICKS = 30;            // idleTimer: 0.5 s
constexpr int SPINNING_TICKS = 480;       // spinningTimer: 8.0 s
constexpr int DEFAULT_SHOT_TICKS = 30;    // shotTimer: 0.5 s (normal)
constexpr int BABY_PHASE_STEP_TICKS = 6;  // 0.1 s between babies
constexpr int CONTACT_DAMAGE = 4;
constexpr int CONTACT_COOLDOWN = 48;      // contactDamageTimer: 0.8 s
constexpr int DYING_EXPLODE_TICKS = 240;  // dyingTimer: 4.0 s
constexpr float BODY_HIT_RADIUS = 12.0f;  // Damage/CollisionShape2D radius 12

constexpr Action ACTION_MAP[7] = {
	Action::Attack1, Action::Attack2, Action::Attack3, Action::Attack4,
	Action::Attack5, Action::Attack6, Action::Attack7,
};

u32 s_rng = 0x51600002u;

void setPhase(Phase p)
{
	g_boss.phase = p;
	g_boss.ticks = 0;
}

void evalPosTrack(const Sigma2PosTrack& tr, float t, float length, int loopMode, float& outX, float& outY)
{
	if (tr.count <= 0)
		return;
	const Sigma2PosKey* keys = sigma2BossPosKeys + tr.start;
	if (tr.count == 1)
	{
		outX = keys[0].x;
		outY = keys[0].y;
		return;
	}

	const auto sampleCubic = [&](int i0, int i1, int i2, int i3, float u) {
		const float u2 = u * u;
		const float u3 = u2 * u;
		outX = 0.5f * ((2.0f * keys[i1].x) + (-keys[i0].x + keys[i2].x) * u +
		               (2.0f * keys[i0].x - 5.0f * keys[i1].x + 4.0f * keys[i2].x - keys[i3].x) * u2 +
		               (-keys[i0].x + 3.0f * keys[i1].x - 3.0f * keys[i2].x + keys[i3].x) * u3);
		outY = 0.5f * ((2.0f * keys[i1].y) + (-keys[i0].y + keys[i2].y) * u +
		               (2.0f * keys[i0].y - 5.0f * keys[i1].y + 4.0f * keys[i2].y - keys[i3].y) * u2 +
		               (-keys[i0].y + 3.0f * keys[i1].y - 3.0f * keys[i2].y + keys[i3].y) * u3);
	};

	const int n = tr.count;
	if (t <= keys[0].time)
	{
		if (loopMode == 1 && length > 0.0f)
		{
			const float lastT = keys[n - 1].time;
			const float span = (length - lastT) + keys[0].time;
			const float u = span > 0.0001f ? ((length - lastT) + t) / span : 1.0f;
			if (tr.interp == 2)
				sampleCubic(n - 2, n - 1, 0, 1 % n, u);
			else
			{
				outX = keys[n - 1].x + (keys[0].x - keys[n - 1].x) * u;
				outY = keys[n - 1].y + (keys[0].y - keys[n - 1].y) * u;
			}
			return;
		}
		outX = keys[0].x;
		outY = keys[0].y;
		return;
	}
	if (t >= keys[n - 1].time)
	{
		if (loopMode == 1 && length > 0.0f)
		{
			const float lastT = keys[n - 1].time;
			const float span = (length - lastT) + keys[0].time;
			const float u = span > 0.0001f ? (t - lastT) / span : 1.0f;
			if (tr.interp == 2)
				sampleCubic(n - 2, n - 1, 0, 1 % n, u);
			else
			{
				outX = keys[n - 1].x + (keys[0].x - keys[n - 1].x) * u;
				outY = keys[n - 1].y + (keys[0].y - keys[n - 1].y) * u;
			}
			return;
		}
		outX = keys[n - 1].x;
		outY = keys[n - 1].y;
		return;
	}
	for (int i = 0; i + 1 < n; ++i)
	{
		if (t <= keys[i + 1].time)
		{
			const float span = keys[i + 1].time - keys[i].time;
			const float u = span > 0.0001f ? (t - keys[i].time) / span : 1.0f;
			if (tr.interp == 2)
			{
				const int i0 = i > 0 ? i - 1 : (loopMode == 1 ? n - 1 : 0);
				const int i3 = (i + 2 < n) ? i + 2 : (loopMode == 1 ? (i + 2) % n : n - 1);
				sampleCubic(i0, i, i + 1, i3, u);
			}
			else
			{
				outX = keys[i].x + (keys[i + 1].x - keys[i].x) * u;
				outY = keys[i].y + (keys[i + 1].y - keys[i].y) * u;
			}
			return;
		}
	}
	outX = keys[n - 1].x;
	outY = keys[n - 1].y;
}

int evalFrameTrack(const Sigma2FrameTrack& tr, float t, int currentFrame)
{
	if (tr.count <= 0)
		return currentFrame;
	const Sigma2FrameKey* keys = sigma2BossFrameKeys + tr.start;
	int result = currentFrame;
	for (int i = 0; i < tr.count; ++i)
	{
		if (t >= keys[i].time)
			result = keys[i].frame;
		else
			break;
	}
	return result;
}

void disableAllLasers()
{
	g_boss.vertLasersActive = false;
	g_boss.horizLaserState = HorizLaserState::Off;
}

void phaseInBaby(int index)
{
	if (index < 0 || index >= S2B_BABY_COUNT)
		return;
	Baby& b = g_boss.babies[index];
	if (!b.alive)
		return;
	spawnPhaseFx(S2B_SPAWN_X + b.x, S2B_SPAWN_Y + b.y);
	audioPlaySfx(SFX_BABY_PHASE);
	b.visible = true;
}

void phaseOut(bool bossPhase)
{
	if (g_boss.phase == Phase::Dying || g_boss.phasedOut)
		return;
	g_boss.phasedOut = true;
	g_boss.phaseInNextBaby = S2B_BABY_COUNT;
	g_boss.phaseInDelay = 0;
	disableAllLasers();

	if (bossPhase)
	{
		g_boss.bodyVisible = false;
		animPlay(g_boss.body, S2B_PHASE_OUT);
		audioPlaySfx(SFX_PHASE_OUT);
		g_boss.shotTimer = 0;
		g_boss.shotLightTimer = 0;
	}
	for (Baby& b : g_boss.babies)
	{
		if (!b.alive)
			continue;
		spawnPhaseFx(S2B_SPAWN_X + b.x, S2B_SPAWN_Y + b.y);
		b.visible = false;
	}
}

void phaseIn(bool bossPhase)
{
	if (g_boss.phase == Phase::Dying || !g_boss.phasedOut)
		return;
	g_boss.phasedOut = false;
	disableAllLasers();

	if (bossPhase)
	{
		g_boss.bodyVisible = true;
		animPlay(g_boss.body, S2B_PHASE_IN);
		audioPlaySfx(SFX_SIGMA2_PHASE_IN);
	}
	// Baby 0 phases in immediately; babies 1..7 phase in 0.1 s (6 ticks) apart.
	phaseInBaby(0);
	g_boss.phaseInNextBaby = 1;
	g_boss.phaseInDelay = BABY_PHASE_STEP_TICKS;
}

void updatePhaseInQueue()
{
	if (g_boss.phaseInNextBaby >= S2B_BABY_COUNT)
		return;
	if (--g_boss.phaseInDelay <= 0)
	{
		phaseInBaby(g_boss.phaseInNextBaby++);
		g_boss.phaseInDelay = BABY_PHASE_STEP_TICKS;
	}
}

void triggerMethodEvent(int kind, bool allowPhaseIn)
{
	switch (kind)
	{
		case S2B_EV_PHASE_IN_BOSS:
			if (allowPhaseIn)
				phaseIn(true);
			break;
		case S2B_EV_PHASE_IN_BABIES:
			if (allowPhaseIn)
				phaseIn(false);
			break;
		case S2B_EV_ENABLE_VERT_LASERS:
			if (!g_boss.phasedOut && g_boss.phase == Phase::Fight)
			{
				g_boss.vertLasersActive = true;
				for (int i = 0; i < 5; ++i)
					g_boss.babies[i].vertLaser = { S2B_LASER_VERT, 0, 0 };
				audioPlaySfx(SFX_SIGMA2_LASER);
			}
			break;
		case S2B_EV_DISABLE_VERT_LASERS:
			g_boss.vertLasersActive = false;
			break;
		case S2B_EV_PREP_HORIZ_LASERS:
			if (!g_boss.phasedOut && g_boss.phase == Phase::Fight)
			{
				g_boss.horizLaserState = HorizLaserState::Prep;
				for (int i = 5; i < 8; ++i)
					g_boss.babies[i].horizLaser = { S2B_LASER_HORIZ_PREP, 0, 0 };
			}
			break;
		case S2B_EV_ENABLE_HORIZ_LASERS:
			if (!g_boss.phasedOut && g_boss.phase == Phase::Fight)
			{
				g_boss.horizLaserState = HorizLaserState::Active;
				for (int i = 5; i < 8; ++i)
					g_boss.babies[i].horizLaser = { S2B_LASER_HORIZ, 0, 0 };
				audioPlaySfx(SFX_SIGMA2_LASER);
			}
			break;
		case S2B_EV_DISABLE_HORIZ_LASERS:
			g_boss.horizLaserState = HorizLaserState::Off;
			break;
		default:
			break;
	}
}

void evaluateAnimState()
{
	const Sigma2AttackAnimDef& def = sigma2BossAttackAnims[g_boss.animId];
	evalPosTrack(sigma2BossPosTracks[def.posBase], g_boss.animTime, def.length, def.loopMode,
	             g_boss.bodyX, g_boss.bodyY);
	for (int i = 0; i < S2B_BABY_COUNT; ++i)
	{
		Baby& b = g_boss.babies[i];
		evalPosTrack(sigma2BossPosTracks[def.posBase + 1 + i], g_boss.animTime, def.length, def.loopMode,
		             b.x, b.y);
		b.frame = evalFrameTrack(sigma2BossFrameTracks[def.frameBase + i], g_boss.animTime, b.frame);
	}
}

void startAttackAnim(Sigma2AttackAnimId id, float speed, bool triggerZeroEvents)
{
	g_boss.animId = id;
	g_boss.animTime = 0.0f;
	g_boss.animSpeed = speed;
	g_boss.animPlaying = true;
	evaluateAnimState();
	if (triggerZeroEvents)
	{
		const Sigma2AttackAnimDef& def = sigma2BossAttackAnims[id];
		for (int i = 0; i < def.eventCount; ++i)
		{
			const Sigma2MethodEvent& ev = sigma2BossMethodEvents[def.eventStart + i];
			if (ev.time <= 0.0001f)
				triggerMethodEvent(ev.kind, true);
		}
	}
}

void updateAnimPlayer(float dt, bool allowPhaseIn)
{
	if (!g_boss.animPlaying)
		return;
	const Sigma2AttackAnimDef& def = sigma2BossAttackAnims[g_boss.animId];
	const float prevTime = g_boss.animTime;
	float nextTime = prevTime + dt * g_boss.animSpeed;

	bool wrapped = false;
	if (def.loopMode == 1 && def.length > 0.0f)
	{
		while (nextTime >= def.length)
		{
			nextTime -= def.length;
			wrapped = true;
		}
	}
	else if (nextTime > def.length)
	{
		nextTime = def.length;
	}

	g_boss.animTime = nextTime;
	evaluateAnimState();

	for (int i = 0; i < def.eventCount; ++i)
	{
		const Sigma2MethodEvent& ev = sigma2BossMethodEvents[def.eventStart + i];
		const bool crossed = wrapped
		                         ? (ev.time > prevTime || ev.time <= nextTime)
		                         : (ev.time > prevTime && ev.time <= nextTime);
		if (crossed)
			triggerMethodEvent(ev.kind, allowPhaseIn);
	}
}

void advanceBodyAndLasers()
{
	if (g_boss.bodyVisible)
	{
		const bool ended = advanceClip(g_boss.body);
		if (ended && g_boss.body.id == S2B_PHASE_IN)
			animPlay(g_boss.body, S2B_IDLE);
	}
	if (g_boss.vertLasersActive)
	{
		for (int i = 0; i < 5; ++i)
			if (g_boss.babies[i].alive && g_boss.babies[i].visible)
				advanceClip(g_boss.babies[i].vertLaser);
	}
	if (g_boss.horizLaserState != HorizLaserState::Off)
	{
		for (int i = 5; i < 8; ++i)
			if (g_boss.babies[i].alive && g_boss.babies[i].visible)
				advanceClip(g_boss.babies[i].horizLaser);
	}
}

bool anyVertBabyAlive()
{
	for (int i = 0; i < 5; ++i)
		if (g_boss.babies[i].alive)
			return true;
	return false;
}

bool anyHorizBabyAlive()
{
	for (int i = 5; i < 8; ++i)
		if (g_boss.babies[i].alive)
			return true;
	return false;
}

void checkAllBabiesDead()
{
	if (g_boss.allBabiesDead)
		return;
	if (!anyVertBabyAlive() && !anyHorizBabyAlive())
	{
		g_boss.allBabiesDead = true;
		g_boss.shotInterval = 12; // 0.2 s
		g_boss.playerSpeedAdder = 0.8f;
	}
}

void selectNextAction(const Player& player)
{
	int candidates[7];
	int count = 0;
	for (int i = 0; i < 7; ++i)
		if (i != g_boss.prevActionIndex)
			candidates[count++] = i;
	const int pick = candidates[randomBelow(count)];
	g_boss.prevActionIndex = pick;
	Action act = ACTION_MAP[pick];

	if ((act == Action::Attack2 || act == Action::Attack4) && !anyVertBabyAlive())
		act = Action::Attack6;
	else if ((act == Action::Attack3 || act == Action::Attack5) && !anyHorizBabyAlive())
		act = Action::Attack7;

	const float playerX = player.x - PLAYER_GODOT_X_OFFSET;
	const float centerX = S2B_SPAWN_X + S2B_CENTER_OFFSET_X;

	if (act == Action::Attack2 || act == Action::Attack4)
		act = playerX < centerX ? Action::Attack2 : Action::Attack4;
	if (act == Action::Attack6 || act == Action::Attack7)
		act = playerX < centerX ? Action::Attack7 : Action::Attack6;
	if (act == Action::Attack1 && std::fabs(playerX - centerX) < 50.0f)
		act = playerX < centerX ? Action::Attack7 : Action::Attack6;

	g_boss.action = act;
	g_boss.animPlaying = false;
	g_boss.spinningTimer = 0;
}

void runMainAttack(const Player& player, Sigma2AttackAnimId anim, float speed)
{
	if (g_boss.spinningTimer <= 0)
	{
		g_boss.shotTimer = g_boss.shotInterval;
		g_boss.spinningTimer = SPINNING_TICKS;
		if (!g_boss.phasedOut)
			animPlay(g_boss.body, S2B_IDLE);
		// sigma_boss_2.gd: animation_player.play(attack) continues without jumping if already playing attack1.
		if (!g_boss.animPlaying || g_boss.animId != anim)
			startAttackAnim(anim, speed, true);
		else
			g_boss.animSpeed = speed;
	}
	else
	{
		g_boss.animSpeed = speed;
		if (g_boss.shotTimer > 0 && --g_boss.shotTimer == 0)
		{
			if (!g_boss.phasedOut)
				spawnKillerShot(player);
			g_boss.shotTimer = g_boss.shotInterval;
		}
		if (--g_boss.spinningTimer == 0)
		{
			phaseOut(true);
			g_boss.action = Action::Idle;
		}
	}

	const float playerX = player.x - PLAYER_GODOT_X_OFFSET;
	g_boss.bodyFlip = (playerX + 10.0f) > (S2B_SPAWN_X + g_boss.bodyX);
}

void runLaserAttack(Sigma2AttackAnimId anim)
{
	const float speed = 1.5f + g_boss.playerSpeedAdder;
	if (!g_boss.animPlaying || g_boss.animId != anim)
		startAttackAnim(anim, speed, true);
	else
		g_boss.animSpeed = speed;

	const Sigma2AttackAnimDef& def = sigma2BossAttackAnims[anim];
	if (g_boss.animTime > def.length - 0.5f)
	{
		phaseOut(false);
		g_boss.action = Action::Idle;
	}
}

void updateFightLogic(const Player& player)
{
	if (g_boss.invuln > 0)
		--g_boss.invuln;
	if (g_boss.contactCooldown > 0)
		--g_boss.contactCooldown;
	if (g_boss.shotLightTimer > 0)
		--g_boss.shotLightTimer;
	for (Baby& b : g_boss.babies)
		if (b.invuln > 0)
			--b.invuln;

	switch (g_boss.action)
	{
		case Action::Idle:
			if (g_boss.idleTimer <= 0)
				g_boss.idleTimer = IDLE_TICKS;
			else if (--g_boss.idleTimer == 0)
			{
				if (!g_boss.phasedOut)
					phaseOut(true);
				selectNextAction(player);
			}
			break;
		case Action::Attack1:
			runMainAttack(player, S2B_ATK_ATTACK1, 2.8f);
			break;
		case Action::Attack2:
			runLaserAttack(S2B_ATK_ATTACK2);
			break;
		case Action::Attack3:
			runLaserAttack(S2B_ATK_ATTACK3);
			break;
		case Action::Attack4:
			runLaserAttack(S2B_ATK_ATTACK4);
			break;
		case Action::Attack5:
			runLaserAttack(S2B_ATK_ATTACK5);
			break;
		case Action::Attack6:
			runMainAttack(player, S2B_ATK_ATTACK6, 1.5f + g_boss.playerSpeedAdder);
			break;
		case Action::Attack7:
			runMainAttack(player, S2B_ATK_ATTACK7, 1.5f + g_boss.playerSpeedAdder);
			break;
	}

	checkAllBabiesDead();
}

} // namespace

unsigned randomBelow(unsigned count)
{
	s_rng = s_rng * 1664525u + 1013904223u;
	return (s_rng >> 8) % count;
}

void reset()
{
	g_boss = {};
	g_boss.hp = MAX_HP;
	g_boss.shotInterval = DEFAULT_SHOT_TICKS;
	g_boss.phasedOut = true;
	g_boss.phaseInNextBaby = S2B_BABY_COUNT;
	g_boss.body = { S2B_INTRO, 0, 0 };
	g_boss.bodyX = -1.0f;
	g_boss.bodyY = -5.0f;
	g_boss.mediumSmokeAnim = vfxFindAnim("mediumSmoke");
	for (int i = 0; i < S2B_BABY_COUNT; ++i)
	{
		Baby& b = g_boss.babies[i];
		b.alive = true;
		b.visible = false;
		b.hp = BABY_MAX_HP;
		b.frame = S2B_BABY_INIT_FRAMES[i];
		b.x = S2B_BABY_INIT_POS[i].x;
		b.y = S2B_BABY_INIT_POS[i].y;
		b.vertLaser = { S2B_LASER_VERT, 0, 0 };
		b.horizLaser = { S2B_LASER_HORIZ, 0, 0 };
	}
	s_rng = static_cast<u32>(svcGetSystemTick());
}

void startEncounter()
{
	bossDeathReset();
	reset();
	audioStopLoops();
	audioSetBgm(-1);
	setPhase(Phase::Warning);
}

bool active()
{
	return g_boss.phase != Phase::Dormant && g_boss.phase != Phase::Exit;
}

bool warningActive()
{
	return g_boss.phase == Phase::Warning;
}

bool locksControls()
{
	return g_boss.phase != Phase::Dormant && g_boss.phase != Phase::Fight;
}

bool freezesWorld()
{
	return g_boss.phase == Phase::Warning;
}

bool startedDying()
{
	return g_boss.phase == Phase::Dying;
}

void update(Player& player, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		if (g_boss.phase != Phase::Dormant)
		{
			clearShots();
			disableAllLasers();
		}
		return;
	}
	if (g_boss.phase == Phase::Fight && worldFrozen)
		return;

	++g_boss.ticks;
	switch (g_boss.phase)
	{
		case Phase::Dormant:
		case Phase::Exit:
			break;

		case Phase::Warning:
			if (bossHud::updateWarning(g_boss.ticks))
			{
				g_boss.action = Action::Attack1;
				g_boss.firstPhaseInTimer = FIRST_PHASE_IN_TICKS;
				startAttackAnim(S2B_ATK_ATTACK1, 2.5f, false);
				// sigma_boss_2.gd lines 117-122: when intro_completed is false and phased_out is true,
				// _phase_in(true) triggers immediately on the first physics tick after spawn.
				phaseIn(true);
				setPhase(Phase::BarFill);
			}
			break;

		case Phase::Intro:
			updateAnimPlayer(dt, false);
			updatePhaseInQueue();
			advanceBodyAndLasers();
			updateShotsAndFx(player, dt);
			if (--g_boss.firstPhaseInTimer <= 0)
			{
				phaseIn(true);
				setPhase(Phase::BarFill);
			}
			break;

		case Phase::BarFill:
			updateAnimPlayer(dt, false);
			updatePhaseInQueue();
			advanceBodyAndLasers();
			updateShotsAndFx(player, dt);
			// sigma2_level.tscn WarningLabel: boss_song3 = "FortressBossSong2" (FortressBoss2.ogg).
			if (bossHud::updateBarFill(g_boss.ticks, MAX_HP, g_boss.shownHp, FORTRESS_BOSS2_BGM_TRACK))
			{
				g_boss.action = Action::Attack1;
				g_boss.spinningTimer = 0;
				setPhase(Phase::Fight);
			}
			break;

		case Phase::Fight:
			updateFightLogic(player);
			updateAnimPlayer(dt, true);
			updatePhaseInQueue();
			advanceBodyAndLasers();
			updateShotsAndFx(player, dt);
			break;

		case Phase::Dying:
			advanceClip(g_boss.body);
			updateDyingBabies();
			updateShotsAndFx(player, dt);
			if (!g_boss.deathStarted)
			{
				g_boss.deathStarted = true;
				bossDeathStart(S2B_SPAWN_X + g_boss.bodyX, S2B_SPAWN_Y + g_boss.bodyY,
				               DYING_EXPLODE_TICKS, 48, true, true, true);
			}
			else if (bossDeathFinished())
			{
				gameStateCompleteSigma2();
				setPhase(Phase::Exit);
			}
			break;
	}
}

void damagePlayer(Player& player)
{
	if (g_boss.phase != Phase::Fight || player.hp <= 0)
		return;
	damagePlayerFromShotsAndBabies(player);
	if (g_boss.bodyVisible && !g_boss.contactCooldown)
	{
		const float bx = S2B_SPAWN_X + g_boss.bodyX;
		const float by = S2B_SPAWN_Y + g_boss.bodyY;
		if (collision::playerBodyOverlaps(player, { bx - BODY_HIT_RADIUS, by - BODY_HIT_RADIUS,
		                                            bx + BODY_HIT_RADIUS, by + BODY_HIT_RADIUS }))
		{
			const int before = player.hp;
			playerDamage(&player, CONTACT_DAMAGE, bx);
			if (player.hp < before)
				g_boss.contactCooldown = CONTACT_COOLDOWN;
		}
	}
}

void trace(BusterSweep& sweep)
{
	if (g_boss.phase != Phase::Fight)
		return;
	if (g_boss.bodyVisible)
	{
		const float bx = S2B_SPAWN_X + g_boss.bodyX;
		const float by = S2B_SPAWN_Y + g_boss.bodyY;
		sweep.test(bx - BODY_HIT_RADIUS, by - BODY_HIT_RADIUS,
		           bx + BODY_HIT_RADIUS, by + BODY_HIT_RADIUS,
		           BUSTER_SIGMA2_BOSS, INDEX_BODY, g_boss.invuln > 0);
	}
	traceBabies(sweep);
}

int hp(int index)
{
	if (index == INDEX_BODY)
		return g_boss.phase == Phase::Fight ? g_boss.hp : 0;
	return babyHp(index - INDEX_BABY_BASE);
}

int shotDamage(int index, const PlayerShot& shot)
{
	if (index != INDEX_BODY)
		return babyShotDamage(index - INDEX_BABY_BASE, shot);
	if (shot.kind == SHOT_NONE)
		return shot.damage;
	if (shot.kind == SHOT_HADOUKEN)
		return 64;
	// sigma_boss_2.gd: weakness_to_fire = true.
	if (shot.weapon == WEAPON_FIRE)
		return (shot.kind == SHOT_FIRE_CHARGED || shot.pierces) ? 8 : 6;
	if (shot.weapon != WEAPON_BUSTER)
	{
		switch (shot.kind)
		{
			case SHOT_AIR_CHARGED:
			case SHOT_SWAMP_SHIELD:
			case SHOT_SNOW_CHARGED:
			case SHOT_DESERT_CHARGED:
			case SHOT_TRAIN_CHARGED:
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

void hit(int index, int damage, WeaponId weapon)
{
	if (g_boss.phase != Phase::Fight)
		return;
	if (index != INDEX_BODY)
	{
		hitBaby(index - INDEX_BABY_BASE, damage);
		return;
	}
	if (!g_boss.bodyVisible || g_boss.invuln > 0)
		return;

	g_boss.hp = g_boss.hp > damage ? g_boss.hp - damage : 0;
	g_boss.invuln = INVULN_TICKS;
	g_boss.weakHit = weapon == WEAPON_FIRE;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);

	if (g_boss.hp == 0)
	{
		clearShots();
		disableAllLasers();
		scheduleBabiesDeath();
		g_boss.animPlaying = false;
		g_boss.phaseInNextBaby = S2B_BABY_COUNT;
		g_boss.shotLightTimer = 0;
		g_boss.smokeInterval = 0;
		g_boss.bodyVisible = true;
		animPlay(g_boss.body, S2B_DYING);
		audioStopLoops();
		setPhase(Phase::Dying);
		return;
	}

	if (!g_boss.allBabiesDead)
	{
		if (g_boss.hp < 8)
		{
			g_boss.shotInterval = 12; // 0.2 s
			g_boss.playerSpeedAdder = 0.8f;
			g_boss.smokeInterval = 30;
		}
		else if (g_boss.hp < 16)
		{
			g_boss.shotInterval = 18; // 0.3 s
			g_boss.playerSpeedAdder = 0.4f;
			g_boss.smokeInterval = 60;
		}
		else if (g_boss.hp < 24)
		{
			g_boss.shotInterval = 24; // 0.4 s
			g_boss.playerSpeedAdder = 0.2f;
			if (g_boss.smokeInterval == 0)
				g_boss.smokeTimer = 90;
			g_boss.smokeInterval = 90;
		}
	}
}

} // namespace sigma2::boss
