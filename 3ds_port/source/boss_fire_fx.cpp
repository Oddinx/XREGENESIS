/* Fire boss projectiles and hazards: shots, fire blasts, fire babies and the rising lava. */
#include <math.h>

#include "audio.h"
#include "boss_fire.h"
#include "boss_fire_internal.h"
#include "camera.h"
#include "props.h"
#include "vfx.h"

namespace fireBoss {

Shot s_shots[MAX_SHOTS];
Blast s_blasts[MAX_BLASTS];
Baby s_babies[MAX_BABIES];
Flash s_flashes[MAX_FLASHES];
Spark s_sparks[MAX_SPARKS];
Trail s_trails[MAX_TRAILS];
Lava s_lava;

namespace {

constexpr int SHOT_LIFE = 180;
constexpr int BABY_LIFE = ticks(FB_BABY_LIFE);
constexpr int BLAST_LIFE = ticks(FB_BLAST_LIFE);
constexpr int LAVA_TICKS = ticks(FB_LAVA_ANIM_LENGTH);
constexpr int BLAST_SFX_TICKS = ticks(FB_BLAST_SFX_TIME);
constexpr int BLAST_SPARK_TICKS = ticks(FB_BLAST_SPARK_TIME);
constexpr float BABY_HALF_W = 10.0f;
constexpr float AMBIENT_LAVA_X = -528.0f;
constexpr float AMBIENT_LAVA_Y = 2530.0f;
int s_ambientSparkT;

void blank(Playback& pb) { pb = { 0, 0, true }; }

void tickAnim(Playback& pb, int id) { advance(pb, id); }

void updateShot(Shot& s, float dt)
{
	if (s.life <= 0)
		return;
	--s.life;
	if (s.state == 0)
	{
		tickAnim(s.pb, FB_SHOT_START);
		if (s.pb.frame >= 1)
		{
			s.state = 1;
			blank(s.pb);
		}
		s.x += s.vx * dt;
		s.y += s.vy * dt;
		return;
	}
	if (s.state == 2)
	{
		tickAnim(s.pb, FB_SHOT_HIT);
		if (s.pb.frame >= 2)
			s.life = 0;
		return;
	}
	tickAnim(s.pb, FB_SHOT);
	s.x += s.vx * dt;
	s.y += s.vy * dt;
}

void updateBaby(Baby& b, float dt)
{
	if (--b.life <= 0 || b.hp <= 0)
	{
		if (b.hp <= 0 && b.active)
		{
			vfxSpawnExplosion(b.x, b.y - 14.0f);
			for (int i = 0; i < 4; ++i)
				vfxSpawnDebris(FB_PART_RECTS[i], b.x, b.y - 10.0f, (i & 1) ? 1 : -1, DEBRIS_FIRE_BOSS);
			audioPlaySfx(SFX_ENEMY_EXPLOSION);
		}
		b.active = false;
		return;
	}
	if (!b.walking)
	{
		advance(b.pb, FB_BABY_SPAWN);
		if (b.pb.frame >= 5)
		{
			b.walking = true;
			blank(b.pb);
		}
	}
	else
		advance(b.pb, FB_BABY_WALK);
	if (b.vy < FB_BABY_MAX_FALL)
		b.vy += FB_BABY_GRAVITY * dt;
	b.vx += (b.dir * FB_BABY_SPEED - b.vx) * 0.8f;
	const float nx = b.x + b.vx * dt;
	if (worldBoxSolid(nx - BABY_HALF_W, b.y - 28.0f, nx + BABY_HALF_W, b.y - 3.0f))
		b.dir = -b.dir;
	else
		b.x = nx;
	const int row = worldColumnFloor((int)b.x, (int)b.y - 6);
	const float next = b.y + b.vy * dt;
	if (row != 0x7FFFFFF && (float)row <= next + 0.01f)
	{
		b.y = (float)row;
		b.vy = 0.0f;
	}
	else
		b.y = next;
}

float curveY(float t)
{
	const int n = 7;
	if (t <= FB_LAVA_TIMES[0])
		return FB_LAVA_Y[0];
	for (int i = 0; i < n - 1; ++i)
		if (t < FB_LAVA_TIMES[i + 1])
		{
			const float u = (t - FB_LAVA_TIMES[i]) / (FB_LAVA_TIMES[i + 1] - FB_LAVA_TIMES[i]);
			const float p0 = FB_LAVA_Y[i > 0 ? i - 1 : 0];
			const float p1 = FB_LAVA_Y[i];
			const float p2 = FB_LAVA_Y[i + 1];
			const float p3 = FB_LAVA_Y[i + 2 < n ? i + 2 : n - 1];
			const float u2 = u * u, u3 = u2 * u;
			return 0.5f * ((2.0f * p1) + (-p0 + p2) * u +
			               (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * u2 +
			               (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * u3);
		}
	return FB_LAVA_Y[n - 1];
}

void lavaMouth(float& px, float& py)
{
	static const float offs[6][2] = { { -11, -25 }, { -7, -22 }, { 0, -21 }, { 12, -21 },
	                                  { 18, -22 }, { 22, -25 } };
	const int f = s_b.pb.frame;
	const int i = f > 5 ? 10 - f : f;
	const float d = s_b.flip ? -1.0f : 1.0f;
	const bool known = s_b.anim == FB_HOVER_LAVA && i >= 0 && i < 6;
	px = (known ? offs[i][0] : -11.0f) * d;
	py = (known ? offs[i][1] : -25.0f);
}

void spawnTrail(float x, float y, float vx, float vy, float ax, float angle, int life, float spin)
{
	for (Trail& t : s_trails)
	{
		if (t.life > 0)
			continue;
		t = { life, life, x, y, vx, vy, ax, angle, spin };
		return;
	}
}

float randomUnit()
{
	return (float)randomRange(-100, 100) * 0.01f;
}

void spawnSpark(float x, float y, float vx, float vy, int life)
{
	for (Spark& s : s_sparks)
	{
		if (s.life > 0)
			continue;
		s.life = life;
		s.kind = randomRange(0, 3) == 0 ? 2 : randomRange(0, 1);
		s.x = x;
		s.y = y;
		s.vx = vx;
		s.vy = vy;
		return;
	}
}

void emitTrails()
{
	if (s_b.phase != Phase::Fight)
		return;
	if (s_b.action == Action::Dashing && s_b.dashDir != 0)
	{
		const float side = (float)s_b.dashDir;
		const float angle = -side * 1.5707963f;
		for (int n = 0; n < 2 + (s_b.phaseTicks & 1); ++n)
		{
			float rx = randomUnit(), ry = randomUnit();
			const float len2 = rx * rx + ry * ry;
			if (len2 > 1.0f)
			{
				const float inv = 1.0f / sqrtf(len2);
				rx *= inv;
				ry *= inv;
			}
			spawnTrail(s_b.x + side * 6.0f + rx * 35.0f, s_b.y - 19.0f + ry * 26.0f,
			           0.0f, 0.0f, -side * 50.0f, angle, 8, (float)randomRange(11, 20));
		}
	}
	else if (s_b.action == Action::FireBlast && s_b.anim == FB_SUMMON_BLAST && s_b.phaseTicks % 6 == 0)
		spawnTrail(s_b.x + randomUnit() * 26.0f, s_b.y - 4.0f, 0.0f, 0.0f, 0.0f, 0.0f, 60,
		           5.5f + (float)randomRange(0, 26) * 0.01f);
}

} // namespace

float lavaMouthX()
{
	float x, y;
	lavaMouth(x, y);
	return s_b.x + x;
}

float lavaMouthY()
{
	float x, y;
	lavaMouth(x, y);
	return s_b.y + y - 6.0f;
}

namespace {

void emitSparks()
{
	if (!s_b.rematch && s_b.phase >= Phase::Warning && s_b.phase <= Phase::Dying)
	{
		if (--s_ambientSparkT <= 0)
		{
			s_ambientSparkT = randomRange(18, 70);
			const float sx = AMBIENT_LAVA_X + (float)randomRange(-160, 160);
			spawnSpark(sx, AMBIENT_LAVA_Y, (float)randomRange(-55, 55), -(float)randomRange(90, 150), 55);
		}
	}
	if (s_b.phase != Phase::Fight || s_b.action != Action::RisingLava || s_b.partT <= 0)
		return;
	float mx, my;
	lavaMouth(mx, my);
	const int count = 1 + (s_b.partT % 6 == 0 ? 1 : 0);
	for (int n = 0; n < count; ++n)
	{
		const float angle = (float)randomRange(-98, 98) * 0.0174533f;
		const float speed = (float)randomRange(10, 30);
		spawnSpark(s_b.x + mx, s_b.y + my + 12.0f, sinf(angle) * speed, cosf(angle) * speed, 90);
	}
}

void updateLava()
{
	if (!s_lava.active)
		return;
	if (s_lava.falling)
	{
		s_lava.drop += FB_LAVA_SPEED / 60.0f;
		if (++s_lava.fallTicks > ticks(2.0f))
		{
			s_lava.active = false;
			audioSetLoop(SFX_FIRE_LOOP, false);
		}
		return;
	}
	++s_lava.ticks;
	const float t = s_lava.ticks / 60.0f;
	const bool inLoop = t >= FB_LAVA_SFX_START && t < FB_LAVA_SFX_STOP;
	if (inLoop != s_lava.loopOn)
	{
		s_lava.loopOn = inLoop;
		audioSetLoop(SFX_FIRE_LOOP, inLoop);
	}
	for (float shake : FB_LAVA_SHAKES)
		if (s_lava.ticks == (int)(shake * 60.0f))
			cameraShake(4.0f);
	if (s_lava.ticks >= LAVA_TICKS)
	{
		s_lava.active = false;
		audioSetLoop(SFX_FIRE_LOOP, false);
	}
}

} // namespace

void fxReset()
{
	for (Shot& s : s_shots) s = {};
	for (Blast& b : s_blasts) b = {};
	for (Baby& b : s_babies) b = {};
	for (Flash& f : s_flashes) f = {};
	for (Spark& s : s_sparks) s = {};
	for (Trail& t : s_trails) t = {};
	s_lava = {};
	s_ambientSparkT = 20;
}

void fxUpdate(float dt)
{
	emitSparks();
	emitTrails();
	for (Trail& t : s_trails)
		if (t.life > 0)
		{
			--t.life;
			t.vx += t.ax * dt;
			t.vy -= (t.ax == 0.0f ? 60.0f : 0.0f) * dt;
			t.x += t.vx * dt;
			t.y += t.vy * dt;
		}
	for (Spark& s : s_sparks)
		if (s.life > 0)
		{
			--s.life;
			s.vy += 200.0f * dt;
			s.x += s.vx * dt;
			s.y += s.vy * dt;
		}
	for (Shot& s : s_shots)
		updateShot(s, dt);
	for (Blast& b : s_blasts)
	{
		if (b.life <= 0)
			continue;
		--b.life;
		if (b.sfxT > 0 && --b.sfxT == 0)
		{
			audioPlaySfx(SFX_ENEMY_SHOT_FIRED3);
			cameraShake(3.0f);
		}
		if (b.sparkT > 0 && --b.sparkT == 0)
		{
			b.sparkT = BLAST_SPARK_TICKS;
			static const float offs[4] = { -175.0f, -75.0f, 75.0f, 175.0f };
			const int pick = randomRange(0, 4);
			if (pick < 4)
				spawnSpark(b.x + offs[pick], b.y, (float)randomRange(-65, 65), -140.0f, 45);
		}
		advance(b.pb, FB_BLAST);
		b.x += b.dir * FB_BLAST_SPEED * dt;
	}
	for (Baby& b : s_babies)
		if (b.active)
			updateBaby(b, dt);
	for (Flash& f : s_flashes)
		if (f.active)
		{
			advance(f.pb, FB_SHOT_FLASH);
			if (f.pb.frame >= 3)
				f.active = false;
		}
	updateLava();
}

void fxBossDied()
{
	for (Shot& s : s_shots) s = {};
	for (Blast& b : s_blasts) b = {};
	for (Baby& b : s_babies)
		if (b.active)
			b.hp = 0;
	if (s_lava.active)
		s_lava.falling = true;
	s_lava.loopOn = false;
	audioSetLoop(SFX_FIRE_LOOP, false);
}

void spawnShot(int type, int dir, float x, float y)
{
	if (type < 0 || type >= FB_SHOT_TYPE_COUNT)
		return;
	for (Shot& s : s_shots)
	{
		if (s.life > 0)
			continue;
		s = {};
		s.life = SHOT_LIFE;
		s.type = type;
		s.x = x;
		s.y = y;
		s.vx = FB_SHOT_TYPES[type][0] * dir * FB_SHOT_SPEED;
		s.vy = FB_SHOT_TYPES[type][1] * FB_SHOT_SPEED;
		blank(s.pb);
		spawnFlash(x, y);
		audioPlaySfx(randomRange(0, 1) ? SFX_FIRE1 : SFX_FIRE2);
		return;
	}
}

void spawnFlash(float x, float y)
{
	for (Flash& f : s_flashes)
	{
		if (f.active)
			continue;
		f.active = true;
		f.x = x + (float)randomRange(-5, 5);
		f.y = y + (float)randomRange(-5, 5);
		blank(f.pb);
		return;
	}
}

void spawnBlast(int dir, float y)
{
	for (Blast& b : s_blasts)
	{
		if (b.life > 0)
			continue;
		b.life = BLAST_LIFE;
		b.dir = dir;
		b.sfxT = BLAST_SFX_TICKS;
		b.sparkT = BLAST_SPARK_TICKS;
		b.x = arenaMiddleX() - dir * FB_BLAST_START_OFFSET;
		b.y = y;
		blank(b.pb);
		return;
	}
}

void spawnBaby(float offset)
{
	for (Baby& b : s_babies)
	{
		if (b.active)
			continue;
		const bool wallOnLeft = worldBoxSolid(s_b.x - 28.0f, s_b.y - 22.0f, s_b.x - 11.0f, s_b.y - 20.0f);
		b = {};
		b.active = true;
		b.hp = (int)FB_BABY_HP;
		b.life = BABY_LIFE;
		b.x = s_b.x + (wallOnLeft ? offset : -offset);
		b.y = s_b.y;
		b.dir = randomRange(0, 1) * 2 - 1;
		blank(b.pb);
		audioPlaySfx(SFX_ENEMY_SOUND3);
		return;
	}
}

void startLava()
{
	s_lava = {};
	s_lava.active = true;
}

float lavaOffsetY()
{
	return s_lava.falling ? curveY(s_lava.ticks / 60.0f) + s_lava.drop : curveY(s_lava.ticks / 60.0f);
}

WorldRect lavaHitRect()
{
	const float cx = arenaMiddleX() - 3.0f + FB_LAVA_HIT_X;
	const float cy = arenaSpawnY() + lavaOffsetY() + FB_LAVA_HIT_Y;
	return { cx - FB_LAVA_W * 0.5f, cy - FB_LAVA_H * 0.5f, cx + FB_LAVA_W * 0.5f,
	         cy + FB_LAVA_H * 0.5f };
}

} // namespace fireBoss
