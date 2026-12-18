#include "desert_stage.h"

#include <math.h>

#include "audio.h"
#include "desert_art.h"
#include "desert_progression.h"
#include "enemy_common.h"
#include "game_view.h"
#include "stage_manager.h"
#include "vfx.h"

namespace desert {
namespace {

constexpr float WATER_FALL_SCALE = 0.5f;
constexpr float SURFACE_Y = (DESERT_WATER_EDGE.top + DESERT_WATER_EDGE.bottom) * 0.5f;
// Bubble collision radius from bubbles.tscn, which pops the sprite on touching the line.
constexpr float BUBBLE_POP_Y = DESERT_WATER_EDGE.bottom + 3.0f;
constexpr float SURFACE_X_OFFSET = 20.0f - PLAYER_GODOT_X_OFFSET;

struct BubbleSpawn { float x, y, speed; };
// X offsets in player_sprite.gd are relative to the Godot player node.
constexpr BubbleSpawn ENTRY_BUBBLES[] = {
	{ 11, -4, 110 }, { 15, 11, 100 }, { 20, 8, 120 }, { 18, 1, 95 },
};
constexpr BubbleSpawn FOLLOWUP_BUBBLES[] = {
	{ 9, -4, 110 }, { 15, 11, 100 }, { 24, 8, 120 }, { 20, 1, 95 }, { 19, -8, 125 }, { 23, 5, 132 },
};

struct Water
{
	SpriteAnim splash, wading;
	float splashX, wadingX, sampledX, previousVy;
	int wadingDelay, wadingBubbleDelay, sampleDelay, entryTicks, breathDelay;
	bool splashing, atSurface, submerged;
};

Water s_water;

bool submerged(const collision::Rect& body, bool wasSubmerged)
{
	return body.right > DESERT_WATER_EDGE.left && body.left < DESERT_WATER_EDGE.right &&
	       (wasSubmerged ? body.bottom > DESERT_WATER_EDGE.top : body.top >= DESERT_WATER_EDGE.bottom);
}

void bubble(float x, float y, float speed)
{
	const float life = fminf((y - BUBBLE_POP_Y) / speed, DESERT_BUBBLE_LIFE);
	if (life > 0.0f)
		vfxSpawnParticle(x, y, 0.0f, -speed, 0.0f, life, 0, 0, VfxParticleStyle::WaterBubble);
}

void burst(const Player& player, const BubbleSpawn* begin, const BubbleSpawn* end)
{
	for (const BubbleSpawn* b = begin; b != end; ++b)
		bubble(player.x - PLAYER_GODOT_X_OFFSET + b->x, player.y + b->y, b->speed);
}

void updateSubmerged(Player& player, const collision::Rect& body)
{
	const bool wasSubmerged = s_water.submerged;
	s_water.submerged = submerged(body, wasSubmerged);
	if (!s_water.submerged)
		return;
	if (!wasSubmerged)
	{
		player.vy = fminf(player.vy, PLAYER_MAX_FALL_SPEED * WATER_FALL_SCALE);
		s_water.entryTicks = 0;
		s_water.breathDelay = DESERT_BREATH_INTERVAL_TICKS;
		burst(player, ENTRY_BUBBLES, ENTRY_BUBBLES + sizeof(ENTRY_BUBBLES) / sizeof(*ENTRY_BUBBLES));
		return;
	}

	if (s_water.entryTicks < DESERT_ENTRY_BUBBLES_SECOND_TICKS)
	{
		++s_water.entryTicks;
		if (s_water.entryTicks == DESERT_ENTRY_BUBBLES_FIRST_TICKS ||
		    s_water.entryTicks == DESERT_ENTRY_BUBBLES_SECOND_TICKS)
			burst(player, FOLLOWUP_BUBBLES, FOLLOWUP_BUBBLES + sizeof(FOLLOWUP_BUBBLES) / sizeof(*FOLLOWUP_BUBBLES));
	}
	if (--s_water.breathDelay == 0)
	{
		const bool toRight = (player.facing > 0) != (player.wallSliding != 0);
		bubble(player.x - PLAYER_GODOT_X_OFFSET + (toRight ? 30.0f : 10.0f), player.y - 27.0f, 75.0f);
		s_water.breathDelay = DESERT_BREATH_INTERVAL_TICKS;
	}
}

void splash(float x)
{
	// WaterLine._create_splash allows a new splash once the first two frames pass.
	if (s_water.splashing && s_water.splash.frame <= 1)
		return;
	s_water.splash = { DESERT_WATER_SPLASH, 0, 0 };
	s_water.splashX = x + SURFACE_X_OFFSET;
	s_water.splashing = true;
	audioPlaySfx(SFX_SPLASH);
}

void resetWading(float x)
{
	s_water.wadingX = x + SURFACE_X_OFFSET;
	s_water.sampledX = x;
	s_water.sampleDelay = DESERT_WADING_SAMPLE_TICKS;
	s_water.wadingDelay = DESERT_WADING_DELAY_TICKS;
	s_water.wadingBubbleDelay = 0;
}

void updateWading(const Player& player)
{
	if (s_water.wadingDelay > 0 && --s_water.wadingDelay > 0)
		return;
	const bool moving = player.x != s_water.sampledX;
	s_water.wadingX = player.x + SURFACE_X_OFFSET;
	animPlay(s_water.wading, moving ? DESERT_WATER_MOVING : DESERT_WATER_STILL);
	animAdvance(s_water.wading, desertAnims, desertAnimSteps, DESERT_WATER_TICKS_PER_STEP);
	if (moving && s_water.wadingBubbleDelay == 0)
		s_water.wadingBubbleDelay = DESERT_WADING_BUBBLE_DELAY_TICKS;
	else if (s_water.wadingBubbleDelay > 0 && --s_water.wadingBubbleDelay == 0 && moving)
	{
		bubble(player.x + (player.facing < 0 ? 6.0f : -10.0f), player.y - 4.0f, 32.0f);
		bubble(player.x, player.y - 4.0f, 19.0f);
	}
	if (--s_water.sampleDelay == 0)
	{
		s_water.sampledX = player.x;
		s_water.sampleDelay = DESERT_WADING_SAMPLE_TICKS;
	}
}

void drawWaterFrame(const SpriteAnim& anim, float x, float y, float ox, float oy, float opacity = 1.0f)
{
	const C2D_Image image = animImage(anim);
	if (!image.subtex)
		return;
	const float w = image.subtex->width, h = image.subtex->height;
	const float left = roundf(x + ox - w * 0.5f), top = roundf(y + oy - h * 0.5f);
	if (left >= VIEW_RIGHT || left + w <= VIEW_X || top >= VIEW_BOTTOM || top + h <= VIEW_Y)
		return;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, opacity);
	C2D_DrawImageAt(image, left, top, 0.0f, &tint);
}

} // namespace

void resetWater(const Player& player)
{
	s_water = {};
	const collision::Rect body = collision::playerRect(player);
	s_water.submerged = submerged(body, false);
	s_water.atSurface = collision::overlap(body, DESERT_WATER_EDGE);
	s_water.wading = { DESERT_WATER_STILL, 0, 0 };
	s_water.entryTicks = DESERT_ENTRY_BUBBLES_SECOND_TICKS;
	s_water.breathDelay = DESERT_BREATH_INTERVAL_TICKS;
	resetWading(player.x);
	captureWaterVelocity(player);
}

void captureWaterVelocity(const Player& player)
{
	s_water.previousVy = player.vy;
}

void adjustWaterFall(Player& player, float dt, bool wasOnGround)
{
	if (!s_water.submerged || stageManagerCurrent() != STAGE_DESERT || player.ladder ||
	    wasOnGround || player.dashing || player.wallJumpWait)
		return;
	if (player.wallSliding)
		player.vy = fminf(player.vy, PLAYER_WALLDRAG_SPEED * WATER_FALL_SCALE);
	else if (player.vy == fminf(s_water.previousVy + PLAYER_GRAVITY * dt, PLAYER_MAX_FALL_SPEED))
	{
		// Replace just the gravity step. A jump or jump release may have set a new velocity.
		player.vy = fminf(s_water.previousVy + PLAYER_GRAVITY * dt * WATER_FALL_SCALE,
		                  PLAYER_MAX_FALL_SPEED * WATER_FALL_SCALE);
	}
}

void updateWater(Player& player)
{
	if (s_water.splashing && animAdvance(s_water.splash, desertAnims, desertAnimSteps, DESERT_WATER_TICKS_PER_STEP))
		s_water.splashing = false;
	const collision::Rect body = collision::playerRect(player);
	const bool atSurface = player.hp > 0 && collision::overlap(body, DESERT_WATER_EDGE);
	if (atSurface != s_water.atSurface && player.hp > 0)
	{
		splash(player.x);
		if (atSurface)
			resetWading(player.x);
	}
	s_water.atSurface = atSurface;
	if (player.hp <= 0)
		return;
	updateSubmerged(player, body);
	if (atSurface)
		updateWading(player);
}

bool waterSuppressesSmoke()
{
	return (s_water.submerged || s_water.atSurface) && stageManagerCurrent() == STAGE_DESERT;
}

void drawWaterBubbles(float ox, float oy)
{
	const DesertAnim clip = desertAnims[DESERT_WATER_BUBBLES];
	const int frameTicks = desertAnimSteps[clip.start].ticks;
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* fx = vfxAt(i);
		if (!fx || fx->anim != VFX_WATER_BUBBLE)
			continue;
		const int age = (int)roundf((fx->lifeTotal - fx->life) * 60.0f);
		const int frame = age * DESERT_WATER_TICKS_PER_STEP / frameTicks % clip.count;
		const float sway = (age / DESERT_BUBBLE_SWAY_TICKS % 2) * 2.0f;
		drawWaterFrame({ DESERT_WATER_BUBBLES, frame, 0 }, fx->x + sway, fx->y, ox, oy);
	}
}

void drawWaterSurface(float ox, float oy)
{
	if (s_water.splashing)
		drawWaterFrame(s_water.splash, s_water.splashX, SURFACE_Y + DESERT_WATER_SPLASH_Y,
		               ox, oy, DESERT_WATER_SPLASH_ALPHA);
	if (s_water.atSurface && s_water.wadingDelay == 0)
		drawWaterFrame(s_water.wading, s_water.wadingX, SURFACE_Y + DESERT_WATER_WADING_Y,
		               ox, oy, DESERT_WATER_WADING_ALPHA);
}

} // namespace desert
