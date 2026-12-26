/* Shared boss death sequence: hitstop, explosions, smoke, BossDeathWhite and BossDeathFx. */
#include <3ds.h>
#include <math.h>
#include <stdint.h>

#include "audio.h"
#include "boss_death.h"
#include "camera.h"
#include "vfx.h"

namespace {

constexpr int MAX_RAYS = 16;
constexpr int WHITE_FADE_IN_TICKS = 58;  // 0.9667s (fire_level.tscn Outtro)
constexpr int WHITE_FADE_OUT_TICKS = 90; // 1.5s fade-out after boss vanishes
constexpr int BLACK_TICKS = 216;            // 3.6s TurnToBlack ramp
constexpr int VANISH_TICKS = 278;           // 4.633s TurnToBlack alpha -> 0
constexpr int RADIAL_DELAY_TICKS = 24;      // 0.4s BossDeathFx Timer
constexpr int OUTRO_MUSIC_TICK = 90;        // 1.5s: white fade ends -> BossDefeatedSong (X stays idle)
constexpr int OUTRO_VICTORY_TICK = 580;     // +8.167s (fire_level.tscn outtro): bossDefeated pose + helmet gleam
constexpr int OUTRO_COMPLETE_SFX_TICK = 582;// +8.200s: upgradeAndStageSelect SFX
constexpr int OUTRO_TELEPORT_TICK = 702;    // +10.200s: start teleportOut animation
constexpr int OUTRO_BEAM_TICK = 732;        // +0.5s: X becomes beam ascending at 650 px/s
constexpr int OUTRO_CLEAR_TICK = 822;       // +1.5s: transition to Stage Select
constexpr float TELEPORT_SPEED = 650.0f;

struct Ray
{
	int life;
	float x, y, vx, vy;
};

struct State
{
	bool active, whiteFade, radialFx, playOutro, finished, stageClear, beamActive;
	bool genericEffects;
	int ticks, dyingTicks, outroTicks, exitTicks;
	const BossDeathPresentation* presentation;
	float cx, cy, beamX, beamY;
	uint32_t rng;
	Ray rays[MAX_RAYS];
};

State s;

int randRange(int lo, int hi)
{
	s.rng = s.rng * 1664525u + 1013904223u;
	return lo + (int)((s.rng >> 16) % (unsigned)(hi - lo + 1));
}

void spawnRay()
{
	for (Ray& r : s.rays)
	{
		if (r.life > 0)
			continue;
		const float angle = (float)randRange(0, 359) * 0.0174533f;
		const float speed = (float)randRange(141, 220);
		r.life = 24;
		r.x = s.cx + cosf(angle) * 10.0f;
		r.y = s.cy + sinf(angle) * 10.0f;
		r.vx = cosf(angle) * speed;
		r.vy = sinf(angle) * speed;
		return;
	}
}

void updateRays(float dt)
{
	for (Ray& r : s.rays)
	{
		if (r.life <= 0)
			continue;
		--r.life;
		r.x += r.vx * dt;
		r.y += r.vy * dt;
	}
}

} // namespace

void bossDeathReset()
{
	s = {};
	s.rng = (uint32_t)svcGetSystemTick() ^ 0x6C8E9CF5u;
	if (s.rng == 0)
		s.rng = 0x6C8E9CF5u;
}

void bossDeathStart(float centerX, float centerY, int dyingTicks, int hitstopTicks,
                    bool whiteFade, bool radialFx, bool playOutro, bool genericEffects,
                    const BossDeathPresentation* presentation)
{
	const uint32_t seed = s.rng ? s.rng : ((uint32_t)svcGetSystemTick() ^ 0x6C8E9CF5u);
	s = {};
	s.active = true;
	s.whiteFade = whiteFade;
	s.radialFx = radialFx;
	s.playOutro = playOutro;
	s.genericEffects = genericEffects;
	s.ticks = -hitstopTicks;
	s.dyingTicks = dyingTicks;
	s.presentation = presentation;
	s.cx = centerX;
	s.cy = centerY;
	s.rng = seed;
	if (!presentation)
		audioSetBgm(-1);
}

void bossDeathSetCenter(float centerX, float centerY)
{
	if (!s.active)
		return;
	s.cx = centerX;
	s.cy = centerY;
}

bool bossDeathActive()
{
	return s.active;
}

void bossDeathStartExitTeleport(bool keepDeathPresentation)
{
	if (keepDeathPresentation && s.active)
	{
		s.exitTicks = 1;
		return;
	}
	bossDeathReset();
	s.active = s.finished = s.playOutro = true;
	s.outroTicks = OUTRO_TELEPORT_TICK - 1;
}

bool bossDeathHitstop()
{
	return s.active && !s.finished && s.ticks < 0;
}

bool bossDeathFinished()
{
	return s.finished;
}

int bossDeathElapsedTicks() { return s.ticks; }

bool bossDeathSpriteHidden()
{
	return s.active && (s.finished || s.ticks >= VANISH_TICKS);
}

bool bossDeathSpriteTint(C2D_ImageTint& outTint)
{
	if (!s.active || s.ticks < 0)
		return false;
	const float k = s.ticks < BLACK_TICKS ? (float)s.ticks / (float)BLACK_TICKS : 1.0f;
	const float a = s.ticks < BLACK_TICKS ? 1.0f :
	                s.ticks < VANISH_TICKS ? 1.0f - (float)(s.ticks - BLACK_TICKS) / (float)(VANISH_TICKS - BLACK_TICKS) :
	                0.0f;
	C2D_PlainImageTint(&outTint, C2D_Color32(0, 0, 0, (u8)(a * 255.0f)), k);
	return true;
}

const char* bossDeathPlayerAnim()
{
	if (s.exitTicks)
		return "teleportOut";
	if (!s.active || !s.finished || !s.playOutro)
		return nullptr;
	if (s.outroTicks >= OUTRO_TELEPORT_TICK)
		return "teleportOut";
	if (s.outroTicks >= OUTRO_VICTORY_TICK)
		return "bossDefeated";
	return nullptr;
}

bool bossDeathPlayerHidden()
{
	if (s.exitTicks)
		return s.beamActive;
	return s.active && s.finished && s.playOutro && s.outroTicks >= OUTRO_BEAM_TICK;
}

bool bossDeathStageClear()
{
	return s.stageClear;
}

void bossDeathUpdate(float dt, float playerX, float playerY)
{
	if (!s.active)
		return;
	if (s.exitTicks)
	{
		if (++s.exitTicks == OUTRO_BEAM_TICK - OUTRO_TELEPORT_TICK + 1)
		{
			s.beamActive = true;
			s.beamX = playerX;
			s.beamY = playerY - 26.0f;
			audioPlaySfx(SFX_TELEPORT_OUT);
		}
		if (s.beamActive)
			s.beamY -= TELEPORT_SPEED * dt;
	}
	if (s.finished)
	{
		updateRays(dt);
		++s.outroTicks;
		if (!s.playOutro)
		{
			const int clearTick = s.presentation ? s.presentation->whiteClearTick : s.dyingTicks + WHITE_FADE_OUT_TICKS;
			if (!s.exitTicks && (!s.whiteFade || s.dyingTicks + s.outroTicks >= clearTick))
				s.active = false;
			return;
		}
		if (s.outroTicks == OUTRO_MUSIC_TICK)
			audioSetBgm(8);
		if (s.outroTicks == OUTRO_COMPLETE_SFX_TICK)
			audioPlaySfx(SFX_MENU_CONFIRM);
		if (s.outroTicks == OUTRO_BEAM_TICK)
		{
			s.beamActive = true;
			s.beamX = playerX;
			s.beamY = playerY - 26.0f;
			audioPlaySfx(SFX_TELEPORT_OUT);
		}
		if (s.beamActive)
			s.beamY -= TELEPORT_SPEED * dt;
		if (s.outroTicks >= OUTRO_CLEAR_TICK)
			s.stageClear = true;
		return;
	}
	++s.ticks;
	if (s.ticks == 0)
		audioSetBgm(-1);
	if (s.ticks < 0)
		return;

	updateRays(dt);
	if (s.genericEffects && s.ticks % 6 == 0)
	{
		vfxSpawnExplosion(s.cx + (float)randRange(-25, 25), s.cy + (float)randRange(-30, 20),
		                  randRange(0, 1) != 0);
		cameraShake(1.2f);
		if (s.ticks % 12 == 0)
			audioPlaySfxAtVolume(SFX_ENEMY_EXPLOSION, 0.75f);
	}
	if (s.genericEffects && s.ticks % 5 == 0)
	{
		static int smokeAnim = -2;
		if (smokeAnim == -2)
			smokeAnim = vfxFindAnim("dashSmoke");
		if (smokeAnim >= 0)
			vfxSpawn(smokeAnim, s.cx + (float)randRange(-22, 22), s.cy + (float)randRange(-24, 18),
			         0.0f, -18.0f, randRange(0, 1), vfxAnimLength(smokeAnim));
	}
	if (s.radialFx && s.ticks >= RADIAL_DELAY_TICKS && s.ticks % 15 == 0)
		spawnRay();
	if (s.ticks >= s.dyingTicks)
	{
		s.finished = true;
		s.outroTicks = 0;
	}
}

void bossDeathDrawBackdrop(float viewX, float viewY, float viewWidth, float viewHeight)
{
	if (!s.active || !s.whiteFade || s.ticks < 0)
		return;
	const int fullTick = s.presentation ? s.presentation->whiteFullTick : WHITE_FADE_IN_TICKS;
	const int releaseTick = s.presentation ? s.presentation->whiteReleaseTick : s.dyingTicks;
	const int clearTick = s.presentation ? s.presentation->whiteClearTick : s.dyingTicks + WHITE_FADE_OUT_TICKS;
	const int tick = s.ticks + s.outroTicks;
	float alpha = 1.0f;
	if (tick < fullTick)
		alpha = float(tick) / fullTick;
	else if (tick > releaseTick)
		alpha = fmaxf(0.0f, float(clearTick - tick) / (clearTick - releaseTick));
	if (alpha > 0.0f)
		C2D_DrawRectSolid(viewX, viewY, 0.0f, viewWidth, viewHeight,
		                  C2D_Color32(255, 255, 255, (u8)(alpha * 255.0f)));
}

void drawDeathBeams(float sx, float sy)
{
	if (s.finished || s.ticks < RADIAL_DELAY_TICKS)
		return;
	// 6 frames of bossDeathFX.png (561x597) with the 10-step flicker sequence [0,-,1,2,-,3,-,4,5,-].
	static const int8_t seq[10] = { 0, -1, 1, 2, -1, 3, -1, 4, 5, -1 };
	static const uint8_t counts[6] = { 5, 3, 3, 4, 4, 4 };
	static const float degs[6][5] = {
		{ 90.0f, 155.0f, 215.0f, 255.0f, 345.0f },
		{ 100.0f, 205.0f, 335.0f, 0.0f, 0.0f },
		{ 30.0f, 160.0f, 275.0f, 0.0f, 0.0f },
		{ 80.0f, 170.0f, 305.0f, 335.0f, 0.0f },
		{ 25.0f, 130.0f, 250.0f, 290.0f, 0.0f },
		{ 130.0f, 155.0f, 250.0f, 345.0f, 0.0f },
	};
	const float t = (s.ticks - RADIAL_DELAY_TICKS) / 60.0f;
	const int step = (int)(t * (6.0f + 0.45f * t)) % 10;
	const int frame = seq[step];
	if (frame < 0)
		return;
	const u32 core = C2D_Color32(255, 245, 130, 150);
	const u32 tip = C2D_Color32(255, 248, 170, 20);
	for (int i = 0; i < counts[frame]; ++i)
	{
		const float a = degs[frame][i] * 0.0174533f;
		const float half = 0.052f; // ~3 deg half-angle cone
		const float len = 250.0f;
		const float x1 = sx + cosf(a - half) * len, y1 = sy + sinf(a - half) * len;
		const float x2 = sx + cosf(a + half) * len, y2 = sy + sinf(a + half) * len;
		C2D_DrawTriangle(sx, sy, core, x1, y1, tip, x2, y2, tip, 0.0f);
	}
}

void bossDeathDraw(float offsetX, float offsetY)
{
	if (!s.active)
		return;
	if (s.beamActive)
	{
		const float bx = floorf(s.beamX + offsetX);
		const float by = floorf(s.beamY + offsetY);
		C2D_DrawRectSolid(bx - 5.0f, by - 28.0f, 0.0f, 10.0f, 56.0f, C2D_Color32(48, 170, 255, 190));
		C2D_DrawRectSolid(bx - 2.0f, by - 32.0f, 0.0f, 4.0f, 64.0f, C2D_Color32(225, 250, 255, 255));
	}
	if (s.presentation && s.presentation->drawRays && !s.finished && s.ticks >= 0)
		s.presentation->drawRays(s.cx + offsetX, s.cy + offsetY, s.ticks);
	if (!s.radialFx)
		return;
	drawDeathBeams(s.cx + offsetX, s.cy + offsetY);
	for (const Ray& r : s.rays)
	{
		if (r.life <= 0)
			continue;
		const float len = sqrtf(r.vx * r.vx + r.vy * r.vy);
		if (len <= 1.0f)
			continue;
		const float dx = r.vx / len * 25.0f, dy = r.vy / len * 25.0f;
		const float sx = r.x + offsetX, sy = r.y + offsetY;
		const u32 col = r.life > 12 ? C2D_Color32(160, 195, 225, 220) : C2D_Color32(220, 240, 255, 180);
		C2D_DrawLine(sx - dx, sy - dy, col, sx + dx, sy + dy, col, 1.5f, 0.0f);
	}
}

void bossDeathDrawLights(float offsetX, float offsetY, C2D_Image radialLight)
{
	if (!s.active || !s.radialFx || s.finished || s.ticks < RADIAL_DELAY_TICKS)
		return;
	const float t = (s.ticks - RADIAL_DELAY_TICKS) / 60.0f;
	const float phase = t * (6.0f + 0.45f * t);
	const int step = (int)phase % 10;
	if (step == 1 || step == 4 || step == 6 || step == 9)
		return;
	const float r = 70.0f + (float)(step % 3) * 35.0f;
	const float sx = s.cx + offsetX, sy = s.cy + offsetY;
	if (sx + r < -8.0f || sx - r > 408.0f || sy + r < -8.0f || sy - r > 248.0f)
		return;
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(210, 240, 255, 110), 1.0f);
	C2D_DrawImageAt(radialLight, sx - r, sy - r, 0.0f, &tint,
	                2.0f * r / radialLight.subtex->width, 2.0f * r / radialLight.subtex->height);
}
