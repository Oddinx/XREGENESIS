/* The pool of the effects of the shots and of the movement of X.
 *
 * The pool is a fixed table, so nothing is allocated while the game runs.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "vfx.h"
#include "fx_anims.h"
#include "game_state.h"
#include "gameplay_anims.h"
#include "zero_fx.h"

struct Explosion
{
	bool active;
	float x, y;
	int frame;
	int ticks;
	bool flip;
	bool lit;
	float depth;
};

/* The pool of the effects. */
static Vfx s_vfx[MAX_VFX];
static Debris s_debris[MAX_DEBRIS];
static Explosion s_explosions[MAX_EXPLOSIONS];
static int s_nextDebris;
static int s_nextExplosion;
static uint32_t s_debrisRandom = 0xC4832BA1u;
static constexpr float DEBRIS_RISE_SPEED = -238.0f;

/* The names that were looked up already, so that the table of the animations
 * is not searched again and again. */
#define ANIM_CACHE_SIZE 16
static const char* s_cacheName[ANIM_CACHE_SIZE];
static int s_cacheIndex[ANIM_CACHE_SIZE];
static int s_cacheCount;

void vfxReset(void)
{
	memset(s_vfx, 0, sizeof(s_vfx));
	memset(s_debris, 0, sizeof(s_debris));
	memset(s_explosions, 0, sizeof(s_explosions));
	s_nextDebris = 0;
	s_nextExplosion = 0;
	s_cacheCount = 0;
}

static void spawnExplosion(float x, float y, bool flip, bool lit, float depth)
{
	s_explosions[s_nextExplosion] = { true, x, y, 0, 0, flip, lit, depth };
	s_nextExplosion = (s_nextExplosion + 1) % MAX_EXPLOSIONS;
}

void vfxSpawnExplosion(float x, float y, bool flip)
{
	spawnExplosion(x, y, flip, false, 0.0f);
}

void vfxSpawnLitEnemyExplosion(float x, float spawnY, bool flip, float depth, bool lit)
{
	const float y = spawnY - 30.0f;
	spawnExplosion(x, y, flip, lit, depth);
	const u32 hot = C2D_Color32(255, 240, 205, 200);
	const u32 cool = C2D_Color32(232, 88, 50, 0);
	const float side = flip ? -1.0f : 1.0f;
	// Approximate EnemyExplosion's three GPU sparks in the fixed particle pool.
	vfxSpawnParticle(x - 6.0f * side, y + 3.0f, -82.0f * side, -126.0f, 500.0f, 0.55f, hot, cool);
	vfxSpawnParticle(x + 2.0f * side, y - 6.0f, 27.0f * side, -198.0f, 500.0f, 0.65f, hot, cool);
	vfxSpawnParticle(x + 8.0f * side, y + 1.0f, 133.0f * side, -156.0f, 500.0f, 0.60f, hot, cool);
}

void vfxUpdateExplosions()
{
	const GameplayAnim& clip = gameplayAnims[ENEMY_EXPLOSION];
	for (Explosion& e : s_explosions)
	{
		if (!e.active)
			continue;
		e.ticks++;
		while (e.ticks >= gameplaySteps[clip.start + e.frame].ticks)
		{
			e.ticks -= gameplaySteps[clip.start + e.frame].ticks;
			if (e.frame + 1 < clip.count)
				e.frame++;
			else
			{
				e.active = false;
				break;
			}
		}
	}
}

static float explosionLightLevel(const Explosion& explosion)
{
	if (!explosion.active || !explosion.lit || explosion.frame >= 8)
		return 0.0f;
	// EnemyExplosion halves SelfLight and BackLight at frames 6 and 7.
	return explosion.frame < 6 ? 1.0f : explosion.frame == 6 ? 0.5f : 0.25f;
}

float vfxRoundLightAt(float dx, float dy, float radius, const u8* profile, int size)
{
	const float scale = size * 0.5f / radius;
	const float u = size * 0.5f + dx * scale, v = size * 0.5f + dy * scale;
	if (u < 0.0f || v < 0.0f || u >= size || v >= size)
		return 0.0f;
	return profile[int(v) * size + int(u)] / 255.0f;
}

float vfxExplosionLightAt(float x, float y, float radius, const u8* profile, int size)
{
	float level = 0.0f;
	for (const Explosion& e : s_explosions)
	{
		const float energy = explosionLightLevel(e);
		if (energy > 0.0f)
			level += energy * vfxRoundLightAt(x - e.x, y - e.y, radius, profile, size);
	}
	return level;
}

static void drawExplosionFrame(const Explosion& e, const GameplayAnim& clip, const C2D_Image* images,
                               float x, float y, const C2D_ImageTint* tint)
{
	const GameplayStep& step = gameplaySteps[clip.start + e.frame];
	if (step.rect < 0)
		return;
	const C2D_Image image = images[step.rect];
	const float side = e.flip ? -1.0f : 1.0f;
	C2D_DrawImageAt(image, x + (step.centerX2 * side - image.subtex->width) * 0.5f,
	                y + (step.centerY2 - image.subtex->height) * 0.5f, e.depth, tint, side);
}

void vfxDrawExplosions(const C2D_Image* images, float offsetX, float offsetY, C2D_Image radialLight, bool writeDepth)
{
	const GameplayAnim& clip = gameplayAnims[ENEMY_EXPLOSION];
	bool depthChanged = false;
	bool hasLight = false;
	for (const Explosion& e : s_explosions)
	{
		if (!e.active)
			continue;
		if (!writeDepth && !depthChanged)
		{
			// The transparent cel margins and halo must leave later particles visible.
			C2D_Flush();
			C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_COLOR);
			depthChanged = true;
		}
		drawExplosionFrame(e, clip, images, roundf(e.x + offsetX), roundf(e.y + offsetY), nullptr);
		hasLight |= explosionLightLevel(e) > 0.0f;
	}
	if (hasLight)
	{
		C2D_Flush();
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_ZERO, GPU_ONE);
		constexpr float RADIUS = 64.0f;
		for (const Explosion& e : s_explosions)
		{
			const float energy = explosionLightLevel(e);
			if (energy == 0.0f)
				continue;
			const float x = roundf(e.x + offsetX);
			const float y = roundf(e.y + offsetY);
			C2D_ImageTint tint;
			C2D_PlainImageTint(&tint, C2D_Color32(248, 232, 184, (u8)(36.0f * energy)), 1.0f);
			C2D_DrawImageAt(radialLight, x - RADIUS, y - RADIUS, e.depth, &tint,
			                2.0f * RADIUS / radialLight.subtex->width, 2.0f * RADIUS / radialLight.subtex->height);
			C2D_AlphaImageTint(&tint, energy);
			drawExplosionFrame(e, clip, images, x, y, &tint);
		}
		C2D_Flush();
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA,
		               GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	}
	else if (depthChanged)
	{
		C2D_Flush();
	}
	if (depthChanged)
		C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
}

static int findDebrisSlot()
{
	int oldest = s_nextDebris;
	int slot = s_nextDebris;
	do
	{
		if (s_debris[slot].life <= 0.0f)
			return slot;
		if (s_debris[slot].life < s_debris[oldest].life)
			oldest = slot;
		slot = (slot + 1) % MAX_DEBRIS;
	} while (slot != s_nextDebris);
	return oldest;
}

void vfxSpawnDebris(int rect, float x, float y, int direction, DebrisSheet sheet)
{
	/* BrokenPart rises at constant speed to a random peak, then falls. */
	s_debrisRandom = s_debrisRandom * 1664525u + 1013904223u;
	float height = 50.0f + (float)((s_debrisRandom >> 16) % 61);
	s_debrisRandom = s_debrisRandom * 1664525u + 1013904223u;
	float speed = 50.0f + (float)((s_debrisRandom >> 16) % 51);
	const int slot = findDebrisSlot();
	s_debris[slot] = {
		x, y - 15.0f, speed * direction, DEBRIS_RISE_SPEED,
		DEBRIS_LIFETIME, y - height, rect, true, sheet
	};
	s_nextDebris = (slot + 1) % MAX_DEBRIS;
}

const Debris* vfxDebrisAt(int index)
{
	if (index < 0 || index >= MAX_DEBRIS || s_debris[index].life <= 0.0f)
		return nullptr;
	return &s_debris[index];
}

int vfxFindAnim(const char* name)
{
	int i;

	/* the name was looked up before */
	for (i = 0; i < s_cacheCount; ++i)
	{
		if (strcmp(s_cacheName[i], name) == 0)
			return s_cacheIndex[i];
	}

	/* the table of the animations */
	for (i = 0; i < FX_ANIM_COUNT; ++i)
	{
		if (strcmp(fx_anims[i].name, name) != 0)
			continue;

		if (s_cacheCount < ANIM_CACHE_SIZE)
		{
			s_cacheName[s_cacheCount] = name;
			s_cacheIndex[s_cacheCount] = i;
			s_cacheCount++;
		}
		return i;
	}

	return -1;
}

int vfxAdvance(int anim, int* frame, float* timer, float dt)
{
	if (zeroFx::owns(anim))
	{
		zeroFx::advance(anim, *frame, *timer, dt);
		return *frame;
	}
	const FxAnim* a;
	float duration;

	if (anim < 0 || anim >= FX_ANIM_COUNT)
		return 0;

	a = &fx_anims[anim];
	if (*frame < 0)
		*frame = 0;
	if (*frame >= a->frameCount)
		*frame = a->frameCount - 1;

	*timer += dt;
	for (;;)
	{
		duration = (float)fx_frames[a->frameStart + *frame].durationMs / 1000.0f;
		if (duration <= 0.0f)
			duration = 0.001f;
		if (*timer < duration)
			break;
		*timer -= duration;

		if (*frame + 1 >= a->frameCount)
		{
			if (!a->loop)
			{
				/* the last frame of an animation that does not loop is
				 * held until the effect is over */
				*timer = 0.0f;
				break;
			}
			*frame = 0;
		}
		else
		{
			(*frame)++;
		}
	}

	return *frame;
}

float vfxAnimLength(int anim)
{
	const FxAnim* a;
	float total = 0.0f;
	int i;

	if (anim < 0 || anim >= FX_ANIM_COUNT)
		return 0.0f;

	a = &fx_anims[anim];
	for (i = 0; i < a->frameCount; ++i)
		total += (float)fx_frames[a->frameStart + i].durationMs / 1000.0f;
	return total;
}

static Vfx* freeVfx()
{
	for (Vfx& v : s_vfx)
		if (!v.active)
			return &v;
	return nullptr;
}

void vfxSpawn(int anim, float x, float y, float vx, float vy, int flip,
              float life, bool fade, float gravity)
{
	if (anim < 0 && anim != VFX_SWAMP_BUBBLE && !zeroFx::owns(anim))
		return;
	Vfx* v = freeVfx();
	if (!v)
	{
		/* the pool is full, the oldest effect makes room */
		v = &s_vfx[0];
		for (int i = 1; i < MAX_VFX; ++i)
		{
			if (s_vfx[i].life < v->life)
				v = &s_vfx[i];
		}
	}

	*v = { 1, anim, x, y, vx, vy, life, 0.0f, 0, flip, fade ? life : 0.0f, gravity, 0, 0, {} };
}

void vfxSpawnParticle(float x, float y, float vx, float vy, float gravity, float life,
                      u32 initialColor, u32 finalColor, VfxParticleStyle style, VfxParticleAnimation animation)
{
	if (vfxIsDust(static_cast<int>(style)) && !gameStateOptions().environmentParticles)
		return;
	// Ambient particles yield their pool space to gameplay effects.
	if (Vfx* v = freeVfx())
		*v = { 1, static_cast<int>(style), x, y, vx, vy, life, 0.0f, 0, 0, life, gravity,
		       initialColor, finalColor, animation };
}

static u32 streamBits(u32 seed, int index, int cycle)
{
	u32 bits = seed + (u32)index * 0x9E3779B9u + (u32)cycle * 0x85EBCA77u;
	bits ^= bits >> 16;
	bits *= 0x7FEB352Du;
	return bits ^ (bits >> 15);
}

bool vfxSampleStream(const VfxStream& stream, float lifetime, int count, int index, u32 seed,
                     VfxStreamParticle& particle, float randomness)
{
	const float interval = lifetime / count;
	const float elapsed = stream.time - index * interval;
	if (elapsed < 0.0f)
		return false;
	int cycle = (int)(elapsed / lifetime);
	float age = elapsed - cycle * lifetime;
	if (randomness > 0.0f)
	{
		const float maxDelay = randomness * interval / 65536.0f;
		const u32 timingSeed = seed ^ 0xD1B54A35u;
		float delay = (streamBits(timingSeed, index, cycle) >> 16) * maxDelay;
		// Until the delayed birth, the previous particle may still be alive.
		if (age < delay && cycle > 0)
		{
			age += lifetime;
			delay = (streamBits(timingSeed, index, --cycle) >> 16) * maxDelay;
		}
		age -= delay;
		if (age < 0.0f || age >= lifetime)
			return false;
	}
	if (stream.time - age > stream.lastEmission)
		return false;

	// Keep the offsets stable until this particle is emitted again.
	const u32 bits = streamBits(seed, index, cycle);
	constexpr float TO_SIGNED_UNIT = 1.0f / 32768.0f;
	particle = { age, (bits >> 16) * TO_SIGNED_UNIT - 1.0f, (bits & 0xFFFFu) * TO_SIGNED_UNIT - 1.0f };
	return true;
}

void vfxUpdate(float dt)
{
	int i;

	for (i = 0; i < MAX_VFX; ++i)
	{
		Vfx* v = &s_vfx[i];
		if (!v->active)
			continue;

		v->x += v->vx * dt;
		v->y += v->vy * dt;
		v->life -= dt;
		v->vy += v->gravity * dt;
		if (v->anim >= 0 || zeroFx::owns(v->anim))
			vfxAdvance(v->anim, &v->frame, &v->frameTimer, dt);

		if (v->life <= 0.0f)
			v->active = 0;
	}

	for (Debris& chunk : s_debris)
	{
		if (chunk.life <= 0.0f)
			continue;
		chunk.vy += 800.0f * dt;
		if (chunk.rising)
		{
			if (chunk.y > chunk.peakY)
				chunk.vy = DEBRIS_RISE_SPEED;
			else
			{
				chunk.vy *= 0.4f;
				chunk.rising = false;
			}
		}
		chunk.x += chunk.vx * dt;
		chunk.y += chunk.vy * dt;
		chunk.life -= dt;
	}
}

int vfxCount(void)
{
	int i;
	int count = 0;

	for (i = 0; i < MAX_VFX; ++i)
	{
		if (s_vfx[i].active)
			count++;
	}
	return count;
}

const Vfx* vfxAt(int index)
{
	if (index < 0 || index >= MAX_VFX)
		return NULL;
	if (!s_vfx[index].active)
		return NULL;
	return &s_vfx[index];
}
