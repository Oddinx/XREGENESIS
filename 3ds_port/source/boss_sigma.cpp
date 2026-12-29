#include "boss_sigma.h"
#include "sigma4_boss_shots.h"

#include <algorithm>
#include <cmath>

#include "achievements.h"
#include "audio.h"
#include "boss_death.h"
#include "boss_hit_fx.h"
#include "camera.h"
#include "collision_rect.h"
#include "game_state.h"
#include "game_view.h"
#include "lighting.h"
#include "sigma4_internal.h"
#include "sigma4_lights.h"
#include "sigma4_progression.h"
#include "sigma4_stage.h"
#include "sigma_boss_data.h"
#include "vfx.h"

namespace sigma4 {
namespace {

Tex3DS_SubTexture s_rects[sizeof(sigmaRects) / sizeof(*sigmaRects)];
Tex3DS_SubTexture s_rayRects[sizeof(sigmaDeathRayRects) / sizeof(*sigmaDeathRayRects)];
BossAtlas s_rayAtlas = { {}, s_rayRects, nullptr, nullptr, nullptr };

}

BossAtlas sigmaAtlas = { {}, s_rects, sigmaSteps, sigmaClips, sigmaPoses, true };

namespace sigma {
namespace {

enum class Phase { Dormant, Drop, DialogDelay, Dialog, Bar, Fight, Dying, Done };
enum class Action { Dash, Idle, AirDash, GroundShot, BigSwing, OnWall, WallShot, Block };

constexpr int DASH_PATH_TICKS = 20;

struct Sigma
{
	BossBody body;
	SpriteAnim anim, mouth;
	Phase phase;
	Action action;
	int hp, invuln, dir, timer, blockCooldown, previousAction, effectTick;
	bool weakHit, showDialog, firstAction, startedDash, takeoff, deathStarted, headOff, blockPending;
	int hudTick, hudHp, hudStarts[MAX_HP], deathFxTick, deathHitTicks, ageTicks;
	float dashSpeed, shotSpeedScale;
	float dashPath[DASH_PATH_TICKS][2];
	VfxStream dashDust, chargeDust;
	float dashDustStart, chargeDustStart;
};

Sigma s;
constexpr float HALF_W = 6.0f, BODY_TOP = -13.0f, FEET = 35.0f;
constexpr int BODY_DAMAGE = 10, ATTACK_DAMAGE = 12;
constexpr int INVULN_TICKS = 18;
constexpr int WALL_CLOSE_RAY = 11;
constexpr float PLAYER_RAY_Y = 15.0f;
constexpr int DEATH_TICKS = 510, DEATH_BLACK_TICK = 224, DEATH_FADE_TICK = 328;

void idle()
{
	s.action = Action::Idle;
	s.timer = 24;
	s.body.vx = s.body.vy = 0.0f;
	animPlay(s.anim, SG_IDLE);
}

bool canBlock()
{
	return s.phase == Phase::Fight && s.body.grounded && s.blockCooldown == 0 &&
	       s.action != Action::Dash && s.action != Action::GroundShot && s.action != Action::BigSwing &&
	       s.anim.id != SG_SWING;
}

void beginBlock()
{
	s.action = Action::Block;
	s.blockCooldown = 180;
	s.body.vx = s.body.vy = 0.0f;
	animPlay(s.anim, SG_BLOCK);
}

int facingPlayer(const Player& player) { return player.x - SIGMA4_PLAYER_ORIGIN_X < s.body.x ? -1 : 1; }

bool playerRay(const Player& player, float dx, float dy)
{
	const float x = s.body.x, y = s.body.y + PLAYER_RAY_Y;
	// RayCastLeft/Right/Up/Down in sigma.tscn collide only with layer 2 (X).
	return collision::playerBodyOverlaps(player, {
		std::min(x, x + dx), std::min(y, y + dy),
		std::max(x, x + dx) + (dx == 0.0f ? 1.0f : 0.0f),
		std::max(y, y + dy) + (dy == 0.0f ? 1.0f : 0.0f),
	});
}

bool attach(int wallDir)
{
	return bossAttachWall(s.body, wallDir, WALL_CLOSE_RAY, HALF_W, BODY_TOP, FEET);
}

void landOnWall()
{
	s.dir = -s.dir;
	s.body.vx = s.body.vy = 0.0f;
	s.action = Action::OnWall;
	animPlay(s.anim, SG_ON_WALL);
}

void beginAirDash(const Player& player)
{
	s.action = Action::AirDash;
	s.startedDash = false;
	s.takeoff = false;
	if (bossWall(s.body, -1, 25))
		s.dir = 1;
	else if (bossWall(s.body, 1, 25))
		s.dir = -1;
	else
		s.dir = facingPlayer(player);
	s.anim = { s.body.grounded ? SG_DASH : SG_AIR_DASH, 0, 0, false };
}

void choose(const Player& player)
{
	int next = int(Action::BigSwing); // sigma.tscn first_action = "bigSwingAttack"
	if (!s.firstAction)
	{
		next = bossPick(4);
		if (next >= s.previousAction)
			++next;
		if (next == int(Action::AirDash) && player.y - 15.0f > s.body.y)
			next = int(Action::Dash);
	}
	s.firstAction = false;
	s.previousAction = next;
	s.action = Action(next);
	switch (s.action)
	{
		case Action::Dash:
		{
			const bool left = playerRay(player, -325.0f, 0.0f);
			if (left || playerRay(player, 325.0f, 0.0f))
			{
				s.dir = left ? -1 : 1;
				animPlay(s.anim, SG_DASH);
			}
			else
				idle();
			break;
		}
		case Action::AirDash: beginAirDash(player); break;
		case Action::GroundShot:
			s.dir = facingPlayer(player);
			animPlay(s.anim, SG_SHOOT);
			break;
		case Action::BigSwing:
			s.dir = facingPlayer(player);
			animPlay(s.anim, SG_BIG_SWING_ATTACK);
			audioPlaySfx(SFX_SIGMA_CHARGE_UP);
			break;
		default: idle(); break;
	}
}

void shoot(const Player& player, bool wall)
{
	const float x = std::round(s.body.x) + s.dir * (wall ? 33.0f : 25.0f);
	const float y = std::round(s.body.y) + (wall ? 4.0f : 1.0f);
	const float dx = player.x - SIGMA4_PLAYER_ORIGIN_X + 15.0f - x, dy = player.y - y;
	const float speed = 350.0f + s.shotSpeedScale * 20.0f;
	const float scale = speed / std::max(0.01f, std::hypot(dx, dy));
	spawnBossShot(BossShot::SigmaFlash, x, y);
	spawnBossShot(BossShot::Aimed, x, y, dx * scale, dy * scale);
	audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
	cameraShakeAt(1.0f, x, y, true);
}

void stepDust(VfxStream& stream, float& firstEmission, float dt, bool emitting)
{
	const bool wasEmitting = stream.lastEmission == stream.time;
	stream.time += dt;
	if (emitting)
	{
		if (!wasEmitting)
			firstEmission = stream.time;
		stream.lastEmission = stream.time;
	}
}

void updateDust(float dt)
{
	++s.effectTick;
	float* position = s.dashPath[s.effectTick % DASH_PATH_TICKS];
	position[0] = s.body.x;
	position[1] = s.body.y;
	const bool fighting = s.phase == Phase::Fight;
	stepDust(s.dashDust, s.dashDustStart, dt * sigmaDashDust[3], fighting && (s.anim.id == SG_DASH || s.anim.id == SG_AIR_DASH));
	stepDust(s.chargeDust, s.chargeDustStart, dt * sigmaChargeDust[3],
	         fighting && s.anim.id == SG_BIG_SWING_ATTACK && s.anim.frame >= 3 && s.anim.frame < 39);
}

void drawDust(float ox, float oy)
{
	const float gain = std::max(0.0f, ambientGain());
	const auto shade = [gain](u32 color) {
		return C2D_Color32(u8(gain * (color & 255u)), u8(gain * ((color >> 8) & 255u)),
		                   u8(gain * ((color >> 16) & 255u)), color >> 24);
	};
	if (s.chargeDust.time - s.chargeDust.lastEmission < sigmaChargeDust[2])
		for (int i = 0; i < sigmaChargeDustCount; ++i)
		{
			VfxStreamParticle p;
			if (!vfxSampleStream(s.chargeDust, sigmaChargeDust[2], sigmaChargeDustCount, i, 0x355bu, p) ||
			    s.chargeDust.time - p.age < s.chargeDustStart)
				continue;
			const float angle = (p.offsetX + 1.0f) * 3.14159265f;
			const auto& m = sigmaChargeDustMotion;
			const float fraction = (p.offsetY + 1.0f) * 0.5f;
			const float radius = m[2] + fraction * (m[3] - m[2]);
			const float ax = std::cos(angle), ay = std::sin(angle);
			const float retract = 0.5f * (m[4] + fraction * (m[5] - m[4])) * p.age * p.age;
			const float px = ox + s.body.x + sigmaChargeDust[0] + ax * (m[0] * radius + retract);
			const float py = oy + s.body.y + sigmaChargeDust[1] + ay * (m[1] * radius + retract);
			const u32 color = sigmaEffectRamp(sigmaChargeDustStops, sigmaChargeDustColors, 3, p.age / sigmaChargeDust[2]);
			C2D_DrawRectSolid(std::round(px), std::round(py), 0.07f, 1.0f, 1.0f, shade(color));
		}
	if (s.dashDust.time - s.dashDust.lastEmission >= sigmaDashDust[2])
		return;
	const C2D_Image dust = sigmaAtlas.image(sigmaDashDustRect);
	C2D_SetTintMode(C2D_TintMult);
	for (int i = 0; i < sigmaDashDustCount; ++i)
	{
		VfxStreamParticle p;
		if (!vfxSampleStream(s.dashDust, sigmaDashDust[2], sigmaDashDustCount, i, 0x70912u, p) ||
		    s.dashDust.time - p.age < s.dashDustStart)
			continue;
		const int age = std::min(s.effectTick, int(std::round(p.age * 60.0f / sigmaDashDust[3])));
		const float* position = s.dashPath[(s.effectTick - age) % DASH_PATH_TICKS];
		const auto& m = sigmaDashDustMotion;
		const float scale = m[3] + (p.offsetY + 1.0f) * 0.5f * (1.0f - m[3]);
		const float x = ox + position[0] + sigmaDashDust[0] + m[0] * p.offsetX;
		const float y = oy + position[1] + sigmaDashDust[1] + m[1] * p.offsetY + 0.5f * m[2] * p.age * p.age;
		const u32 color = sigmaEffectRamp(sigmaDashDustStops, sigmaDashDustColors, 6, p.age / sigmaDashDust[2]);
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, shade(color), 1.0f);
		C2D_DrawImageAt(dust, std::round(x - 0.5f * dust.subtex->width * scale),
		                std::round(y - 0.5f * dust.subtex->height * scale), 0.08f, &tint, scale, scale);
	}
	C2D_SetTintMode(C2D_TintSolid);
}

void updateFight(const Player& player, float dt)
{
	BossBody& b = s.body;
	const int previousFrame = s.anim.frame;
	sigmaAtlas.advance(s.anim);
	const bool changed = s.anim.frame != previousFrame;
	if (s.blockPending && canBlock())
		beginBlock();
	s.blockPending = false;
	switch (s.action)
	{
		case Action::Idle:
			if (--s.timer <= 0)
				choose(player);
			break;
		case Action::Dash:
			if (s.anim.id == SG_DASH && s.anim.frame >= 1)
				b.vx = s.dir * s.dashSpeed;
			else if (s.anim.id == SG_SWING && s.anim.frame >= 4)
				idle();
			break;
		case Action::AirDash:
			if (!s.startedDash && s.anim.frame >= 1)
			{
				s.startedDash = true;
				s.takeoff = b.grounded;
				b.vx = s.dir * s.dashSpeed;
				b.vy = (s.takeoff || player.y < b.y ? -120.0f : 120.0f) + bossRandom(-25.0f, 25.0f);
			}
			else if (s.startedDash)
			{
				if (attach(s.dir))
					landOnWall();
				else if (!s.takeoff && b.grounded)
					idle();
			}
			break;
		case Action::OnWall:
			if (!attach(-s.dir))
				beginAirDash(player);
			else if (s.anim.frame >= 3)
			{
				if (!playerRay(player, 0.0f, -220.0f) && !playerRay(player, 0.0f, 220.0f) && bossPick(4) == 0)
				{
					s.action = Action::WallShot;
					animPlay(s.anim, SG_ON_WALL_SHOOT);
				}
				else
					beginAirDash(player);
			}
			break;
		case Action::GroundShot:
		case Action::WallShot:
		{
			const bool wall = s.action == Action::WallShot;
			if (wall && !attach(-s.dir))
			{
				beginAirDash(player);
				break;
			}
			if (changed && s.anim.frame >= 3 && s.anim.frame <= 15 && s.anim.frame % 2)
				shoot(player, wall);
			if (!wall)
				s.dir = facingPlayer(player);
			if (s.anim.frame >= 17)
			{
				if (wall)
					beginAirDash(player);
				else
					idle();
			}
			break;
		}
		case Action::BigSwing:
			if (changed && s.anim.frame == 39)
			{
				const float x = b.x + 65.0f * s.dir;
				spawnBossShot(BossShot::Swing, x, b.y, 200.0f * s.dir);
				audioPlaySfx(SFX_SIGMA_BIG_SWING);
				cameraShakeAt(3.0f, x, b.y, true);
			}
			if (s.anim.frame >= 41)
				idle();
			break;
		case Action::Block:
			if (s.anim.frame >= 3)
				idle();
			break;
	}
	if (s.action == Action::Dash)
	{
		if (playerRay(player, s.dir * 35.0f, 0.0f))
		{
			b.vx = 0.0f;
			animPlay(s.anim, SG_SWING);
		}
		if (bossWall(b, s.dir, 25))
		{
			s.dir = -s.dir;
			idle();
		}
	}
	const bool wall = bossMove(b, dt, HALF_W, BODY_TOP, FEET);
	if (wall && s.action == Action::AirDash && s.startedDash && attach(s.dir))
		landOnWall();
	updateDust(dt);
}

void throwCape()
{
	s.phase = Phase::Bar;
	animPlay(s.anim, SG_THROW_CAPE);
	spawnBossShot(BossShot::Cape, s.body.x + 30.0f, s.body.y - 20.0f, 0.0f, -350.0f);
	audioSetBgm(-1);
}

void updateDeathEffects(int tick)
{
	if (tick == s.deathFxTick || tick <= 0 || tick >= DEATH_TICKS)
		return;
	s.deathFxTick = tick;
	const float x = std::round(s.body.x), y = std::round(s.body.y);
	if (tick % 6 == 0)
	{
		const float px = x + bossRandom(-25.0f, 25.0f), py = y + bossRandom(-45.0f, 45.0f);
		vfxSpawnLitEnemyExplosion(px, py, bossPick(2) != 0, 0.12f, gameState.lightsEnabled);
		const int variant = bossPick(3);
		playSigmaExplosionSound(variant, sigmaExplosionGain(variant, px, py - 30.0f));
		cameraShakeAt(1.2f, px, py - 30.0f, true);
	}
	if (tick % 9 == 0)
	{
		const float px = x + bossRandom(-25.0f, 20.0f), py = y + bossRandom(-40.0f, 20.0f);
		spawnBossShot(BossShot::MediumSmoke, px, py, bossPick(2));
	}
}

void drawDeathParticle(float x, float y, float elapsed, float alpha)
{
	const auto& motion = sigmaDeathParticleMotion;
	const float time = elapsed * motion[1] / motion[0];
	const uint32_t emission = uint32_t(time);
	const float age = time - emission;
	const uint32_t seed = (emission + uint32_t(s.ageTicks)) * 2654435761u;
	const float angle = float(seed >> 16) * (6.2831853f / 65536.0f);
	const float speed = motion[2] + (motion[3] - motion[2]) * (float(seed & 0xffffu) / 65535.0f);
	const float distance = age * motion[0] * speed;
	const C2D_Image image = s_rayAtlas.image(sigmaDeathParticle);
	const u32 color = sigmaEffectRamp(sigmaDeathParticleStops, sigmaDeathParticleColors, 4, age);
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, (color & 0xffffffu) | (u32((color >> 24) * alpha) << 24), 1.0f);
	C2D_DrawImageAtRotated(image, std::round(x + std::cos(angle) * distance),
	                       std::round(y + std::sin(angle) * distance), 0.14f, angle - 1.5707963f, &tint);
}

void drawDeathRays(float x, float y, int tick)
{
	const auto& playback = sigmaDeathRayPlayback;
	const float elapsed = tick / 60.0f;
	if (elapsed < playback[1])
		return;
	// Godot's hidden sprite autoplays at 6 fps. It accelerates after the Timer.
	const float visibleTime = elapsed - playback[1];
	const float phase = (s.ageTicks / 60.0f + elapsed + 0.5f * playback[2] * visibleTime * visibleTime) * playback[0];
	constexpr int frameCount = sizeof(sigmaDeathRayFrames) / sizeof(*sigmaDeathRayFrames);
	const auto& frame = sigmaDeathRayFrames[int(phase) % frameCount];
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32f(1.0f, 1.0f, 1.0f, playback[3]), 1.0f);
	C2D_Flush();
	C3D_SetScissor(GPU_SCISSOR_NORMAL, TOP_HEIGHT - VIEW_BOTTOM, TOP_WIDTH - VIEW_RIGHT,
	               TOP_HEIGHT - VIEW_Y, TOP_WIDTH - VIEW_X);
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C2D_SetTintMode(C2D_TintMult);
	for (int i = frame[0]; i < frame[1]; ++i)
	{
		const auto& tile = sigmaDeathRayTiles[i];
		const C2D_Image image = s_rayAtlas.image(tile[0]);
		const float left = x + tile[1], top = y + tile[2];
		if (left < VIEW_RIGHT && top < VIEW_BOTTOM &&
		    left + image.subtex->width > VIEW_X && top + image.subtex->height > VIEW_Y)
			C2D_DrawImageAt(image, left, top, 0.14f, &tint);
	}
	drawDeathParticle(x, y, elapsed, playback[3]);
	C2D_Flush();
	C2D_SetTintMode(C2D_TintSolid);
	C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
	C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
}

constexpr BossDeathPresentation DEATH_PRESENTATION = {
	sigmaDeathWhiteTicks[0], sigmaDeathWhiteTicks[1], sigmaDeathWhiteTicks[2], drawDeathRays,
};

bool drawHitFlash(float ox, float oy, bool lethal = false)
{
	C2D_ImageTint tint;
	u32 opacity = 0xff000000u;
	if (!lethal)
	{
		const auto* hit = bossHitTint(tint, s.invuln, INVULN_TICKS, 0xffffffffu, s.weakHit);
		if (!hit || hit->corners[0].blend == 0.0f)
			return false;
		opacity = tint.corners[0].color & 0xff000000u;
	}
	const bool lit = lighting::waterLightsActive();
	const auto beam = lit ? lighting::waterBeamColor(s.body.x, s.body.y, 2) : lighting::BeamColor{};
	const float gain = lit ? ambientGain() + 0.52f : 1.0f;
	// Godot multiplies the sprite channels. Preserve the dark outlines and the
	// strong blue channel instead of filling the silhouette with a flat color.
	const u32 rgb = scaledTint((gain + beam.rgb[0]) * sigmaHitModulate[0] / 4.0f,
	                           (gain + beam.rgb[1]) * sigmaHitModulate[1] / 4.0f,
	                           (gain + beam.rgb[2]) * sigmaHitModulate[2] / 4.0f);
	C2D_PlainImageTint(&tint, (rgb & 0xffffffu) | opacity, 1.0f);
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	auto* boost = C3D_GetTexEnv(5);
	const C3D_TexEnv previous = *boost;
	C3D_TexEnvInit(boost);
	C3D_TexEnvScale(boost, C3D_RGB, GPU_TEVSCALE_4);
	sigmaAtlas.draw(s.anim, s.body.x + ox, s.body.y + oy, s.dir > 0, 0.0f, &tint);
	lighting::endWaterScaledTint();
	*C3D_GetTexEnv(5) = previous;
	C2D_SetTintMode(C2D_TintSolid);
	return true;
}

} // namespace

bool load()
{
	return sigmaAtlas.load("romfs:/boss_sigma.t3x", sigmaRects, sizeof(sigmaRects) / sizeof(*sigmaRects)) &&
	       s_rayAtlas.load("romfs:/boss_sigma_death_fx.t3x", sigmaDeathRayRects,
	                       sizeof(sigmaDeathRayRects) / sizeof(*sigmaDeathRayRects));
}
void reset()
{
	s = {};
	achievementsResetSigmaFight();
}
void exit() { reset(); s_rayAtlas.release(); sigmaAtlas.release(); }

void spawn(bool showDialog)
{
	s = {};
	achievementsBeginSigmaFight();
	s.phase = Phase::Drop;
	s.body = { float(sigmaSpawn[0]), float(sigmaSpawn[1]), 0.0f, 50.0f, false };
	s.anim = { SG_WEAR_CAPE, 0, 0, false };
	s.mouth = { SG_MOUTH_DEFAULT, 0, 0, false };
	s.hp = MAX_HP;
	s.dir = -1;
	s.dashSpeed = 480.0f;
	s.shotSpeedScale = 1.0f;
	s.firstAction = true;
	s.showDialog = showDialog;
	s.dashDust.lastEmission = s.chargeDust.lastEmission = -1.0f;
}

bool barFilling() { return s.phase == Phase::Bar; }
bool dying() { return s.phase == Phase::Dying; }
bool deathDone() { return s.phase == Phase::Done; }
float damageSourceX() { return s.body.x; }
C2D_Image debrisImage(int rect) { return sigmaAtlas.tex.data ? sigmaAtlas.image(rect) : C2D_Image{}; }

void setHudHp(int shownHp)
{
	for (int i = s.hudHp; i < shownHp; ++i)
		s.hudStarts[i] = s.hudTick;
	s.hudHp = shownHp;
}

bool capsuleTouchesPlayer(const Player& player, float x, float y, float radius, float halfSpine)
{
	if (!collision::playerBodyOverlaps(player, { x - radius, y - halfSpine - radius,
	                                           x + radius, y + halfSpine + radius }))
		return false;
	const float ax = std::fabs(x - player.x);
	const float top = y - halfSpine - player.y, bottom = y + halfSpine - player.y;
	const float upper = player.dashing && !player.dashJump ? -16.0f : -PLAYER_HITBOX_HEIGHT;
	const float dx = std::max(0.0f, ax - PLAYER_HITBOX_WIDTH * 0.5f);
	const float dy = std::max({ 0.0f, top + 5.0f, upper - bottom });
	const float r2 = radius * radius;
	if (dx * dx + dy * dy < r2 ||
	    collision::playerBodyOverlaps(player, { x, y - halfSpine, x, y + halfSpine }))
		return true;

	// The foot tapers below the wide part of the player polygon in player.tscn.
	constexpr float foot[][2] = { { 7, -5 }, { 6, -3 }, { 4, -1 }, { 0, 0 } };
	for (unsigned i = 0; i + 1 < sizeof(foot) / sizeof(*foot); ++i)
	{
		const float vx = foot[i][0], vy = foot[i][1];
		const float ex = foot[i + 1][0] - vx, ey = foot[i + 1][1] - vy;
		const float footY = std::max({ 0.0f, top - vy, vy - bottom });
		if ((ax - vx) * (ax - vx) + footY * footY < r2)
			return true;
		for (float end : { top, bottom })
		{
			const float px = ax - vx, py = end - vy;
			const float t = std::max(0.0f, std::min(1.0f, (px * ex + py * ey) / (ex * ex + ey * ey)));
			const float qx = px - t * ex, qy = py - t * ey;
			if (qx * qx + qy * qy < r2)
				return true;
		}
	}
	const float footY = std::max({ 0.0f, top, -bottom });
	return ax * ax + footY * footY < r2;
}

void startFight()
{
	s.phase = Phase::Fight;
	idle();
}

void update(Player& player, float dt, bool worldFrozen)
{
	if (!s.deathStarted)
		++s.ageTicks;
	if (s.phase == Phase::Dialog && dialogFinished())
	{
		throwCape();
		return;
	}
	if (s.phase == Phase::Dialog && dialogSpeakerTalking(DLG_SIGMA))
		sigmaAtlas.advance(s.mouth);
	if (s.phase == Phase::Dying)
	{
		if (!bossDeathHitstop() && !worldFrozen)
		{
			++s.hudTick;
			if (s.deathHitTicks > 0)
				--s.deathHitTicks;
			sigmaAtlas.advance(s.anim);
			updateDust(dt);
		}
		if (!s.deathStarted && s.anim.frame >= 1)
		{
			s.deathStarted = true;
			bossDeathStart(std::round(s.body.x), std::round(s.body.y), DEATH_TICKS, 48,
			               true, false, false, false, &DEATH_PRESENTATION);
		}
		if (!s.headOff && s.anim.frame >= 3)
		{
			s.headOff = true;
			const float dx = player.x - SIGMA4_PLAYER_ORIGIN_X - s.body.x;
			const float dy = player.y - (s.body.y - 9.0f);
			if (dx * dx + dy * dy <= 300.0f * 300.0f)
				vfxSpawnDebris(sigmaHead, s.body.x, s.body.y - 9.0f, 1, DEBRIS_SIGMA4_SIGMA);
		}
		if (s.deathStarted && bossDeathFinished())
			s.phase = Phase::Done;
		else if (s.deathStarted)
			updateDeathEffects(bossDeathElapsedTicks());
		return;
	}
	if (worldFrozen)
		return;
	switch (s.phase)
	{
		case Phase::Drop:
			sigmaAtlas.advance(s.anim);
			s.body.vy = 50.0f;
			// Spawn overlaps the ceiling. The descent must reach its interior before solid sweeps.
			if (s.body.y + BODY_TOP < sigmaEntryClear)
				s.body.y += 50.0f * dt;
			else
				bossMove(s.body, dt, HALF_W, BODY_TOP, FEET);
			if (s.body.grounded)
			{
				fadeLightsUp();
				if (s.showDialog)
				{
					s.phase = Phase::DialogDelay;
					s.timer = 180;
				}
				else
					throwCape();
			}
			break;
		case Phase::DialogDelay:
			sigmaAtlas.advance(s.anim);
			if (--s.timer <= 0)
			{
				s.phase = Phase::Dialog;
				dialogStart(sigmaDialog, sizeof(sigmaDialog) / sizeof(*sigmaDialog));
			}
			break;
		case Phase::Bar:
			++s.hudTick;
			sigmaAtlas.advance(s.anim);
			if (s.anim.id == SG_THROW_CAPE && s.anim.frame >= 3)
				animPlay(s.anim, SG_IDLE);
			break;
		case Phase::Fight:
			++s.hudTick;
			if (s.invuln > 0) --s.invuln;
			if (s.blockCooldown > 0) --s.blockCooldown;
			updateFight(player, dt);
			break;
		default: break;
	}
}

void trace(BusterSweep& sweep)
{
	if (s.phase != Phase::Fight)
		return;
	const bool projectile = !sweep.homing && sweep.shotKind != SHOT_NONE && sweep.shotKind != SHOT_SWAMP_SHIELD;
	bool guardHit = false;
	float guardImpact = 0.0f;
	if (projectile && s.body.grounded && s.anim.id != SG_SHOOT &&
	    s.anim.id != SG_SWING && s.anim.id != SG_BIG_SWING_ATTACK)
	{
		const float x = s.body.x - sigmaGuardBox[0] * s.dir;
		const float y = s.body.y + sigmaGuardBox[1];
		sweep.test(x - sigmaGuardBox[2], y - sigmaGuardBox[3], x + sigmaGuardBox[2], y + sigmaGuardBox[3],
		           BUSTER_SIGMA_BOSS, 0, true);
		guardHit = sweep.target == BUSTER_SIGMA_BOSS && sweep.armored;
		guardImpact = sweep.impactX;
	}
	const float y = s.body.y + sigmaDamageCapsule[0];
	const float r = sigmaDamageCapsule[1], spine = sigmaDamageCapsule[2];
	const float dy = sweep.homing ? 0.0f : std::max(0.0f, std::fabs(sweep.y - y) - sweep.halfH - spine);
	if (dy < r)
	{
		const float halfWidth = std::sqrt(r * r - dy * dy);
		sweep.testBoss(s.body.x - halfWidth, y - spine - r, s.body.x + halfWidth,
		               y + spine + r, BUSTER_SIGMA_BOSS, 0, false, (projectile || sweep.saber) && s.invuln > 0);
	}
	// The sword guard and the post-hit immunity both deflect shots. Only the
	// guard raises the sword, and only when it was the first shape encountered.
	if (guardHit && sweep.impactX == guardImpact && canBlock())
		s.blockPending = true;
}

int hp(int) { return s.phase == Phase::Fight ? s.hp : 0; }

int shotDamage(int, const PlayerShot& shot)
{
	// BossBase gives ChargedShot2 four base damage even after the Fire Stage upgrade.
	const int baseDamage = shot.kind == SHOT_CHARGE2 ? 4 : weaponsBossShotDamage(shot, WEAPON_SPACE);
	return std::max(1, (baseDamage + 2) / 3);
}

void hit(int, int damage, WeaponId weapon)
{
	if (s.phase != Phase::Fight || (s.invuln > 0 && !weaponsSaberFollowup()))
		return;
	s.hp = std::max(0, s.hp - damage);
	setHudHp(s.hp);
	for (int i = 0; i < s.hudHp; ++i)
		s.hudStarts[i] = s.hudTick;
	s.invuln = INVULN_TICKS;
	s.weakHit = weapon == WEAPON_SPACE;
	audioPlaySfx(SFX_ENEMY_HIT);
	cameraShakeAt(2.0f, s.body.x, s.body.y, true);
	if (s.hp == 0)
	{
		s.phase = Phase::Dying;
		s.deathHitTicks = sigmaDeathHitTicks;
		s.body.vx = s.body.vy = 0.0f;
		animPlay(s.anim, SG_DYING);
		return;
	}
	if (s.hp <= 28)
	{
		s.dashSpeed += 10.0f;
		s.shotSpeedScale = s.hp <= 6 ? 1.5f : s.hp <= 12 ? 1.4f : s.hp <= 16 ? 1.3f : s.hp <= 20 ? 1.2f : 1.1f;
	}
}

void damagePlayer(Player& player)
{
	if (s.phase != Phase::Fight)
		return;
	if (s.anim.id == SG_SWING && s.anim.frame >= 1 && s.anim.frame < 3)
	{
		const float x = s.body.x - sigmaSwordBox[0] * s.dir;
		const float y = s.body.y + sigmaSwordBox[1];
		if (collision::playerBodyOverlaps(player, { x - sigmaSwordBox[2], y - sigmaSwordBox[3],
		                                           x + sigmaSwordBox[2], y + sigmaSwordBox[3] }))
			playerDamage(&player, ATTACK_DAMAGE, s.body.x);
	}
	if (capsuleTouchesPlayer(player, s.body.x, s.body.y + sigmaDamageCapsule[0],
	                         sigmaDamageCapsule[1], sigmaDamageCapsule[2]))
		playerDamage(&player, BODY_DAMAGE, s.body.x);
}

void draw(float ox, float oy)
{
	if (s.phase == Phase::Dormant || s.phase == Phase::Done)
		return;
	if (s.phase == Phase::Drop && lighting::waterLightsActive())
	{
		// The room has reached its blackout before SpawnSigmaTimer expires. The
		// baked cel keeps the three small lights on the corresponding body pixels.
		sigmaAtlas.draw(s.anim, s.body.x + ox, s.body.y + oy, false, 0.0f, nullptr, sigmaAltRects);
		return;
	}
	drawDust(ox, oy);
	const int deathTick = s.deathStarted ? bossDeathElapsedTicks() : -1;
	if (dying() && s.deathHitTicks > 0)
		drawHitFlash(ox, oy, true);
	else if (dying() && deathTick >= 0)
	{
		// Sigma's TurnToBlack holds opaque black before fading it out by 8.5 s.
		const float value = std::max(0.0f, 1.0f - float(deathTick) / DEATH_BLACK_TICK);
		const float alpha = std::min(1.0f, float(DEATH_TICKS - deathTick) / (DEATH_TICKS - DEATH_FADE_TICK));
		const bool lit = lighting::waterLightsActive();
		u32 color = C2D_Color32f(value, value, value, alpha);
		if (lit)
		{
			const auto beam = lighting::waterBeamColor(s.body.x, s.body.y, 2);
			const float gain = ambientGain() + 0.52f;
			const u32 rgb = scaledTint(value * (gain + beam.rgb[0]), value * (gain + beam.rgb[1]),
			                           value * (gain + beam.rgb[2]));
			color = (rgb & 0x00ffffffu) | (color & 0xff000000u);
			lighting::beginWaterScaledTint();
		}
		C2D_ImageTint deathTint;
		C2D_PlainImageTint(&deathTint, color, 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		sigmaAtlas.draw(s.anim, s.body.x + ox, s.body.y + oy, s.dir > 0, 0.0f, &deathTint);
		if (lit)
			lighting::endWaterScaledTint();
		C2D_SetTintMode(C2D_TintSolid);
	}
	else if (dying() || !drawHitFlash(ox, oy))
	{
		const bool combatLighting = s.phase == Phase::Fight && gameState.lightsEnabled;
		// The combat cels already contain Sigma's own lights and the arena's settled ambient.
		const float energy = combatLighting ? SIGMA4_FADE_UP_LIMIT : 0.52f;
		drawBossBody(sigmaAtlas, s.anim, s.body, ox, oy, s.dir > 0, 0.0f, energy,
		             dying() ? 0 : s.invuln, INVULN_TICKS, s.weakHit,
		             combatLighting ? sigmaAltRects : nullptr);
	}
	if (s.phase == Phase::Dialog && dialogSpeakerTalking(DLG_SIGMA))
		sigmaAtlas.draw(s.mouth, s.body.x + ox, s.body.y + oy);
}

void drawHud(int shownHp, float x, float y, float width)
{
	if (s.phase < Phase::Bar || s.phase == Phase::Done)
		return;
	static_assert(sizeof(sigmaHudPips) / sizeof(*sigmaHudPips) == MAX_HP, "Sigma HUD size");
	const float cx = x + width + sigmaHudOrigin[0], cy = y + sigmaHudOrigin[1];
	const auto& black = sigmaHudBlack;
	C2D_DrawRectSolid(std::round(cx + black[0]), std::round(cy + black[1]), 0.2f,
	                  black[2] - black[0], black[3] - black[1], C2D_Color32(24, 24, 24, 255));
	const int hp = std::min(shownHp, s.hp);
	for (int i = 0; i < hp; ++i)
	{
		const int id = i < 32 ? SG_HUD_FIRST_DEFAULT : SG_HUD_SECOND_DEFAULT;
		const auto& clip = sigmaClips[id];
		int ticks = (s.hudTick - s.hudStarts[i]) * BOSS_ANIM_TICK;
		int cel = 0;
		while (cel < clip.count - 1 && ticks >= sigmaSteps[clip.start + cel].ticks)
			ticks -= sigmaSteps[clip.start + cel++].ticks;
		const auto& step = sigmaSteps[clip.start + cel];
		if (step.rect < 0)
			continue;
		const C2D_Image pip = sigmaAtlas.image(step.rect);
		const float px = cx + sigmaHudPips[i][0] + (step.centerX2 - pip.subtex->width) * 0.5f;
		const float py = cy + sigmaHudPips[i][1] + (step.centerY2 - pip.subtex->height) * 0.5f;
		C2D_DrawImageAt(pip, std::round(px), std::round(py), 0.201f);
	}
	const C2D_Image frame = sigmaAtlas.image(sigmaBar[0]);
	C2D_DrawImageAt(frame, std::round(cx - 0.5f * frame.subtex->width),
	                std::round(cy - 0.5f * frame.subtex->height), 0.202f);
}

void submitLights()
{
	if (!lighting::waterLightsActive() || s.phase != Phase::Fight)
		return;
	float x = 0.0f, y = 0.0f;
	switch (s.anim.id)
	{
		case SG_AIR_DASH: x = -29; y = -3; break;
		case SG_BLOCK: x = 7; y = -1; break;
		case SG_DASH: x = -34; y = -6; break;
		case SG_IDLE: x = 37; y = -8; break;
		case SG_ON_WALL: x = -11; y = -15; break;
		case SG_ON_WALL_SHOOT: x = -27; y = -21; break;
		case SG_SHOOT: x = -37; y = -8; break;
		case SG_SWING: x = 33; y = -35; break;
		default: return;
	}
	constexpr float r = 0.2901961f, g = 0.8352941f;
	const float lx = s.body.x + x * s.dir, ly = s.body.y + y;
	submitBossLight(lx, ly, 1.5f, r, g, r, 6);
	submitBossLight(lx, ly, 2.0f, 4 * r, 4 * g, 4 * r, 4);

}

} // namespace sigma
} // namespace sigma4

