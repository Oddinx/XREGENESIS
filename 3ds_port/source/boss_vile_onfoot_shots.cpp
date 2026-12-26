#include "boss_vile_onfoot_internal.h"

#include <algorithm>
#include <cmath>

#include "audio.h"
#include "camera.h"
#include "player_internal.h"
#include "props.h"

namespace sigma3::vileOnFoot {
namespace {

constexpr int LINEAR_SHOT_LIFE = 180;     // 3.0 s
constexpr float LINEAR_SHOT_SPEED = 320.0f;
constexpr float LINEAR_SHOT_ROT = 300.0f;
constexpr int LINEAR_SHOT_DAMAGE = 4;
constexpr float LINEAR_SHOT_RADIUS = 3.0f;

constexpr int AIMED_SHOT_LIFE = 180;      // 3.0 s
constexpr int AIMED_SHOT_DAMAGE = 6;
constexpr float AIMED_SHOT_RADIUS = 5.0f;

constexpr int FIRE_WALL_DAMAGE = 8;
constexpr float FIRE_DMG_OFFSET_X = 1.3743764f; // FireWall/Damage node position in vile_boss_fire_shot.tscn
constexpr float FIRE_DMG_OFFSET_Y = -47.0f;

void spawnFireTrail(float x, float y)
{
	for (FireTrail& tr : g_vile.fireTrails)
	{
		if (tr.active)
			continue;
		tr = { true, x, y, { VOF_FIRE_TRAIL, 0, 0 } };
		return;
	}
}

void evaluateFireShot(FireShot& f, float prevTime, float nextTime, bool initial)
{
	const VileFireAnimDef& def = vileFireAnimDefs[f.dirIndex];
	evalVecTrack(vileFireVecKeys, def.ballPos, nextTime, f.ballX, f.ballY);
	f.ballVisible = evalIntTrack(vileFireIntKeys, def.ballVisible, nextTime, f.ballVisible ? 1 : 0) != 0;
	evalVecTrack(vileFireVecKeys, def.wallPos, nextTime, f.wallX, f.wallY);
	f.wallVisible = evalIntTrack(vileFireIntKeys, def.wallVisible, nextTime, f.wallVisible ? 1 : 0) != 0;
	f.dmgDisabled = evalIntTrack(vileFireIntKeys, def.dmgDisabled, nextTime, f.dmgDisabled ? 1 : 0) != 0;
	evalVecTrack(vileFireVecKeys, def.dmgPos, nextTime, f.dmgX, f.dmgY);
	evalVecTrack(vileFireVecKeys, def.dmgSize, nextTime, f.dmgW, f.dmgH);

	const VileOnFootIntKey* animKeys = vileFireIntKeys + def.wallAnim.start;
	for (int i = 0; i < def.wallAnim.count; ++i)
	{
		const bool crossed = initial ? (animKeys[i].time <= nextTime)
		                             : (animKeys[i].time > prevTime && animKeys[i].time <= nextTime);
		if (crossed)
			animPlay(f.wallAnim, animKeys[i].value);
	}

	const VileOnFootIntKey* frmKeys = vileFireIntKeys + def.wallFrame.start;
	for (int i = 0; i < def.wallFrame.count; ++i)
	{
		const bool crossed = initial ? (frmKeys[i].time <= nextTime)
		                             : (frmKeys[i].time > prevTime && frmKeys[i].time <= nextTime);
		if (crossed)
		{
			const auto& clip = vileOnFootAnims[f.wallAnim.id];
			f.wallAnim.frame = std::max(0, std::min(frmKeys[i].value, clip.count - 1));
			f.wallAnim.ticks = 0;
		}
	}

	for (int i = 0; i < def.eventCount; ++i)
	{
		const VileOnFootEvent& ev = vileFireEvents[def.eventStart + i];
		const bool crossed = initial ? (ev.time <= nextTime)
		                             : (ev.time > prevTime && ev.time <= nextTime);
		if (!crossed)
			continue;
		switch (ev.kind)
		{
			case VOF_FIRE_EV_SHAKE:
				cameraShakeAt(2.0f, f.spawnX + f.wallX, f.spawnY + f.wallY);
				audioPlaySfx(SFX_FIRE3);
				break;
			case VOF_FIRE_EV_PLAY_LOOP:
				f.wallPlaying = true;
				animPlay(f.wallAnim, VOF_FIRE_WALL_LOOP);
				break;
			case VOF_FIRE_EV_CREATE_TRAIL:
				spawnFireTrail(f.spawnX + f.wallX, f.spawnY + f.wallY + 24.0f);
				break;
			case VOF_FIRE_EV_END_SHOT:
				f.active = false;
				return;
			default:
				break;
		}
	}
}

} // namespace

void clearShots()
{
	for (LinearShot& s : g_vile.linearShots)
		s.active = false;
	for (AimedShot& s : g_vile.aimedShots)
		s.active = false;
	for (FireShot& f : g_vile.fireShots)
		f.active = false;
	for (FireTrail& tr : g_vile.fireTrails)
		tr.active = false;
	for (ShotFlash& fl : g_vile.flashes)
		fl.active = false;
}

void disableShotsDamage()
{
	for (AimedShot& s : g_vile.aimedShots)
		s.damageDisabled = true;
	for (FireShot& f : g_vile.fireShots)
		f.damageDisabled = true;
}

void spawnShotFlash(float x, float y)
{
	for (ShotFlash& fl : g_vile.flashes)
	{
		if (fl.active)
			continue;
		fl = { true, x, y, { VOF_SHOT_FLASH, 0, 0 } };
		return;
	}
}

void spawnLinearShot(bool high)
{
	const float sx = VOF_SPAWN_X + g_vile.spriteX;
	const float sy = VOF_SPAWN_Y + g_vile.spriteY;
	const int dir = g_vile.flip ? -1 : 1;
	const float dx = high ? 7.0f : 21.0f;
	const float flashDy = high ? -10.0f : 0.0f;
	const float shotY = VOF_SPAWN_Y - (high ? 30.0f : 15.0f);
	const float shotX = sx + dir * dx;

	spawnShotFlash(shotX, sy + flashDy);
	cameraShakeAt(1.5f, shotX, shotY);
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);

	for (LinearShot& s : g_vile.linearShots)
	{
		if (s.active)
			continue;
		s = { true, dir, LINEAR_SHOT_LIFE, shotX, shotY, 0.0f, 0.0f, { VOF_SHOT, 0, 0 } };
		return;
	}
}

void spawnAimedShot(const Player& player)
{
	const float sx = VOF_SPAWN_X + g_vile.spriteX;
	const float sy = VOF_SPAWN_Y + g_vile.spriteY;
	const float shotX = sx + (g_vile.flip ? -18.0f : 18.0f);
	const float shotY = sy + 3.0f;

	spawnShotFlash(shotX, shotY);
	audioPlaySfx(SFX_ENEMY_SOUND1);
	cameraShakeAt(1.0f, shotX, shotY);

	// vile_boss_aimed_shot.gd: target = GameManager.player_position + Vector2(15, 0)
	const float targetX = (player.x - PLAYER_GODOT_X_OFFSET) + 15.0f;
	const float targetY = player.y;
	float dx = targetX - shotX;
	float dy = targetY - shotY;
	const float len = std::sqrt(dx * dx + dy * dy);
	if (len > 0.001f)
	{
		dx /= len;
		dy /= len;
	}
	else
	{
		dx = g_vile.flip ? -1.0f : 1.0f;
		dy = 0.0f;
	}
	const float speed = 350.0f + g_vile.speedScale * 20.0f;

	for (AimedShot& s : g_vile.aimedShots)
	{
		if (s.active)
			continue;
		s = { true, false, AIMED_SHOT_LIFE, shotX, shotY, dx * speed, dy * speed, { VOF_AIMED_START_SHOT, 0, 0 } };
		return;
	}
}

void spawnFireShot(const Player& player)
{
	const float sx = VOF_SPAWN_X + g_vile.spriteX;
	const float sy = VOF_SPAWN_Y + g_vile.spriteY;
	spawnShotFlash(sx, sy - 10.0f);
	audioPlaySfx(SFX_ENEMY_SOUND1);

	const float spawnX = sx;
	const float spawnY = VOF_SPAWN_Y - 90.0f;
	cameraShakeAt(3.0f, spawnX, spawnY);
	const float playerOriginX = player.x - PLAYER_GODOT_X_OFFSET;
	const int dirIndex = spawnX > playerOriginX ? 0 : 1;

	for (FireShot& f : g_vile.fireShots)
	{
		if (f.active)
			continue;
		f = {};
		f.active = true;
		f.dirIndex = dirIndex;
		f.wallFlip = vileFireAnimDefs[dirIndex].wallFlip;
		f.spawnX = spawnX;
		f.spawnY = spawnY;
		f.speedScale = g_vile.speedScale + 0.2f;
		f.ballAnim = { VOF_FIRE_BALL, 0, 0 };
		f.wallAnim = { VOF_FIRE_WALL_START, 0, 0 };
		f.wallX = 0.0f;
		f.wallY = 60.0f;
		f.dmgDisabled = true;
		evaluateFireShot(f, 0.0f, 0.0f, true);
		return;
	}
}

void updateShots(const Player&, float dt)
{
	for (LinearShot& s : g_vile.linearShots)
	{
		if (!s.active)
			continue;
		if (--s.life <= 0)
		{
			s.active = false;
			continue;
		}
		s.vx += (s.dir * LINEAR_SHOT_SPEED - s.vx) * 0.8f;
		s.x += s.vx * dt;
		s.angle += LINEAR_SHOT_ROT * dt;
		advanceClip(s.anim);
	}

	for (AimedShot& s : g_vile.aimedShots)
	{
		if (!s.active)
			continue;
		if (--s.life <= 0)
		{
			s.active = false;
			continue;
		}
		s.x += s.vx * dt;
		s.y += s.vy * dt;
		advanceClip(s.anim);
		if (s.anim.id == VOF_AIMED_START_SHOT && s.anim.frame == 3)
			animPlay(s.anim, VOF_AIMED_SHOT);
		if (!s.damageDisabled &&
		    worldBoxSolid(s.x - AIMED_SHOT_RADIUS, s.y - AIMED_SHOT_RADIUS,
		                  s.x + AIMED_SHOT_RADIUS, s.y + AIMED_SHOT_RADIUS))
			s.active = false;
	}

	for (FireShot& f : g_vile.fireShots)
	{
		if (!f.active)
			continue;
		const float prevTime = f.time;
		const float nextTime = prevTime + dt * f.speedScale;
		f.time = nextTime;
		advanceClip(f.ballAnim);
		if (f.wallPlaying && advanceClip(f.wallAnim))
			f.wallPlaying = false;
		evaluateFireShot(f, prevTime, nextTime, false);
	}

	for (FireTrail& tr : g_vile.fireTrails)
	{
		if (!tr.active)
			continue;
		advanceClip(tr.anim);
		if (tr.anim.frame >= 8)
			tr.active = false;
	}

	for (ShotFlash& fl : g_vile.flashes)
	{
		if (!fl.active)
			continue;
		advanceClip(fl.anim);
		if (fl.anim.frame >= 6)
			fl.active = false;
	}
}

void damagePlayerFromShots(Player& player)
{
	if (player.hp <= 0)
		return;

	for (LinearShot& s : g_vile.linearShots)
	{
		if (!s.active)
			continue;
		const collision::Rect box = {
			s.x - LINEAR_SHOT_RADIUS, s.y - 1.0f - LINEAR_SHOT_RADIUS,
			s.x + LINEAR_SHOT_RADIUS, s.y - 1.0f + LINEAR_SHOT_RADIUS
		};
		if (collision::playerBodyOverlaps(player, box))
		{
			playerDamage(&player, LINEAR_SHOT_DAMAGE, s.x);
			s.active = false;
		}
	}

	for (AimedShot& s : g_vile.aimedShots)
	{
		if (!s.active || s.damageDisabled)
			continue;
		const collision::Rect box = {
			s.x - AIMED_SHOT_RADIUS, s.y - AIMED_SHOT_RADIUS,
			s.x + AIMED_SHOT_RADIUS, s.y + AIMED_SHOT_RADIUS
		};
		if (collision::playerBodyOverlaps(player, box))
		{
			playerDamage(&player, AIMED_SHOT_DAMAGE, s.x);
			s.active = false;
		}
	}

	for (const FireShot& f : g_vile.fireShots)
	{
		if (!f.active || f.damageDisabled || f.dmgDisabled || !f.wallVisible)
			continue;
		const float cx = f.spawnX + f.wallX + FIRE_DMG_OFFSET_X + f.dmgX;
		const float cy = f.spawnY + f.wallY + FIRE_DMG_OFFSET_Y + f.dmgY;
		const float hw = f.dmgW * 0.5f;
		const float hh = f.dmgH * 0.5f;
		if (collision::playerBodyOverlaps(player, { cx - hw, cy - hh, cx + hw, cy + hh }))
			playerDamage(&player, FIRE_WALL_DAMAGE, cx);
	}
}

} // namespace sigma3::vileOnFoot
