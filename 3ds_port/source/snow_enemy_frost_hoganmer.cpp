/* Snow Stage Frost Hoganmer: Fire's Hoganmer logic with an ice breath. */
#include <math.h>
#include <string.h>

#include "audio.h"
#include "snow_enemy_internal.h"

namespace snow { namespace enemies {
namespace {

constexpr WalkerBody BODY = { 11.0f, 34, 0.0f, 0.0f };
constexpr float RANGE = 160.0f;
constexpr int REST_TICKS = 240;   // transitionStateTimer 4 s
constexpr int MAX_PARTICLES = 48;
constexpr float DEG = 0.017453292f;

struct Particle
{
	float x, y, vx, vy, scale;
	int age, maxAge;
};

Particle s_particles[MAX_PARTICLES];
int s_next;
unsigned s_rng = 0x51F15EEDu;

float rand01()
{
	s_rng = s_rng * 1664525u + 1013904223u;
	return (float)(s_rng >> 16) / 65535.0f;
}

void emit(float x, float y, float deg)
{
	const float rad = deg * DEG;
	const float a = rad + (rand01() - 0.5f) * 14.0f * DEG;
	const float u = (rand01() * 2.0f - 1.0f) * 16.0f;
	const float v = (rand01() * 2.0f - 1.0f) * 3.0f;
	const float c = cosf(rad), s = sinf(rad);
	const float speed = 83.0f + rand01() * 15.0f;
	s_particles[s_next] = { x + u * c - v * s, y + u * s + v * c, -cosf(a) * speed, -sinf(a) * speed,
	                        0.7f + rand01() * 1.15f, 0, 24 + (int)(rand01() * 10.0f) };
	s_next = (s_next + 1) % MAX_PARTICLES;
}

void init(Enemy& e, const Player&)
{
	animPlay(e.anim, HOGAN_IDLE);
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
}

void aim(Enemy& e)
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

	const int f = e.anim.frame;
	const int i = (f == 0 || f == 10) ? 0 : (f == 1 || f == 9) ? 1 : (f == 2 || f == 8) ? 2 :
	              (f == 3 || f == 7) ? 3 : 4;
	const bool right = e.dir > 0;
	HoganState& h = e.scratch.hogan;
	h.flameX += ((right ? fxR[i] : fxL[i]) - h.flameX) * 0.5f;
	h.flameY += ((right ? fyR[i] : fyL[i]) - h.flameY) * 0.5f;
	h.emitX += ((right ? exR[i] : exL[i]) - h.emitX) * 0.5f;
	h.emitY += ((right ? eyR[i] : eyL[i]) - h.emitY) * 0.5f;
	h.emitDeg += ((right ? edR[i] : edL[i]) - h.emitDeg) * 0.5f;
	for (int k = 0; k < 2; ++k)
		emit(e.x + h.emitX, e.y + h.emitY, h.emitDeg);
}

void update(Enemy& e, const Player& player, float dt)
{
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, BODY, false, false, 700.0f);
	if (e.timer1 > 0)
		--e.timer1;
	const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.x;
	const float dy = (player.y - 16.0f) - (e.y - 17.0f);
	const bool close = dx * dx + dy * dy < RANGE * RANGE;
	HoganState& h = e.scratch.hogan;

	if (e.state == 0 && e.timer1 == 0 && close)
	{
		e.state = 1;
		animPlay(e.anim, HOGAN_TRANSITION);
	}
	else if (e.state == 1 && e.anim.frame >= 1)
	{
		e.state = 2;
		animPlay(e.anim, HOGAN_FLAME);
		e.timer1 = REST_TICKS;
		h.flameX = e.dir > 0 ? 49.0f : -44.0f;
		h.flameY = 9.0f;
		h.emitX = e.dir > 0 ? 40.0f : -32.0f;
		h.emitY = -24.0f;
		h.emitDeg = e.dir > 0 ? 180.0f : 0.0f;
	}
	else if (e.state == 2 && e.timer1 == 0 && !close)
	{
		e.state = 3;
		animPlay(e.anim, HOGAN_TRANSITION);
	}
	else if (e.state == 3 && e.anim.frame >= 1)
	{
		e.state = 0;
		animPlay(e.anim, HOGAN_IDLE);
		e.timer1 = REST_TICKS;
	}
	if (e.state == 2)
		aim(e);
	advance(e.anim);
}

bool shield(const Enemy& e, EnemyHurtBox& out)
{
	if (e.state == 2)
		return false;
	out = { e.x + (e.dir > 0 ? 21.0f : -17.0f), e.y - 17.0f, 6.0f, 17.0f };
	return true;
}

bool flame(const Enemy& e, EnemyHurtBox& out)
{
	if (e.state != 2)
		return false;
	out = { e.x + e.scratch.hogan.flameX, e.y - 30.0f + e.scratch.hogan.flameY, 12.0f, 12.0f };
	return true;
}

}

void frostParticlesReset()
{
	memset(s_particles, 0, sizeof(s_particles));
	s_next = 0;
}

void frostParticlesUpdate(float dt)
{
	for (Particle& p : s_particles)
	{
		if (p.maxAge <= 0)
			continue;
		if (++p.age >= p.maxAge)
		{
			p.maxAge = 0;
			continue;
		}
		p.vy -= 250.0f * dt;
		p.x += p.vx * dt;
		p.y += p.vy * dt;
	}
}

void frostParticlesDraw(float ox, float oy)
{
	bool batched = false;
	for (const Particle& p : s_particles)
	{
		if (p.maxAge <= 0)
			continue;
		if (!batched)
		{
			C2D_Flush();
			C2D_SetTintMode(C2D_TintMult);
			batched = true;
		}
		const float t = (float)p.age / (float)p.maxAge;
		int frame = (int)(t * FROST_PARTICLE_COUNT);
		if (frame >= FROST_PARTICLE_COUNT)
			frame = FROST_PARTICLE_COUNT - 1;
		u8 r, g, b, a;
		if (t < 0.378f)
		{
			const float k = t / 0.378f;
			r = (u8)(37.0f + k * 8.0f);
			g = (u8)(111.0f + k * 6.0f);
			b = (u8)(165.0f + k * 8.0f);
			a = (u8)(255.0f - k * 30.0f);
		}
		else
		{
			const float k = (t - 0.378f) / 0.622f;
			r = (u8)(45.0f + k * 210.0f);
			g = (u8)(117.0f + k * 138.0f);
			b = (u8)(173.0f + k * 82.0f);
			a = (u8)(225.0f * (1.0f - k));
		}
		C2D_ImageTint tint;
		C2D_PlainImageTint(&tint, C2D_Color32(r, g, b, a), 1.0f);
		const C2D_Image img = image(frostParticles[frame]);
		const float w = img.subtex->width * p.scale;
		const float h = img.subtex->height * p.scale;
		C2D_DrawImageAt(img, roundf(p.x + ox - w * 0.5f), roundf(p.y + oy - h * 0.5f),
		                0.0f, &tint, p.scale, p.scale);
	}
	if (batched)
	{
		C2D_Flush();
		C2D_SetTintMode(C2D_TintSolid);
	}
}

const EnemyDef FROST_HOGANMER_DEF = {
	.hp = 12, .contactDamage = 4, .init = init, .update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y - 17.0f, 11.0f, 17.0f }; },
	.armorBox = shield, .flameBox = flame,
	.debris = [](const Enemy& e) { debris(e, frost_hoganmerDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) { drawClip(e.anim, c.x - 1.0f, c.y - 21.0f, e.dir > 0, c.tint); },
	.drawMargin = 96.0f, .explosionDy = -17.0f,
};

} }
