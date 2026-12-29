/* Flame Hoganmer's attack, particles and light, shared by Fire and Space. */
#include <stdint.h>
#include <string.h>

#include <math.h>

#include "audio.h"
#include "enemy_catalog.h"
#include "enemy_common.h"
#include "enemy_spiky.h"
#include "fire_enemy_internal.h"
#include "gameplay_anims.h"
#include "lighting.h"
#include "space_lights.h"
#include "stage.h"
#include "vfx.h"

namespace fireEnemy {

namespace {

constexpr int HOGAN_HP = 12;
constexpr int MAX_HOGAN_FLAMES = 128;
constexpr HoganFlameProfile FIRE_FLAME_PROFILE = {
	16.0f, 3.0f, 7.0f,
	83.0f, 98.0f, 0.7f, 1.85f,
	1.0f, -250.0f,
	1.0f, 1.0f,
	24, 10, 48,
	0.38f, { { 255, 255, 255, 255 }, { 201, 48, 0, 225 }, { 255, 188, 60, 0 } },
};
constexpr WalkerBody HOGAN_BODY = { 11.0f, 34, 0.0f, 0.0f };

struct FlameParticle
{
	float x, y, vx, vy;
	float scale, animSpeed;
	int age;
	int maxAge;
};

FlameParticle s_flames[MAX_HOGAN_FLAMES];
const HoganFlameProfile* s_flameProfile = &FIRE_FLAME_PROFILE;
int s_flameCapacity = FIRE_FLAME_PROFILE.capacity;
int s_nextFlame;
uint32_t s_feRng = 0x51F15EEDu;

void initHogan(Enemy& e, const Player&)
{
	animPlay(e.anim, FE_HOGAN_IDLE);
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, HOGAN_BODY);
}

float feRand01()
{
	s_feRng = s_feRng * 1664525u + 1013904223u;
	return (float)(s_feRng >> 16) / 65535.0f;
}

void spawnFlameParticle(float x, float y, float deg)
{
	const auto& profile = *s_flameProfile;
	float rad = deg * 0.017453292f;
	float spread = (feRand01() * 2.0f - 1.0f) * profile.spread * 0.017453292f;
	float a = rad + spread;
	float boxU = (feRand01() * 2.0f - 1.0f) * profile.halfWidth;
	float boxV = (feRand01() * 2.0f - 1.0f) * profile.halfHeight;
	float c = cosf(rad), s = sinf(rad);
	float px = x + boxU * c - boxV * s;
	float py = y + boxU * s + boxV * c;
	float spd = profile.minSpeed + feRand01() * (profile.maxSpeed - profile.minSpeed);
	float vx = -cosf(a) * spd;
	float vy = -sinf(a) * spd;
	float scale = profile.minScale + feRand01() * (profile.maxScale - profile.minScale);
	int life = profile.lifetimeTicks;
	if (profile.lifetimeVariation > 0)
		life += static_cast<int>(feRand01() * profile.lifetimeVariation);
	float animSpeed = profile.minAnimSpeed;
	if (profile.maxAnimSpeed > profile.minAnimSpeed)
		animSpeed += feRand01() * (profile.maxAnimSpeed - profile.minAnimSpeed);
	s_flames[s_nextFlame] = { px, py, vx, vy, scale, animSpeed, 0, life };
	if (++s_nextFlame == s_flameCapacity)
		s_nextFlame = 0;
}

void updateHogan(Enemy& e, const Player& player, float dt)
{
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, HOGAN_BODY, false, false);
	if (e.timer1 > 0)
		--e.timer1;
	float dx = player.x - e.x;
	float dy = (player.y - 16.0f) - (e.y - 17.0f);
	bool close = dx * dx + dy * dy < 160.0f * 160.0f;

	if (e.state == 0 && e.timer1 == 0 && close)
	{
		e.state = 1;
		animPlay(e.anim, FE_HOGAN_TRANSITION);
	}
	else if (e.state == 1 && e.anim.frame >= 1)
	{
		e.state = 2;
		animPlay(e.anim, FE_HOGAN_FLAME);
		e.timer1 = 240;
		e.scratch.hogan.flameX = e.dir > 0 ? 49.0f : -44.0f;
		e.scratch.hogan.flameY = 9.0f;
		e.scratch.hogan.emitX = e.dir > 0 ? 40.0f : -32.0f;
		e.scratch.hogan.emitY = -24.0f;
		e.scratch.hogan.emitDeg = e.dir > 0 ? 180.0f : 0.0f;
	}
	else if (e.state == 2 && e.timer1 == 0 && !close)
	{
		e.state = 3;
		animPlay(e.anim, FE_HOGAN_TRANSITION);
	}
	else if (e.state == 3 && e.anim.frame >= 1)
	{
		e.state = 0;
		animPlay(e.anim, FE_HOGAN_IDLE);
		e.timer1 = 240;
	}

	if (e.state == 2)
	{
		static constexpr float fxR[5] = { 49.0f, 33.0f, 30.0f, -2.0f, -25.0f };
		static constexpr float fyR[5] = { 9.0f, -27.0f, -32.0f, -41.0f, -35.0f };
		static constexpr float exR[5] = { 40.0f, 27.0f, 24.0f, -2.0f, -24.0f };
		static constexpr float eyR[5] = { -24.0f, -54.0f, -59.0f, -69.0f, -59.0f };
		static constexpr float edR[5] = { 180.0f, 131.0f, 131.0f, 90.0f, 60.0f };

		static constexpr float fxL[5] = { -44.0f, -31.0f, -27.0f, 2.0f, 36.0f };
		static constexpr float fyL[5] = { 9.0f, -27.0f, -33.0f, -41.0f, -37.0f };
		static constexpr float exL[5] = { -32.0f, -26.0f, -23.0f, 2.0f, 29.0f };
		static constexpr float eyL[5] = { -24.0f, -52.0f, -59.0f, -69.0f, -56.0f };
		static constexpr float edL[5] = { 0.0f, 42.0f, 48.0f, 90.0f, 127.0f };

		int f = e.anim.frame;
		int idx = (f == 0 || f == 10) ? 0 : (f == 1 || f == 9) ? 1 :
		          (f == 2 || f == 8) ? 2 : (f == 3 || f == 7) ? 3 : 4;
		float tx = e.dir > 0 ? fxR[idx] : fxL[idx];
		float ty = e.dir > 0 ? fyR[idx] : fyL[idx];
		e.scratch.hogan.flameX += (tx - e.scratch.hogan.flameX) * 0.5f;
		e.scratch.hogan.flameY += (ty - e.scratch.hogan.flameY) * 0.5f;
		e.scratch.hogan.emitX += ((e.dir > 0 ? exR[idx] : exL[idx]) - e.scratch.hogan.emitX) * 0.5f;
		e.scratch.hogan.emitY += ((e.dir > 0 ? eyR[idx] : eyL[idx]) - e.scratch.hogan.emitY) * 0.5f;
		e.scratch.hogan.emitDeg += ((e.dir > 0 ? edR[idx] : edL[idx]) - e.scratch.hogan.emitDeg) * 0.5f;
		for (int k = 0; k < 2; ++k)
			spawnFlameParticle(e.x + e.scratch.hogan.emitX, e.y + e.scratch.hogan.emitY, e.scratch.hogan.emitDeg);
	}
	advanceFe(e.anim);
}

EnemyHurtBox hoganHurtBox(const Enemy& e) { return { e.x, e.y - 17.0f, 11.0f, 17.0f }; }

bool hoganShield(const Enemy& e, EnemyHurtBox& out)
{
	if (e.state == 2)
		return false;
	float sx = e.x + (e.dir > 0 ? 21.0f : -17.0f);
	out = { sx, e.y - 17.0f, 6.0f, 17.0f };
	return true;
}

bool hoganFlame(const Enemy& e, EnemyHurtBox& out)
{
	if (e.state != 2)
		return false;
	float cx = e.x + e.scratch.hogan.flameX;
	float cy = e.y - 30.0f + e.scratch.hogan.flameY;
	out = { cx, cy, 12.0f, 12.0f };
	return true;
}

void hoganDebris(const Enemy& e) { spawnNearDebris(e.x, e.y, feHoganDebris, DEBRIS_FIRE_ENTITIES); }
void drawHogan(const Enemy& e, const EnemyDrawCtx& c)
{
	drawStep(e.anim, e.x, e.y - 22.0f, c.ox, c.oy, c.tint, e.dir > 0);
}

}

const EnemyDef HOGAN_DEF = {
	.hp = HOGAN_HP, .contactDamage = FIRE_CONTACT_DAMAGE,
	.init = initHogan, .update = updateHogan, .hurtBox = hoganHurtBox,
	.armorBox = hoganShield, .flameBox = hoganFlame,
	.debris = hoganDebris, .draw = drawHogan,
	.drawMargin = FIRE_DRAW_MARGIN, .explosionDy = -17.0f, .weakToWater = true
};

void hoganFlamesSubmitLights(const float (&rgb)[3], unsigned mask)
{
	if (!lighting::waterLightsActive())
		return;
	constexpr float radius = SPACE_HOGAN_FLAME_RADIUS;
	for (const Enemy& enemy : enemyPool)
	{
		EnemyHurtBox flame;
		if (!enemy.active || enemy.hp <= 0 || enemy.type != ENEMY_HOGANMER ||
		    !hoganFlame(enemy, flame) || !enemyNearView(flame.x, flame.y, radius))
			continue;
		// Godot positions fireGlowLight at the moving FireDamage collision shape.
		lighting::addWaterLight(flame.x, flame.y, radius, radius, 0.0f, rgb,
		                        mask, spaceLightSamples[SPACE_HOGAN_FLAME_GRADIENT],
		                        SPACE_LIGHT_GRADIENT_SIZE, SPACE_LIGHT_GRADIENT_SIZE);
	}
}

void hoganFlamesReset()
{
	hoganFlamesReset(FIRE_FLAME_PROFILE);
}

void hoganFlamesReset(const HoganFlameProfile& profile)
{
	memset(s_flames, 0, sizeof(s_flames));
	s_flameProfile = &profile;
	s_flameCapacity = profile.capacity < MAX_HOGAN_FLAMES ? profile.capacity : MAX_HOGAN_FLAMES;
	s_nextFlame = 0;
}

void hoganFlamesUpdate(float dt)
{
	const float step = dt * s_flameProfile->speedScale;
	const float rise = s_flameProfile->gravityY * step;
	for (int i = 0; i < s_flameCapacity; ++i)
	{
		auto& p = s_flames[i];
		if (p.maxAge <= 0)
			continue;
		if (++p.age >= p.maxAge)
		{
			p.maxAge = 0;
			continue;
		}
		p.vy += rise;
		p.x += p.vx * step;
		p.y += p.vy * step;
	}
}

void hoganFlamesDraw(float ox, float oy)
{
	bool hasFlames = false;
	const auto& profile = *s_flameProfile;
	for (int i = 0; i < s_flameCapacity; ++i)
	{
		const auto& p = s_flames[i];
		if (p.maxAge <= 0)
			continue;
		const float t = static_cast<float>(p.age) / p.maxAge;
		const int animFrame = static_cast<int>(t * p.animSpeed * FE_FLAME_FRAME_COUNT);
		const int frame = animFrame < FE_FLAME_FRAME_COUNT ? animFrame : FE_FLAME_FRAME_COUNT - 1;
		const C2D_Image img = feImage(feFlameRects[frame]);
		const float w = img.subtex->width * p.scale, h = img.subtex->height * p.scale;
		const float reach = (w > h ? w : h) * 0.5f + 1.0f;
		if (!enemyNearView(p.x, p.y, reach))
			continue;
		if (!hasFlames)
		{
			C2D_Flush();
			C2D_SetTintMode(C2D_TintMult);
			hasFlames = true;
		}
		const int segment = t < profile.colorStop ? 0 : 1;
		const float k = segment == 0 ? t / profile.colorStop
		                             : (t - profile.colorStop) / (1.0f - profile.colorStop);
		u8 rgba[4];
		for (int channel = 0; channel < 4; ++channel)
			rgba[channel] = static_cast<u8>(profile.colors[segment][channel] +
			               (profile.colors[segment + 1][channel] - profile.colors[segment][channel]) * k);
		C2D_ImageTint ptint;
		C2D_PlainImageTint(&ptint, C2D_Color32(rgba[0], rgba[1], rgba[2], rgba[3]), 1.0f);
		C2D_DrawImageAt(img, roundf(p.x + ox - w * 0.5f), roundf(p.y + oy - h * 0.5f),
		                0.0f, &ptint, p.scale, p.scale);
	}
	if (hasFlames)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

} // namespace fireEnemy
