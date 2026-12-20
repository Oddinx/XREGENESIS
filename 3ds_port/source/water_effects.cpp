#include "water_stage.h"

#include <cmath>

#include "audio.h"
#include "enemy_common.h"
#include "vfx.h"
#include "water_internal.h"
#include "water_contacts.h"

namespace waterstage {
namespace {

constexpr float SURFACE_X_OFFSET = 20.0f - PLAYER_GODOT_X_OFFSET; // water_line.gd
constexpr float BUBBLE_RADIUS = 3.0f; // bubbles.tscn
constexpr WaterAnimDef BUBBLE_CLIP = waterAnims[WATER_FX_BUBBLE];
static_assert(BUBBLE_CLIP.count == 2, "bubbles.tscn uses a two-frame loop");
constexpr int BUBBLE_CYCLE_TICKS = waterAnimSteps[BUBBLE_CLIP.start].ticks +
                                   waterAnimSteps[BUBBLE_CLIP.start + 1].ticks;

struct Splash
{
	SpriteAnim anim;
	float x;
	bool active;
};

struct Wading
{
	SpriteAnim anim;
	float x, sampledX;
	int delay, sampleTicks, bubbleTicks;
};

struct BubbleSpawn { float x, y, speed; };
// Offsets and speeds from player_sprite.gd.
constexpr BubbleSpawn ENTRY[] = { { 11, -4, 110 }, { 15, 11, 100 }, { 20, 8, 120 }, { 18, 1, 95 } };
constexpr BubbleSpawn FOLLOWUP[] = {
	{ 9, -4, 110 }, { 15, 11, 100 }, { 24, 8, 120 }, { 20, 1, 95 }, { 19, -8, 125 }, { 23, 5, 132 },
};

Splash s_splashes[WATER_ZONE_COUNT];
Wading s_wading;
int s_entryTicks, s_breathTicks;

int lineIndex(const water::Zone* zone)
{
	return zone - waterZones;
}

void spawnBubble(float x, float y, float surface, float speed)
{
	const float life = std::fmin((y - surface - BUBBLE_RADIUS) / speed, WATER_FX_BUBBLE_LIFE);
	if (life > 0.0f)
		vfxSpawnParticle(x, y, 0, -speed, 0, life, 0, 0, VfxParticleStyle::WaterBubble);
}

template <size_t N>
void burst(const Player& player, float surface, const BubbleSpawn (&bubbles)[N])
{
	for (const BubbleSpawn& bubble : bubbles)
		spawnBubble(player.x - PLAYER_GODOT_X_OFFSET + bubble.x, player.y + bubble.y, surface, bubble.speed);
}

void updateBubbles(const Player& player, float surface, bool entered)
{
	if (entered)
	{
		s_entryTicks = 0;
		s_breathTicks = WATER_FX_BREATH_TICKS;
		burst(player, surface, ENTRY);
		return;
	}
	if (s_entryTicks < WATER_FX_ENTRY_SECOND_TICKS)
	{
		++s_entryTicks;
		if (s_entryTicks == WATER_FX_ENTRY_FIRST_TICKS || s_entryTicks == WATER_FX_ENTRY_SECOND_TICKS)
			burst(player, surface, FOLLOWUP);
	}
	if (--s_breathTicks == 0)
	{
		const bool toRight = (player.facing > 0) != (player.wallSliding != 0);
		spawnBubble(player.x - PLAYER_GODOT_X_OFFSET + (toRight ? 30.0f : 10.0f),
		            player.y - 27.0f, surface, 75.0f);
		s_breathTicks = WATER_FX_BREATH_TICKS;
	}
}

bool startSplash(const water::Zone* zone, float x)
{
	if (!zone)
		return false;
	Splash& splash = s_splashes[lineIndex(zone)];
	if (splash.active && splash.anim.frame <= 1)
		return false;
	splash = { { WATER_FX_SPLASH, 0, 0 }, x + SURFACE_X_OFFSET, true };
	return true;
}

void resetWading(float x)
{
	s_wading = { { WATER_FX_STILL, 0, 0 }, x + SURFACE_X_OFFSET, x,
	             WATER_FX_WADING_DELAY_TICKS, WATER_FX_WADING_SAMPLE_TICKS, 0 };
}

void updateWading(const Player& player, float surface)
{
	if (s_wading.delay > 0 && --s_wading.delay > 0)
		return;

	s_wading.x = player.x + SURFACE_X_OFFSET;
	const bool moving = player.x != s_wading.sampledX;
	animPlay(s_wading.anim, moving ? WATER_FX_MOVING : WATER_FX_STILL);
	animAdvance(s_wading.anim, waterAnims, waterAnimSteps);
	if (moving && s_wading.bubbleTicks == 0)
		s_wading.bubbleTicks = WATER_FX_WADING_BUBBLES_TICKS;
	else if (s_wading.bubbleTicks > 0 && --s_wading.bubbleTicks == 0 && moving)
	{
		spawnBubble(player.x + (player.facing < 0 ? 6.0f : -10.0f), player.y - 4.0f, surface, 32.0f);
		spawnBubble(player.x, player.y - 4.0f, surface, 19.0f);
	}
	if (--s_wading.sampleTicks == 0)
	{
		s_wading.sampledX = player.x;
		s_wading.sampleTicks = WATER_FX_WADING_SAMPLE_TICKS;
	}
}

void drawFrame(const SpriteAnim& anim, float x, float y, float opacity = 1.0f)
{
	const C2D_Image image = animImage(anim);
	if (!image.subtex)
		return;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, opacity);
	C2D_DrawImageAt(image, std::round(x - image.subtex->width * 0.5f),
	                std::round(y - image.subtex->height * 0.5f), 0.0f, &tint);
}

}

void resetWaterEffects(const Player& player)
{
	for (Splash& splash : s_splashes)
		splash = {};
	resetWading(player.x);
	s_entryTicks = WATER_FX_ENTRY_SECOND_TICKS;
	s_breathTicks = WATER_FX_BREATH_TICKS;
}

void updateWaterEffects(const Player& player, const water::Contact& previous, const water::Contact& current)
{
	for (Splash& splash : s_splashes)
		if (splash.active && animAdvance(splash.anim, waterAnims, waterAnimSteps))
			splash.active = false;
	if (player.hp <= 0)
		return;
	if (current.surface != previous.surface)
	{
		const bool left = startSplash(previous.surface, player.x);
		const bool entered = startSplash(current.surface, player.x);
		if (left || entered)
			audioPlaySfx(SFX_SPLASH);
		if (current.surface)
			resetWading(player.x);
	}
	if (current.submerged)
		updateBubbles(player, waterEffectSurfaceY[lineIndex(current.submerged)], !previous.submerged);
	if (current.surface)
		updateWading(player, waterEffectSurfaceY[lineIndex(current.surface)]);
}

void drawWaterBubbles(float ox, float oy)
{
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* fx = vfxAt(i);
		if (!fx || fx->anim != VFX_WATER_BUBBLE || !enemyNearView(fx->x, fx->y, 10.0f))
			continue;
		const int age = std::round((fx->lifeTotal - fx->life) * 60.0f);
		SpriteAnim bubble = { WATER_FX_BUBBLE, 0, 0 };
		animAdvance(bubble, waterAnims, waterAnimSteps, age % BUBBLE_CYCLE_TICKS);
		const float sway = (age / WATER_FX_BUBBLE_SWAY_TICKS % 2) * 2.0f;
		drawFrame(bubble, fx->x + sway + ox, fx->y + oy);
	}
}

void drawWaterSurface(float ox, float oy)
{
	for (int i = 0; i < WATER_ZONE_COUNT; ++i)
	{
		const Splash& splash = s_splashes[i];
		if (splash.active)
			drawFrame(splash.anim, splash.x + ox, waterEffectSurfaceY[i] + WATER_FX_SPLASH_Y + oy, WATER_FX_SPLASH_ALPHA);
	}
	if (const water::Zone* surface = water::contact().surface)
		if (s_wading.delay == 0)
			drawFrame(s_wading.anim, s_wading.x + ox, waterEffectSurfaceY[lineIndex(surface)] + WATER_FX_WADING_Y + oy,
			          WATER_FX_WADING_ALPHA);
}

}
