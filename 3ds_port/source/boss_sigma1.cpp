#include "boss_sigma1_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "audio_manifest.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "game_state.h"
#include "sigma1_gimmicks.h"
#include "vfx.h"

namespace sigma1::boss {

State g_boss;

namespace {

constexpr int INTRO_TICKS = 240;         // introTimer: 4.0 s
constexpr int IDLE_TICKS = 30;           // idleTimer: 0.5 s
constexpr int WAVE_TICKS = 360;          // waveTimer: 6.0 s
constexpr int SHOOT_TICKS = 240;         // shootTimer: 4.0 s
constexpr int SPAWN_BABY_TICKS = 150;    // spawnBabyTimer: 2.5 s
constexpr int PISTON_GUN_TICKS = 6;      // pistonGunTimer: 0.1 s
constexpr int PISTON_GUN_COOLDOWN = 180; // pistonGunCanShootTimer: 3.0 s
constexpr int CONTACT_DAMAGE = 4;
constexpr int CONTACT_COOLDOWN = 48;
constexpr int DYING_EXPLODE_TICKS = 240; // dyingTimer: 4.0 s

constexpr float EYE_DAMAGE_OFF_X = 3.0f;
constexpr float EYE_DAMAGE_OFF_Y = 2.0f;
constexpr float EYE_DAMAGE_RADIUS = 9.5f;

constexpr Action ACTION_MAP[11] = {
	Action::Attack1, Action::Attack2, Action::Attack3, Action::Attack4,
	Action::Attack5, Action::Attack6, Action::Attack7, Action::Wave,
	Action::Attack8, Action::Stairs1, Action::Stairs2,
};
constexpr int SECOND_ACTION_INDEX = 8; // "attack8"

u32 s_rng = 0x51600001u;

void setPhase(Phase p)
{
	g_boss.phase = p;
	g_boss.ticks = 0;
}

float evalPistonTrack(const Sigma1PistonTrack& tr, float t, float length, int loopMode)
{
	const Sigma1PistonKey* keys = sigma1PistonKeys + tr.start;
	if (tr.count <= 1)
		return keys[0].y;
	const auto blend = [&](float y0, float y1, float dt, float span) {
		float u = span > 0.0001f ? dt / span : 1.0f;
		if (tr.interp == 2)
			u = u * u * (3.0f - 2.0f * u);
		return y0 + (y1 - y0) * u;
	};
	if (t <= keys[0].time)
	{
		if (loopMode == 1 && length > 0.0f)
		{
			const float lastT = keys[tr.count - 1].time;
			const float span = (length - lastT) + keys[0].time;
			return blend(keys[tr.count - 1].y, keys[0].y, (length - lastT) + t, span);
		}
		return keys[0].y;
	}
	if (t >= keys[tr.count - 1].time)
	{
		if (loopMode == 1 && length > 0.0f)
		{
			const float lastT = keys[tr.count - 1].time;
			const float span = (length - lastT) + keys[0].time;
			return blend(keys[tr.count - 1].y, keys[0].y, t - lastT, span);
		}
		return keys[tr.count - 1].y;
	}
	for (int i = 0; i + 1 < tr.count; ++i)
	{
		if (t <= keys[i + 1].time)
			return blend(keys[i].y, keys[i + 1].y, t - keys[i].time, keys[i + 1].time - keys[i].time);
	}
	return keys[tr.count - 1].y;
}

void evalEyeTrack(const Sigma1EyeAnimDef& def, float t, float& outX, float& outY)
{
	const Sigma1EyeKey* keys = sigma1EyeKeys + def.keyStart;
	if (def.keyCount <= 1)
	{
		outX = keys[0].x;
		outY = keys[0].y;
		return;
	}
	const auto blend = [&](const Sigma1EyeKey& a, const Sigma1EyeKey& b, float dt, float span) {
		float u = span > 0.0001f ? dt / span : 1.0f;
		if (def.interp == 2)
			u = u * u * (3.0f - 2.0f * u);
		outX = a.x + (b.x - a.x) * u;
		outY = a.y + (b.y - a.y) * u;
	};
	if (t <= keys[0].time)
	{
		if (def.loopMode == 1 && def.length > 0.0f)
		{
			const float lastT = keys[def.keyCount - 1].time;
			blend(keys[def.keyCount - 1], keys[0], (def.length - lastT) + t, (def.length - lastT) + keys[0].time);
			return;
		}
		outX = keys[0].x;
		outY = keys[0].y;
		return;
	}
	if (t >= keys[def.keyCount - 1].time)
	{
		if (def.loopMode == 1 && def.length > 0.0f)
		{
			const float lastT = keys[def.keyCount - 1].time;
			blend(keys[def.keyCount - 1], keys[0], t - lastT, (def.length - lastT) + keys[0].time);
			return;
		}
		outX = keys[def.keyCount - 1].x;
		outY = keys[def.keyCount - 1].y;
		return;
	}
	for (int i = 0; i + 1 < def.keyCount; ++i)
	{
		if (t <= keys[i + 1].time)
		{
			blend(keys[i], keys[i + 1], t - keys[i].time, keys[i + 1].time - keys[i].time);
			return;
		}
	}
	outX = keys[def.keyCount - 1].x;
	outY = keys[def.keyCount - 1].y;
}

void playPistonAnim(Sigma1PistonAnimId id, float blendDur = 0.2f, bool restart = false)
{
	if (!restart && g_boss.pistonPlaying && g_boss.pistonAnim == id)
		return;
	for (int i = 0; i < PISTON_COUNT; ++i)
		g_boss.pistonFromY[i] = g_boss.pistonY[i];
	g_boss.pistonAnim = id;
	g_boss.pistonTime = 0.0f;
	g_boss.pistonBlendTime = 0.0f;
	g_boss.pistonBlendDur = blendDur;
	g_boss.pistonPlaying = true;
}

void playEyeAnim(Sigma1EyeAnimId id, float blendDur = 0.2f, float seekTime = 0.0f)
{
	g_boss.eyeFromX = g_boss.eyeX;
	g_boss.eyeFromY = g_boss.eyeY;
	g_boss.eyeAnim = id;
	g_boss.eyeTime = seekTime;
	g_boss.eyeBlendTime = 0.0f;
	g_boss.eyeBlendDur = blendDur;
	g_boss.eyePlaying = true;
}

void publishPistonCollision()
{
	for (int i = 0; i < 6; ++i)
	{
		const float cx = S1B_SPAWN_X + S1B_PISTON_X[i];
		const float by = S1B_SPAWN_Y + g_boss.pistonY[i];
		// Bottom piston CollisionShape2D: PistonBottom1..5 pos (0, -5), size (49, 129);
		// PistonBottom6 pos (0, 1.5), size (49, 143) -> top -70.0, bottom +73.0.
		const float bTop = std::round(by - (i == 5 ? 70.0f : 69.5f));
		const float bBottom = std::round(by + (i == 0 ? 140.0f : i == 5 ? 73.0f : 59.5f));
		g_boss.solids[i] = { std::round(cx - 24.5f), bTop, std::round(cx + 24.5f), bBottom };
		g_boss.decks[i] = { g_boss.solids[i].left, g_boss.solids[i].right, g_boss.prevBottomTop[i], bTop };
		g_boss.prevBottomTop[i] = bTop;

		const float ty = S1B_SPAWN_Y + g_boss.pistonY[6 + i];
		// Top piston rotated PI: PistonTop1..5 size (49, 129) pos (0, -6) -> +6; PistonTop6 size (49, 145) pos (0, 1.5) -> -1.5.
		const float topOff = (i == 5) ? -1.5f : 6.0f;
		const float halfH = (i == 5) ? 72.5f : 64.5f;
		g_boss.solids[6 + i] = {
			std::round(cx - 24.5f), std::round(ty + topOff - halfH),
			std::round(cx + 24.5f), std::round(ty + topOff + halfH)
		};
	}
	worldBindBossSolids(g_boss.solids, PISTON_COUNT);
	worldBindBossDecks(g_boss.decks, 6);
}

void updatePistons(float dt)
{
	if (!g_boss.pistonPlaying)
		return;
	const Sigma1PistonAnimDef& def = sigma1PistonAnims[g_boss.pistonAnim];
	const float prevTime = g_boss.pistonTime;
	float nextTime = prevTime + dt * g_boss.pistonSpeed;

	if (def.loopMode == 1 && def.length > 0.0f)
	{
		while (nextTime >= def.length)
			nextTime -= def.length;
	}
	else if (nextTime > def.length)
	{
		nextTime = def.length;
	}
	// Keep the stairs pistons raised until the eye has left the left side (prevents
	// PistonTop1..6 from descending onto the boss eye or newly spawned babies).
	if (g_boss.pistonAnim == S1B_PISTON_STAIRS && nextTime > 7.75f &&
	    (g_boss.action == Action::Stairs1 || g_boss.action == Action::Stairs2) &&
	    (g_boss.eyeAnim != S1B_EYE_TRACK_STAIRS || g_boss.eyeTime < 7.0f))
	{
		nextTime = 7.75f;
	}

	// Trigger method SFX events crossed during this step.
	for (int i = 0; i < def.sfxCount; ++i)
	{
		const Sigma1SfxEvent& ev = sigma1PistonSfx[def.sfxStart + i];
		const bool crossed = (prevTime <= ev.time && nextTime >= ev.time &&
		                      (prevTime < ev.time || prevTime == 0.0f));
		if (crossed)
		{
			if (ev.kind == 0)
				audioPlaySfx(SFX_BULLDOZER);
			else
			{
				audioPlaySfx(SFX_HEAVY_MACHINE);
				cameraShake(4.0f);
			}
		}
	}

	g_boss.pistonTime = nextTime;
	if (g_boss.pistonBlendDur > 0.0f && g_boss.pistonBlendTime < g_boss.pistonBlendDur)
		g_boss.pistonBlendTime = std::min(g_boss.pistonBlendTime + dt, g_boss.pistonBlendDur);
	const float blendAlpha = g_boss.pistonBlendDur > 0.0f
	                             ? (g_boss.pistonBlendTime / g_boss.pistonBlendDur)
	                             : 1.0f;

	for (int i = 0; i < PISTON_COUNT; ++i)
	{
		const float targetY = evalPistonTrack(sigma1PistonTracks[def.trackBase + i], nextTime,
		                                      def.length, def.loopMode);
		g_boss.pistonY[i] = g_boss.pistonFromY[i] + (targetY - g_boss.pistonFromY[i]) * blendAlpha;

		const Sigma1LightSpan& span = sigma1PistonLights[def.lightBase + i];
		const bool crushLight = span.start >= 0.0f && nextTime >= span.start &&
		                        (span.end < 0.0f || nextTime < span.end);
		animPlay(g_boss.lights[i], crushLight ? S1B_LIGHT_CRUSH : S1B_LIGHT_IDLE);
		advanceClip(g_boss.lights[i]);
	}

	publishPistonCollision();
}

void updateEyeTrack(float dt)
{
	if (!g_boss.eyePlaying)
		return;
	const Sigma1EyeAnimDef& def = sigma1EyeAnims[g_boss.eyeAnim];
	const float prevTime = g_boss.eyeTime;
	float nextTime = prevTime + dt * g_boss.eyeSpeed;
	if (def.loopMode == 1 && def.length > 0.0f)
	{
		while (nextTime >= def.length)
			nextTime -= def.length;
	}
	else if (nextTime > def.length)
	{
		nextTime = def.length;
	}
	// Keep the stairs pistons raised until the eye has left the left side (prevents
	// PistonTop1..6 from descending onto the boss eye or newly spawned babies).
	if (g_boss.pistonAnim == S1B_PISTON_STAIRS && nextTime > 7.75f &&
	    (g_boss.action == Action::Stairs1 || g_boss.action == Action::Stairs2) &&
	    (g_boss.eyeAnim != S1B_EYE_TRACK_STAIRS || g_boss.eyeTime < 7.0f))
	{
		nextTime = 7.75f;
	}

	if (def.openTime >= 0.0f && prevTime < def.openTime && nextTime >= def.openTime)
		animPlay(g_boss.eye, S1B_EYE_OPEN);
	if (def.closeTime >= 0.0f && prevTime < def.closeTime && nextTime >= def.closeTime)
		animPlay(g_boss.eye, S1B_EYE_CLOSE);

	g_boss.eyeTime = nextTime;
	if (g_boss.eyeBlendDur > 0.0f && g_boss.eyeBlendTime < g_boss.eyeBlendDur)
		g_boss.eyeBlendTime = std::min(g_boss.eyeBlendTime + dt, g_boss.eyeBlendDur);
	const float blendAlpha = g_boss.eyeBlendDur > 0.0f
	                             ? (g_boss.eyeBlendTime / g_boss.eyeBlendDur)
	                             : 1.0f;

	float tx = 0.0f, ty = 0.0f;
	evalEyeTrack(def, nextTime, tx, ty);
	g_boss.eyeX = g_boss.eyeFromX + (tx - g_boss.eyeFromX) * blendAlpha;
	g_boss.eyeY = g_boss.eyeFromY + (ty - g_boss.eyeFromY) * blendAlpha;
	g_boss.jetVisible = def.jetOn >= 0.0f && nextTime >= def.jetOn && nextTime < def.jetOff;
	g_boss.eyeFlip = def.flipOn >= 0.0f && nextTime >= def.flipOn && nextTime < def.flipOff;
}

float hpSpeedScale()
{
	if (g_boss.hp <= 8)
		return 1.3f;
	if (g_boss.hp <= 16)
		return 1.2f;
	if (g_boss.hp <= 24)
		return 1.1f;
	return 1.0f;
}

void selectAction(int index)
{
	if ((index == 3 || index == 4) && g_boss.hp > 10)
		index += 2;
	g_boss.prevActionIndex = index;
	g_boss.action = ACTION_MAP[index];
	g_boss.pistonSpeed = hpSpeedScale();

	if (g_boss.action == Action::Wave)
		g_boss.waveTimer = WAVE_TICKS;
	if ((g_boss.action == Action::Stairs1 || g_boss.action == Action::Stairs2) &&
	    g_boss.pistonAnim == S1B_PISTON_STAIRS)
		g_boss.pistonTime = 0.0f;
}

void pickNextAction()
{
	++g_boss.actionPickCount;
	if (g_boss.actionPickCount == 2)
	{
		selectAction(SECOND_ACTION_INDEX);
		return;
	}
	if (g_boss.actionPickCount == 1)
		g_boss.prevActionIndex = SECOND_ACTION_INDEX;

	int candidates[11];
	int count = 0;
	for (int i = 0; i < 11; ++i)
	{
		if (i != g_boss.prevActionIndex)
			candidates[count++] = i;
	}
	selectAction(candidates[randomBelow(count)]);
}

void updatePistonLogic()
{
	switch (g_boss.action)
	{
		case Action::Idle:
			if (g_boss.idleTimer <= 0)
			{
				g_boss.idleTimer = IDLE_TICKS;
				g_boss.pistonSpeed = hpSpeedScale();
			}
			else if (--g_boss.idleTimer == 0)
			{
				pickNextAction();
			}
			break;
		case Action::Attack1:
			playPistonAnim(S1B_PISTON_ATTACK1);
			if (g_boss.pistonTime > 6.0f)
				g_boss.action = Action::Idle;
			break;
		case Action::Attack2:
			playPistonAnim(S1B_PISTON_ATTACK2);
			if (g_boss.pistonTime > 3.0f)
				g_boss.action = Action::Idle;
			break;
		case Action::Attack3:
			playPistonAnim(S1B_PISTON_ATTACK3);
			if (g_boss.pistonTime > 3.0f)
				g_boss.action = Action::Idle;
			break;
		case Action::Attack4:
			playPistonAnim(S1B_PISTON_ATTACK4);
			if (g_boss.pistonTime > 3.0f)
				g_boss.action = Action::Idle;
			break;
		case Action::Attack5:
			playPistonAnim(S1B_PISTON_ATTACK5);
			if (g_boss.pistonTime > 2.8f)
				g_boss.action = Action::Idle;
			break;
		case Action::Attack6:
			playPistonAnim(S1B_PISTON_ATTACK6);
			if (g_boss.pistonTime > 2.8f)
				g_boss.action = Action::Idle;
			break;
		case Action::Attack7:
			playPistonAnim(S1B_PISTON_ATTACK7);
			if (g_boss.pistonTime > 2.8f)
				g_boss.action = Action::Idle;
			break;
		case Action::Attack8:
			playPistonAnim(S1B_PISTON_IDLE);
			g_boss.pistonSpeed = 0.5f;
			break;
		case Action::Wave:
			playPistonAnim(S1B_PISTON_IDLE);
			g_boss.pistonSpeed = 0.5f;
			if (g_boss.waveTimer > 0 && --g_boss.waveTimer == 0)
			{
				g_boss.action = Action::Idle;
				playPistonAnim(S1B_PISTON_RESET);
			}
			break;
		case Action::Stairs1:
		case Action::Stairs2:
			playPistonAnim(S1B_PISTON_STAIRS);
			break;
	}
}

void updateEyeLogic(const Player& player)
{
	if (g_boss.action != Action::Idle)
	{
		const bool isStairs = g_boss.action == Action::Stairs1 || g_boss.action == Action::Stairs2;
		if (isStairs)
		{
			if (g_boss.eye.id != S1B_EYE_OPEN && g_boss.eye.id != S1B_EYE_SHOOT &&
			    g_boss.eye.id != S1B_EYE_CLOSE)
				animPlay(g_boss.eye, S1B_EYE_IDLE);
		}
		else
		{
			if (g_boss.eye.id == S1B_EYE_OPEN && g_boss.eye.frame == 5 && g_boss.shooting)
				animPlay(g_boss.eye, S1B_EYE_SHOOT);
			else if (g_boss.eye.id == S1B_EYE_SHOOT)
			{
				if (g_boss.eye.frame == 1 && g_boss.canShoot)
				{
					g_boss.canShoot = false;
					spawnKillerShot(player);
				}
				else if (g_boss.eye.frame == 2)
				{
					if (g_boss.action == Action::Attack8)
					{
						g_boss.eye = { S1B_EYE_OPEN, 5, 0 };
						g_boss.canShoot = true;
						g_boss.shooting = false;
					}
					else
					{
						animPlay(g_boss.eye, S1B_EYE_CLOSE);
					}
				}
			}
			else if (g_boss.eye.id == S1B_EYE_CLOSE && g_boss.eye.frame == 5)
			{
				g_boss.canShoot = true;
				g_boss.shooting = false;
				animPlay(g_boss.eye, S1B_EYE_IDLE);
				if (!g_boss.eyePlaying)
					g_boss.eyePlaying = true;
			}
		}

		if (g_boss.action == Action::Attack8)
		{
			if (!g_boss.eyePlaying)
				playEyeAnim(S1B_EYE_TRACK_UP_DOWN, 0.2f, g_boss.eyeTime);
			else if (g_boss.eyeAnim != S1B_EYE_TRACK_ATTACK)
			{
				if (g_boss.eyeY < -145.0f && g_boss.eyeY > -148.0f)
				{
					if (g_boss.eye.id != S1B_EYE_OPEN)
						animPlay(g_boss.eye, S1B_EYE_OPEN);
					playEyeAnim(S1B_EYE_TRACK_ATTACK, 0.2f);
				}
			}
			else if (g_boss.eyeTime >= 5.8f)
			{
				playEyeAnim(S1B_EYE_TRACK_UP_DOWN, 0.2f, 1.5f);
				g_boss.action = Action::Idle;
			}
		}
		else if (isStairs)
		{
			if (!g_boss.eyePlaying)
				playEyeAnim(S1B_EYE_TRACK_UP_DOWN, 0.2f, g_boss.eyeTime);
			else if (g_boss.eyeAnim == S1B_EYE_TRACK_STAIRS && g_boss.eyeTime >= 10.0f)
			{
				playEyeAnim(S1B_EYE_TRACK_UP_DOWN, 0.2f, 1.5f);
				g_boss.action = Action::Idle;
			}
			else if (g_boss.eyeAnim != S1B_EYE_TRACK_ATTACK && g_boss.eyeAnim != S1B_EYE_TRACK_STAIRS)
			{
				if (g_boss.eyeY < -145.0f && g_boss.eyeY > -148.0f)
				{
					if (g_boss.eye.id != S1B_EYE_CLOSE)
						animPlay(g_boss.eye, S1B_EYE_CLOSE);
					playEyeAnim(S1B_EYE_TRACK_STAIRS, 0.2f);
				}
			}
		}
	}

	// _eye_protection() in sigma_boss_1.gd
	if ((g_boss.eye.id == S1B_EYE_CLOSE && g_boss.eye.frame < 2) ||
	    (g_boss.eye.id == S1B_EYE_OPEN && g_boss.eye.frame > 3) ||
	    g_boss.eye.id == S1B_EYE_SHOOT)
		g_boss.protectedEye = false;
	else
		g_boss.protectedEye = true;
}

void updatePistonGun(const Player& player)
{
	const float gx = S1B_SPAWN_X + S1B_PISTON_X[5] + 0.5f;
	const float gy = S1B_SPAWN_Y + g_boss.pistonY[5] - 87.0f;
	const collision::Rect check = { gx - 21.5f, gy - 16.0f, gx + 21.5f, gy + 16.0f };
	g_boss.playerInGunCheck = collision::playerBodyOverlaps(player, check);

	if (g_boss.pistonGunCooldown > 0)
	{
		--g_boss.pistonGunCooldown;
		return;
	}
	if (--g_boss.pistonGunTimer > 0)
		return;
	g_boss.pistonGunTimer = PISTON_GUN_TICKS;

	if (g_boss.playerInGunCheck)
	{
		++g_boss.gunFrame;
		audioPlaySfx(static_cast<SfxId>(SFX_PHASE_IN + std::min(9, g_boss.gunFrame)));
		if (g_boss.gunFrame >= 9)
		{
			spawnAimedShots(player);
			g_boss.gunFrame = 0;
			g_boss.pistonGunCooldown = PISTON_GUN_COOLDOWN;
		}
	}
	else if (g_boss.gunFrame > 0)
	{
		--g_boss.gunFrame;
		audioPlaySfx(static_cast<SfxId>(SFX_PHASE_IN + std::max(0, g_boss.gunFrame)));
	}
}

void checkPistonCrush(Player& player)
{
	if (player.hp <= 0)
		return;
	const collision::Rect pr = collision::playerRect(player);
	for (int i = 0; i < 6; ++i)
	{
		const collision::Rect& bot = g_boss.solids[i];
		const collision::Rect& top = g_boss.solids[6 + i];
		if (pr.right <= bot.left + 4.0f || pr.left >= bot.right - 4.0f)
			continue;
		const float gap = bot.top - top.bottom;
		if (gap < 24.0f && pr.bottom >= top.bottom + 2.0f && pr.top <= bot.top - 2.0f)
		{
			playerKill(&player, (bot.left + bot.right) * 0.5f);
			return;
		}
	}
}

} // namespace

unsigned randomBelow(unsigned count)
{
	s_rng = s_rng * 1664525u + 1013904223u;
	return (s_rng >> 8) % count;
}

void reset()
{
	worldBindBossSolids(nullptr, 0);
	worldBindBossDecks(nullptr, 0);
	g_boss = {};
	g_boss.hp = MAX_HP;
	g_boss.canShoot = true;
	g_boss.protectedEye = true;
	g_boss.pistonSpeed = 0.9f;
	g_boss.eyeSpeed = 0.9f;
	g_boss.eyeX = 358.0f;
	g_boss.eyeY = -185.0f;
	g_boss.eye = { S1B_EYE_IDLE, 0, 0 };
	g_boss.jet = { S1B_JET_UP, 0, 0 };
	g_boss.mediumSmokeAnim = vfxFindAnim("mediumSmoke");
	for (int i = 0; i < 6; ++i)
	{
		g_boss.pistonY[i] = 100.0f;
		g_boss.pistonY[6 + i] = -396.0f;
		g_boss.prevBottomTop[i] = S1B_SPAWN_Y + 100.0f - 69.5f;
		g_boss.lights[i] = { S1B_LIGHT_IDLE, 0, 0 };
		g_boss.lights[6 + i] = { S1B_LIGHT_IDLE, 0, 0 };
	}
	s_rng = (u32)svcGetSystemTick();
}

void startEncounter()
{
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
			clearShotsAndBabies(false);
			worldBindBossSolids(nullptr, 0);
			worldBindBossDecks(nullptr, 0);
		}
		return;
	}
	if (g_boss.phase == Phase::Fight && worldFrozen)
		return;

	++g_boss.ticks;
	switch (g_boss.phase)
	{
		case Phase::Dormant:
			break;

		case Phase::Exit:
			// sigma_boss_1.gd: piston_player keeps looping PistonIdle at 0.5x through victory/teleportOut.
			updatePistons(dt);
			break;

		case Phase::Warning:
			if (bossHud::updateWarning(g_boss.ticks))
			{
				sigma1::gimmicks::destroyPlatform();
				playPistonAnim(S1B_PISTON_INTRO, 0.2f, true);
				playEyeAnim(S1B_EYE_TRACK_UP_DOWN, 0.0f, 0.0f);
				publishPistonCollision();
				setPhase(Phase::Intro);
			}
			break;

		case Phase::Intro:
			updatePistons(dt);
			updateEyeTrack(dt);
			advanceClip(g_boss.eye);
			if (g_boss.ticks >= INTRO_TICKS)
				setPhase(Phase::BarFill);
			break;

		case Phase::BarFill:
			updatePistons(dt);
			updateEyeTrack(dt);
			advanceClip(g_boss.eye);
			if (bossHud::updateBarFill(g_boss.ticks, MAX_HP, g_boss.shownHp, FORTRESS_BOSS1_BGM_TRACK))
			{
				g_boss.action = Action::Idle;
				g_boss.idleTimer = IDLE_TICKS;
				g_boss.shootTimer = SHOOT_TICKS;
				g_boss.spawnBabyTimer = SPAWN_BABY_TICKS;
				g_boss.pistonGunTimer = PISTON_GUN_TICKS;
				g_boss.pistonGunCooldown = PISTON_GUN_COOLDOWN;
				setPhase(Phase::Fight);
			}
			break;

		case Phase::Fight:
			if (g_boss.invuln > 0)
				--g_boss.invuln;
			if (g_boss.contactCooldown > 0)
				--g_boss.contactCooldown;

			if (--g_boss.shootTimer <= 0)
			{
				g_boss.shootTimer = SHOOT_TICKS;
				if (g_boss.action != Action::Stairs1 && g_boss.action != Action::Stairs2)
				{
					if (g_boss.eye.id != S1B_EYE_OPEN)
						animPlay(g_boss.eye, S1B_EYE_OPEN);
					if (g_boss.action != Action::Attack8)
						g_boss.eyePlaying = false;
					g_boss.shooting = true;
				}
			}

			if (--g_boss.spawnBabyTimer <= 0)
			{
				g_boss.spawnBabyTimer = SPAWN_BABY_TICKS;
				// Only spawn babies while the top pistons have cleared the spawn height (y = -240).
				if ((g_boss.action == Action::Stairs1 || g_boss.action == Action::Stairs2) &&
				    g_boss.pistonAnim == S1B_PISTON_STAIRS && g_boss.pistonY[7] <= -315.0f)
					spawnBaby(int(randomBelow(4)));
			}

			if (g_boss.smokeInterval > 0 && --g_boss.smokeTimer <= 0)
			{
				g_boss.smokeTimer = g_boss.smokeInterval;
				if (g_boss.mediumSmokeAnim >= 0)
					vfxSpawn(g_boss.mediumSmokeAnim, S1B_SPAWN_X + g_boss.eyeX + 5.0f,
					         S1B_SPAWN_Y + g_boss.eyeY - 20.0f, 0.0f, 0.0f, false,
					         vfxAnimLength(g_boss.mediumSmokeAnim));
			}

			updatePistonLogic();
			updateEyeLogic(player);
			updatePistons(dt);
			updateEyeTrack(dt);
			advanceClip(g_boss.eye);
			if (g_boss.jetVisible)
				advanceClip(g_boss.jet);
			updatePistonGun(player);
			updateShotsAndBabies(player, dt);
			checkPistonCrush(player);
			break;

		case Phase::Dying:
			updatePistons(dt);
			advanceClip(g_boss.eye);
			if (!g_boss.deathStarted)
			{
				g_boss.deathStarted = true;
				sigma1::gimmicks::explodeSpikes(player);
				bossDeathStart(S1B_SPAWN_X + g_boss.eyeX, S1B_SPAWN_Y + g_boss.eyeY,
				               DYING_EXPLODE_TICKS, 48, true, true, true);
			}
			else if (bossDeathFinished())
			{
				gameStateCompleteSigma1();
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
	if (!g_boss.contactCooldown)
	{
		const float ex = S1B_SPAWN_X + g_boss.eyeX + EYE_DAMAGE_OFF_X;
		const float ey = S1B_SPAWN_Y + g_boss.eyeY + EYE_DAMAGE_OFF_Y;
		if (collision::playerBodyOverlaps(player, { ex - EYE_DAMAGE_RADIUS, ey - EYE_DAMAGE_RADIUS,
		                                            ex + EYE_DAMAGE_RADIUS, ey + EYE_DAMAGE_RADIUS }))
		{
			const int before = player.hp;
			playerDamage(&player, CONTACT_DAMAGE, ex);
			if (player.hp < before)
				g_boss.contactCooldown = CONTACT_COOLDOWN;
		}
	}
}

void trace(BusterSweep& sweep)
{
	if (g_boss.phase != Phase::Fight)
		return;
	const float ex = S1B_SPAWN_X + g_boss.eyeX + EYE_DAMAGE_OFF_X;
	const float ey = S1B_SPAWN_Y + g_boss.eyeY + EYE_DAMAGE_OFF_Y;
	sweep.test(ex - EYE_DAMAGE_RADIUS, ey - EYE_DAMAGE_RADIUS,
	           ex + EYE_DAMAGE_RADIUS, ey + EYE_DAMAGE_RADIUS,
	           BUSTER_SIGMA1_BOSS, INDEX_EYE, g_boss.protectedEye || g_boss.invuln > 0);
	traceBabies(sweep);
}

int hp(int index)
{
	if (index == INDEX_EYE)
		return g_boss.phase == Phase::Fight ? g_boss.hp : 0;
	return babyHp(index - INDEX_BABY_BASE);
}

int shotDamage(int index, const PlayerShot& shot)
{
	if (index != INDEX_EYE)
		return babyShotDamage(shot);
	if (shot.kind == SHOT_NONE)
		return shot.damage;
	// sigma_boss_1.gd: weakness_to_air = true.
	if (shot.weapon == WEAPON_AIR)
		return (shot.kind == SHOT_AIR_CHARGED || shot.pierces) ? 8 : 6;
	if (shot.weapon != WEAPON_BUSTER)
	{
		switch (shot.kind)
		{
			case SHOT_FIRE_CHARGED:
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
	if (index != INDEX_EYE)
	{
		hitBaby(index - INDEX_BABY_BASE, damage);
		return;
	}
	if (g_boss.protectedEye || g_boss.invuln > 0)
		return;

	g_boss.hp = g_boss.hp > damage ? g_boss.hp - damage : 0;
	g_boss.invuln = INVULN_TICKS;
	g_boss.weakHit = weapon == WEAPON_AIR;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShake(2.0f);

	if (g_boss.hp == 0)
	{
		clearShotsAndBabies(true);
		g_boss.pistonSpeed = 0.5f;
		playPistonAnim(S1B_PISTON_IDLE, 1.0f, true);
		g_boss.eyePlaying = false;
		g_boss.smokeInterval = 0;
		g_boss.gunFrame = 0;
		animPlay(g_boss.eye, S1B_EYE_DYING);
		audioStopLoops();
		setPhase(Phase::Dying);
		return;
	}

	if (g_boss.hp <= 8)
	{
		g_boss.pistonSpeed = 1.3f;
		g_boss.eyeSpeed = 1.3f;
		g_boss.smokeInterval = 30;
	}
	else if (g_boss.hp <= 16)
	{
		g_boss.pistonSpeed = 1.2f;
		g_boss.eyeSpeed = 1.2f;
		g_boss.smokeInterval = 60;
	}
	else if (g_boss.hp <= 24)
	{
		g_boss.pistonSpeed = 1.1f;
		g_boss.eyeSpeed = 1.1f;
		if (g_boss.smokeInterval == 0)
			g_boss.smokeTimer = 120;
		g_boss.smokeInterval = 120;
	}
}

} // namespace sigma1::boss
