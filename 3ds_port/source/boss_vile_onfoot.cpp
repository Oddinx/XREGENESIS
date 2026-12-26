#include "boss_vile_onfoot_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "boss_death.h"
#include "boss_hud.h"
#include "camera.h"
#include "dialog.h"
#include "game_state.h"
#include "player_internal.h"
#include "vfx.h"

namespace sigma3::vileOnFoot {

State g_vile;

namespace {

constexpr int IDLE_TICKS = 4;               // idleTimer: 0.06 s
constexpr int DIALOG_DELAY_TICKS = 90;      // WarningLabel/startDialogTimer: 1.5 s
constexpr int DASH_SMOKE_TICKS = 4;         // dashSmokeTimer: 0.06 s
constexpr int CONTACT_DAMAGE = 6;           // vile_boss.gd: damage.enemy_collision_damage = 6
constexpr int CONTACT_COOLDOWN = 48;        // contactDamageTimer: 0.8 s
constexpr int HITBOX_DISABLED_TICKS = 12;   // BossBase mod_timer: 0.2 s
constexpr int DYING_EXPLODE_TICKS = 240;    // dyingTimer: 4.0 s
constexpr float BASE_SPEED_SCALE = 1.15f;   // vile_boss.gd: actions_player.speed_scale = 1.15
constexpr float HURT_RADIUS = 16.9014f * 0.71f;
constexpr float HURT_HALF_H = 56.338f * 0.71f * 0.5f;
constexpr float HURT_STEM = HURT_HALF_H - HURT_RADIUS;

constexpr Action ACTION_MAP[6] = {
	Action::Dash, Action::Jump, Action::Idle, Action::JumpShot, Action::GroundShot, Action::JumpAimedShot,
};

u32 s_rng = 0x51A3711Eu;

unsigned randomBelow(unsigned count)
{
	s_rng = s_rng * 1664525u + 1013904223u;
	return (s_rng >> 8) % count;
}

void setPhase(Phase next)
{
	g_vile.phase = next;
	g_vile.ticks = 0;
}

void playBody(int id)
{
	SpriteAnim& body = g_vile.body;
	animPlay(body, id);
	const auto& clip = vileOnFootAnims[body.id];
	if (!g_vile.bodyPlaying && body.ticks >= vileOnFootSteps[clip.start + body.frame].ticks)
		body = { id, 0, 0 };
	g_vile.bodyPlaying = true;
}

void advanceBody()
{
	SpriteAnim& body = g_vile.body;
	if (g_vile.bodyPlaying && advanceClip(body))
	{
		// Keep the completed frame so play() can distinguish it from a keyed frame.
		body.ticks = vileOnFootSteps[vileOnFootAnims[body.id].start + body.frame].ticks;
		g_vile.bodyPlaying = false;
	}
}

void resetActionToIdle()
{
	g_vile.action = Action::Idle;
	g_vile.actionInProgress = false;
	g_vile.canShoot = true;
	g_vile.animPlaying = false;
	g_vile.idleTimer = IDLE_TICKS;
}

void spawnDashSmoke()
{
	if (g_vile.dashSmokeAnim < 0)
		return;
	const float sx = VOF_SPAWN_X + g_vile.spriteX + (g_vile.flip ? -5.0f : -30.0f);
	const float sy = VOF_SPAWN_Y + g_vile.spriteY + 22.0f;
	vfxSpawn(g_vile.dashSmokeAnim, sx, sy, 0.0f, 0.0f, g_vile.flip, vfxAnimLength(g_vile.dashSmokeAnim));
	g_vile.dashSmokeTimer = DASH_SMOKE_TICKS;
}

void evaluateActionPose(float prevTime, float nextTime, bool initial)
{
	const VileOnFootActionDef& def = vileOnFootActionDefs[g_vile.animId];

	if (def.spritePos.count > 0)
		evalVecTrack(vileOnFootActionVecKeys, def.spritePos, nextTime, g_vile.spriteX, g_vile.spriteY);
	if (def.damagePos.count > 0)
		evalVecTrack(vileOnFootActionVecKeys, def.damagePos, nextTime, g_vile.damageX, g_vile.damageY);

	if (def.flip.count > 0)
		g_vile.flip = evalIntTrack(vileOnFootActionIntKeys, def.flip, nextTime, g_vile.flip ? 1 : 0) != 0;

	if (def.anim.count > 0)
	{
		const VileOnFootIntKey* keys = vileOnFootActionIntKeys + def.anim.start;
		for (int i = 0; i < def.anim.count; ++i)
		{
			const bool crossed = initial ? (keys[i].time <= nextTime)
			                             : (keys[i].time > prevTime && keys[i].time <= nextTime);
			if (crossed)
				animPlay(g_vile.body, keys[i].value);
		}
	}

	if (def.frame.count > 0)
	{
		const VileOnFootIntKey* keys = vileOnFootActionIntKeys + def.frame.start;
		for (int i = 0; i < def.frame.count; ++i)
		{
			const bool crossed = initial ? (keys[i].time <= nextTime)
			                             : (keys[i].time > prevTime && keys[i].time <= nextTime);
			if (crossed)
			{
				const auto& clip = vileOnFootAnims[g_vile.body.id];
				g_vile.body.frame = std::max(0, std::min(keys[i].value, clip.count - 1));
				g_vile.body.ticks = 0;
			}
		}
	}
}

void handleActionEvent(int kind, const Player& player)
{
	switch (kind)
	{
		case VOF_EV_DASH_SFX:
			audioPlaySfx(SFX_ENEMY_DASH);
			break;
		case VOF_EV_RESET_IDLE:
			resetActionToIdle();
			break;
		case VOF_EV_SHAKE_PLATFORM:
			cameraShakeAt(2.0f, VOF_SPAWN_X + g_vile.spriteX, VOF_SPAWN_Y + g_vile.spriteY, true);
			audioPlaySfx(SFX_ENEMY_SOUND1);
			break;
		case VOF_EV_INTRO_LANDED:
			g_vile.introLanded = true;
			g_vile.animPlaying = false;
			playBody(VOF_IDLE);
			break;
		case VOF_EV_AIMED_SHOT:
			spawnAimedShot(player);
			break;
		case VOF_EV_PLAY_CURRENT_ANIM:
			playBody(g_vile.body.id);
			break;
		case VOF_EV_LEG_SHOT_ANIM:
			g_vile.body = { VOF_LEG_SHOT, 0, 0 };
			g_vile.bodyPlaying = true;
			break;
		case VOF_EV_LOW_SHOT:
			spawnLinearShot(false);
			break;
		case VOF_EV_HIGH_SHOT:
			spawnLinearShot(true);
			break;
		default:
			break;
	}
}

void startActionAnim(VileOnFootActionAnim id, const Player& player)
{
	g_vile.animId = id;
	g_vile.animTime = 0.0f;
	g_vile.animPlaying = true;
	evaluateActionPose(0.0f, 0.0f, true);

	const VileOnFootActionDef& def = vileOnFootActionDefs[id];
	for (int i = 0; i < def.eventCount; ++i)
	{
		const VileOnFootEvent& ev = vileOnFootActionEvents[def.eventStart + i];
		if (ev.time <= 0.0001f)
			handleActionEvent(ev.kind, player);
	}
}

void advanceActionPlayer(const Player& player, float dt)
{
	if (!g_vile.animPlaying)
		return;
	const VileOnFootActionDef& def = vileOnFootActionDefs[g_vile.animId];
	const float prevTime = g_vile.animTime;
	const float nextTime = std::min(def.length, prevTime + dt * g_vile.speedScale);
	g_vile.animTime = nextTime;
	evaluateActionPose(prevTime, nextTime, false);

	for (int i = 0; i < def.eventCount && g_vile.animPlaying; ++i)
	{
		const VileOnFootEvent& ev = vileOnFootActionEvents[def.eventStart + i];
		if (ev.time > prevTime && ev.time <= nextTime)
			handleActionEvent(ev.kind, player);
	}

	if (g_vile.animPlaying && g_vile.animTime >= def.length)
		g_vile.animPlaying = false;
}

void selectRandomAction()
{
	// vile_boss.tscn overrides first_action = "jump" (index 1).
	if (!g_vile.firstActionDone)
	{
		g_vile.firstActionDone = true;
		g_vile.prevActionIndex = 1;
		g_vile.action = Action::Jump;
		g_vile.actionInProgress = false;
		return;
	}

	int pool[6];
	int count = 0;
	for (int i = 0; i < 6; ++i)
		if (i != g_vile.prevActionIndex)
			pool[count++] = i;
	const int pick = pool[randomBelow(count)];
	g_vile.prevActionIndex = pick;
	g_vile.action = ACTION_MAP[pick];
	g_vile.actionInProgress = false;
	if (g_vile.action == Action::Idle)
		g_vile.idleTimer = IDLE_TICKS;
}

void updateFightLogic(const Player& player, float dt)
{
	if (g_vile.invuln > 0)
		--g_vile.invuln;
	if (g_vile.contactCooldown > 0)
		--g_vile.contactCooldown;
	if (g_vile.dashSmokeTimer > 0)
		--g_vile.dashSmokeTimer;

	switch (g_vile.action)
	{
		case Action::Idle:
			playBody(VOF_IDLE);
			if (g_vile.idleTimer <= 0)
				g_vile.idleTimer = IDLE_TICKS;
			else if (--g_vile.idleTimer == 0)
				selectRandomAction();
			break;

		case Action::Dash:
			if (!g_vile.actionInProgress)
			{
				g_vile.actionInProgress = true;
				startActionAnim(g_vile.spriteX > 0.0f ? VOF_ACT_DASH_LEFT : VOF_ACT_DASH_RIGHT, player);
			}
			else if (!g_vile.animPlaying)
				resetActionToIdle();
			if (g_vile.dashSmokeTimer == 0 && g_vile.body.id == VOF_DASH)
				spawnDashSmoke();
			break;

		case Action::Jump:
			if (!g_vile.actionInProgress)
			{
				g_vile.actionInProgress = true;
				startActionAnim(g_vile.spriteX > 0.0f ? VOF_ACT_JUMP_LEFT : VOF_ACT_JUMP_RIGHT, player);
				audioPlaySfx(SFX_SUIT_JUMP);
			}
			else if (!g_vile.animPlaying)
				resetActionToIdle();
			break;

		case Action::JumpShot:
			if (!g_vile.actionInProgress)
			{
				g_vile.actionInProgress = true;
				g_vile.canShoot = true;
				startActionAnim(g_vile.spriteX > 0.0f ? VOF_ACT_JUMP_SHOT_LEFT : VOF_ACT_JUMP_SHOT_RIGHT, player);
			}
			else if (!g_vile.animPlaying)
				resetActionToIdle();
			else if (g_vile.body.id == VOF_LEG_SHOT && g_vile.body.frame == 3 && g_vile.canShoot)
			{
				g_vile.canShoot = false;
				spawnFireShot(player);
			}
			break;

		case Action::GroundShot:
			if (!g_vile.actionInProgress)
			{
				g_vile.actionInProgress = true;
				startActionAnim(g_vile.spriteX > 0.0f ? VOF_ACT_SHOOT_LEFT : VOF_ACT_SHOOT_RIGHT, player);
			}
			else if (!g_vile.animPlaying)
				resetActionToIdle();
			break;

		case Action::JumpAimedShot:
			if (!g_vile.actionInProgress)
			{
				g_vile.actionInProgress = true;
				startActionAnim(g_vile.spriteX > 0.0f ? VOF_ACT_JUMP_AIMED_SHOT_LEFT : VOF_ACT_JUMP_AIMED_SHOT_RIGHT,
				                player);
			}
			else if (!g_vile.animPlaying)
				resetActionToIdle();
			break;
	}

	advanceBody();
	advanceActionPlayer(player, dt);
	updateShots(player, dt);
}

float capsuleHalfWidth(float top, float bottom)
{
	const float cy = VOF_SPAWN_Y + g_vile.damageY;
	const float dy = std::max(0.0f, std::max(top - (cy + HURT_STEM), (cy - HURT_STEM) - bottom));
	return dy < HURT_RADIUS ? std::sqrt(HURT_RADIUS * HURT_RADIUS - dy * dy) : 0.0f;
}

} // namespace

static float cubicInTime(float previous, float from, float to, float next,
                         float time, float span, float previousTime, float nextTime)
{
	// Barry–Goldman interpolation for the nonuniform key times in AnimationPlayer.
	const auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
	const float fraction = time / span;
	const float before = previousTime < 0.0f ? lerp(previous, from, (time - previousTime) / -previousTime) : from;
	const float middle = lerp(from, to, fraction);
	const float after = nextTime > span ? lerp(to, next, (time - span) / (nextTime - span)) : to;
	return lerp(lerp(before, middle, (time - previousTime) / (span - previousTime)),
	            lerp(middle, after, time / nextTime), fraction);
}

void evalVecTrack(const VileOnFootVecKey* allKeys, const VileOnFootVecTrack& tr, float t, float& outX, float& outY)
{
	if (tr.count <= 0)
		return;
	const VileOnFootVecKey* keys = allKeys + tr.start;
	if (tr.count == 1 || t <= keys[0].time)
	{
		outX = keys[0].x;
		outY = keys[0].y;
		return;
	}
	const int n = tr.count;
	if (t >= keys[n - 1].time)
	{
		outX = keys[n - 1].x;
		outY = keys[n - 1].y;
		return;
	}
	for (int i = 0; i + 1 < n; ++i)
	{
		if (t <= keys[i + 1].time)
		{
			const float span = keys[i + 1].time - keys[i].time;
			const float time = t - keys[i].time;
			if (span <= 0.0f)
			{
				outX = keys[i + 1].x;
				outY = keys[i + 1].y;
				return;
			}
			if (tr.interp == 2)
			{
				const int i0 = i > 0 ? i - 1 : 0;
				const int i3 = (i + 2 < n) ? i + 2 : n - 1;
				const float previousTime = keys[i0].time - keys[i].time;
				const float nextTime = keys[i3].time - keys[i].time;
				outX = cubicInTime(keys[i0].x, keys[i].x, keys[i + 1].x, keys[i3].x, time, span, previousTime, nextTime);
				outY = cubicInTime(keys[i0].y, keys[i].y, keys[i + 1].y, keys[i3].y, time, span, previousTime, nextTime);
			}
			else
			{
				const float u = time / span;
				outX = keys[i].x + (keys[i + 1].x - keys[i].x) * u;
				outY = keys[i].y + (keys[i + 1].y - keys[i].y) * u;
			}
			return;
		}
	}
	outX = keys[n - 1].x;
	outY = keys[n - 1].y;
}

int evalIntTrack(const VileOnFootIntKey* allKeys, const VileOnFootIntTrack& tr, float t, int fallback)
{
	if (tr.count <= 0)
		return fallback;
	const VileOnFootIntKey* keys = allKeys + tr.start;
	int result = fallback;
	for (int i = 0; i < tr.count; ++i)
	{
		if (t >= keys[i].time)
			result = keys[i].value;
		else
			break;
	}
	return result;
}

void reset(bool clearDialogSeen)
{
	const bool seen = clearDialogSeen ? false : g_vile.dialogSeen;
	g_vile = {};
	g_vile.dialogSeen = seen;
	g_vile.hp = MAX_HP;
	g_vile.speedScale = BASE_SPEED_SCALE;
	g_vile.spriteX = 297.0f;
	g_vile.spriteY = -189.0f;
	g_vile.damageX = 297.0f;
	g_vile.damageY = -192.0f;
	g_vile.flip = true;
	g_vile.canShoot = true;
	g_vile.body = { VOF_JUMP, 0, 0 };
	g_vile.bodyPlaying = true;
	g_vile.dashSmokeAnim = vfxFindAnim("dashSmoke");
	s_rng = static_cast<u32>(svcGetSystemTick()) ^ 0x51A3711Eu;
}

void startEncounter(bool showDialog)
{
	bossDeathReset();
	reset(false);
	g_vile.showDialog = showDialog && !g_vile.dialogSeen;
	audioStopLoops();
	audioSetBgm(-1);
	setPhase(Phase::Warning);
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
	return g_vile.phase != Phase::Dormant && g_vile.phase != Phase::Fight;
}

bool freezesWorld()
{
	return g_vile.phase == Phase::Warning || g_vile.phase == Phase::Dialogue;
}

bool startedDying()
{
	return g_vile.phase == Phase::Dying;
}

void update(Player& player, float dt, bool worldFrozen)
{
	if (player.hp <= 0)
	{
		if (g_vile.phase != Phase::Dormant)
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
				startActionAnim(VOF_ACT_INTRO, player);
				if (g_vile.showDialog)
					audioSetBgm(9); // PreBossBattleSong
				setPhase(Phase::IntroJump);
			}
			break;

		case Phase::IntroJump:
			advanceBody();
			if (!g_vile.introLanded)
				advanceActionPlayer(player, dt);
			if (g_vile.introLanded && g_vile.ticks >= DIALOG_DELAY_TICKS)
			{
				if (g_vile.showDialog)
				{
					dialogStart(sigma3VileDialog, sizeof(sigma3VileDialog) / sizeof(*sigma3VileDialog));
					setPhase(Phase::Dialogue);
				}
				else
				{
					audioSetBgm(-1);
					setPhase(Phase::BarFill);
				}
			}
			break;

		case Phase::Dialogue:
			advanceBody();
			if (dialogFinished())
			{
				g_vile.dialogSeen = true;
				g_vile.showDialog = false;
				audioSetBgm(-1);
				setPhase(Phase::BarFill);
			}
			break;

		case Phase::BarFill:
			advanceBody();
			// sigma3_level.tscn WarningLabel: boss_song3 = "VileThemeSong" (track 1).
			if (bossHud::updateBarFill(g_vile.ticks, MAX_HP, g_vile.shownHp, 1))
			{
				// vile_boss.gd starts with action = "landing", which runs dashLeft first,
				// then resets to idle and consumes first_action = "jump" (jumpRight).
				g_vile.action = Action::Dash;
				g_vile.actionInProgress = false;
				g_vile.canShoot = true;
				g_vile.animPlaying = false;
				setPhase(Phase::Fight);
			}
			break;

		case Phase::Fight:
			updateFightLogic(player, dt);
			break;

		case Phase::Dying:
			updateShots(player, dt);
			if (!g_vile.deathStarted)
			{
				advanceBody();
				if (g_vile.body.frame == 2)
				{
					g_vile.deathStarted = true;
					bossDeathStart(VOF_SPAWN_X + g_vile.spriteX, VOF_SPAWN_Y + g_vile.spriteY,
					               DYING_EXPLODE_TICKS, 48, true, true, true);
				}
			}
			else if (bossDeathFinished())
			{
				gameStateCompleteSigma3();
				setPhase(Phase::Exit);
			}
			break;
	}
}

void damagePlayer(Player& player)
{
	if (g_vile.phase != Phase::Fight || player.hp <= 0)
		return;
	damagePlayerFromShots(player);
	if (g_vile.contactCooldown > 0 || g_vile.invuln > INVULN_TICKS - HITBOX_DISABLED_TICKS)
		return;
	const collision::Rect r = collision::playerRect(player);
	const float halfW = capsuleHalfWidth(r.top, r.bottom);
	if (halfW <= 0.0f)
		return;
	const float cx = VOF_SPAWN_X + g_vile.damageX;
	const float cy = VOF_SPAWN_Y + g_vile.damageY;
	if (collision::playerBodyOverlaps(player, { cx - halfW, cy - HURT_HALF_H, cx + halfW, cy + HURT_HALF_H }))
	{
		const int before = player.hp;
		playerDamage(&player, CONTACT_DAMAGE, cx);
		if (player.hp < before)
			g_vile.contactCooldown = CONTACT_COOLDOWN;
	}
}

void trace(BusterSweep& sweep)
{
	if (g_vile.phase != Phase::Fight)
		return;
	const float halfW = capsuleHalfWidth(sweep.y - sweep.halfH, sweep.y + sweep.halfH);
	if (halfW <= 0.0f)
		return;
	const float cx = VOF_SPAWN_X + g_vile.damageX;
	const float cy = VOF_SPAWN_Y + g_vile.damageY;
	sweep.test(cx - halfW, cy - HURT_HALF_H, cx + halfW, cy + HURT_HALF_H,
	           BUSTER_VILE_ONFOOT_BOSS, 0, false);
}

int hp(int)
{
	return g_vile.phase == Phase::Fight ? g_vile.hp : 0;
}

int shotDamage(int, const PlayerShot& shot)
{
	// vile_boss.gd: weakness_to_snow = true; enemy_health -= max(ceil(damage_amount - 2), 1).
	int raw = 2;
	if (shot.kind == SHOT_NONE)
		raw = shot.damage;
	else if (shot.kind == SHOT_HADOUKEN)
		raw = 64;
	else if (shot.weapon == WEAPON_SNOW)
		raw = (shot.kind == SHOT_SNOW_CHARGED || shot.pierces) ? 8 : 6;
	else if (shot.weapon != WEAPON_BUSTER)
	{
		switch (shot.kind)
		{
			case SHOT_FIRE_CHARGED:
			case SHOT_AIR_CHARGED:
			case SHOT_SWAMP_SHIELD:
			case SHOT_DESERT_CHARGED:
			case SHOT_TRAIN_CHARGED:
			case SHOT_WATER_CHARGED:
			case SHOT_SPACE_SHIELD:
				raw = 3;
				break;
			default:
				raw = shot.pierces ? 3 : 2;
				break;
		}
	}
	else
	{
		switch (shot.kind)
		{
			case SHOT_CHARGE1: raw = 3; break;
			case SHOT_CHARGE2: raw = (gameState.upgradesUnlocked & UPGRADE_BUSTER) ? 5 : 4; break;
			case SHOT_CHARGE_BEAM: raw = 5; break;
			default: raw = shot.damage > 2 ? 3 : 2; break;
		}
	}
	return std::max(raw - 2, 1);
}

void hit(int, int damage, WeaponId weapon)
{
	if (g_vile.phase != Phase::Fight || g_vile.invuln > 0)
		return;

	g_vile.hp = g_vile.hp > damage ? g_vile.hp - damage : 0;
	g_vile.invuln = INVULN_TICKS;
	g_vile.weakHit = weapon == WEAPON_SNOW;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShakeAt(2.0f, VOF_SPAWN_X, VOF_SPAWN_Y, true);

	if (g_vile.hp <= 6)
		g_vile.speedScale = 1.6f;
	else if (g_vile.hp <= 12)
		g_vile.speedScale = 1.5f;
	else if (g_vile.hp <= 16)
		g_vile.speedScale = 1.4f;
	else if (g_vile.hp <= 20)
		g_vile.speedScale = 1.3f;
	else if (g_vile.hp <= 28)
		g_vile.speedScale = 1.2f;

	if (g_vile.hp == 0)
	{
		disableShotsDamage();
		g_vile.animPlaying = false;
		playBody(VOF_DYING);
		audioStopLoops();
		setPhase(Phase::Dying);
	}
}

} // namespace sigma3::vileOnFoot
