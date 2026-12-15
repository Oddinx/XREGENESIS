#include "swamp_gimmicks.h"

#include <math.h>

#include "audio.h"
#include "camera.h"
#include "props.h"
#include "stage.h"
#include "swamp_gimmicks_data.h"

namespace swamp { namespace gimmicks {
namespace {

constexpr int DRIP_COUNT = sizeof(drips) / sizeof(drips[0]);
constexpr int WATER_COUNT = sizeof(waterLines) / sizeof(waterLines[0]);
constexpr int DROP_CAPACITY = DRIP_COUNT * 3;
constexpr int DRIP_RELEASE_FRAME = 8;
constexpr int SPLASH_DAMAGE_FRAMES = 2;
constexpr float DROP_SPAWN_Y = 15.0f;
constexpr float DROP_SPEED = 150.0f, DROP_ACCEL = 120.0f, DROP_EASE = 0.1f;
constexpr float DROP_RADIUS = 4.0f, DROP_DAMAGE_Y = 1.0f, DROP_SPLASH_LIFT = 6.0f;
constexpr int ACID_DAMAGE = 3; // damage.gd's minimum on Normal.
constexpr float WATER_FALL_FACTOR = 0.5f, MUD_SLOWDOWN = 0.5f;
constexpr int WADING_DELAY = 18, BUBBLE_DELAY = 6, SAMPLE_DELAY = 18;

struct Drip { SpriteAnim anim; float rate, fraction; };
struct Drop { bool active; float x, y, vy, speed; SpriteAnim anim; };
struct Water
{
	SpriteAnim splash, wading;
	float splashX, wadingX, lastX;
	int wadingDelay, bubbleDelay, sampleDelay;
	bool inside, splashing;
};

Drip s_drips[DRIP_COUNT];
Drop s_drops[DROP_CAPACITY];
Water s_water[WATER_COUNT];
bool s_inMud, s_underwater;
float s_previousVy;

void releaseDrop(Point source)
{
	if (source.x < cameraLeft() - 128.0f || source.x > cameraRight() + 128.0f)
		return;
	for (Drop& drop : s_drops)
		if (!drop.active)
		{
			drop = { true, source.x, source.y + DROP_SPAWN_Y, 0.0f, DROP_SPEED, { DROP, 0, 0 } };
			return;
		}
}

void damageFromAcid(Player& player, float sourceX)
{
	playerDamage(&player, ACID_DAMAGE, sourceX);
}

bool dropTouchesPlayer(const Drop& drop, float nextY, const Player& player)
{
	const auto body = collision::playerRect(player);
	const auto swept = collision::Rect{ drop.x - DROP_RADIUS, drop.y + DROP_DAMAGE_Y - DROP_RADIUS,
	                                    drop.x + DROP_RADIUS, nextY + DROP_DAMAGE_Y + DROP_RADIUS };
	return collision::overlap(swept, body);
}

void stepDrop(Drop& drop, Player& player, float dt)
{
	if (drop.anim.id == ACID_SPLASH)
	{
		if (animAdvance(drop.anim, clips, steps) || steps[clips[ACID_SPLASH].start + drop.anim.frame].rect < 0)
			drop.active = false;
		else if (drop.anim.frame < SPLASH_DAMAGE_FRAMES && dropTouchesPlayer(drop, drop.y, player))
			damageFromAcid(player, drop.x);
		return;
	}

	drop.vy += (drop.speed - drop.vy) * DROP_EASE;
	drop.speed += DROP_ACCEL * dt;
	const float nextY = drop.y + drop.vy * dt;
	const float tip = DROP_RADIUS + DROP_DAMAGE_Y;
	const int first = (int)floorf(drop.x - DROP_RADIUS);
	const int last = (int)ceilf(drop.x + DROP_RADIUS);
	int surface = STAGE_NO_ROW;
	for (int x = first; x < last; ++x)
	{
		const int row = worldColumnFloor(x, (int)floorf(drop.y + tip));
		if (row < surface)
			surface = row;
	}
	const bool floorHit = surface <= nextY + tip;
	const float endY = floorHit ? fmaxf(drop.y, (float)surface - tip) : nextY;
	const bool playerHit = dropTouchesPlayer(drop, endY, player) && player.hp > 0;
	if (playerHit)
		damageFromAcid(player, drop.x);

	if (floorHit || playerHit)
	{
		drop.y = endY - DROP_SPLASH_LIFT;
		animPlay(drop.anim, ACID_SPLASH);
	}
	else
	{
		drop.y = nextY;
		animAdvance(drop.anim, clips, steps);
		const Stage* stage = stageGet();
		if (drop.y > (stage->originY + stage->height) * STAGE_TILE_SIZE + 32.0f)
			drop.active = false;
	}
}

void stepAcid(Player& player, float dt)
{
	const auto body = collision::playerRect(player);
	for (int i = 0; i < DRIP_COUNT; ++i)
	{
		Drip& emitter = s_drips[i];
		const auto placement = drips[i];
		const int frame = emitter.anim.frame;
		emitter.fraction += emitter.rate;
		const int ticks = (int)emitter.fraction;
		emitter.fraction -= ticks;
		animAdvance(emitter.anim, clips, steps, ticks);
		if (frame != DRIP_RELEASE_FRAME && emitter.anim.frame == DRIP_RELEASE_FRAME)
			releaseDrop(placement);
		if (collision::overlap(body, translated(DRIP_HURT, placement.x, placement.y)))
			damageFromAcid(player, placement.x);
	}
	for (Drop& drop : s_drops)
		if (drop.active)
			stepDrop(drop, player, dt);
}

void splash(Water& water, const Player& player)
{
	if (water.splashing && water.splash.frame <= 1)
		return;
	water.splash = { WATER_SPLASH, 0, 0 };
	water.splashX = player.x + 1.0f; // water_line.gd uses global player origin +20, port +19.
	water.splashing = true;
	audioPlaySfx(SFX_SPLASH);
}

void bubble(float x, float y, float surface, float speed)
{
	const float life = fminf((y - surface) / speed, 5.0f);
	if (life > 0.0f)
		vfxSpawn(VFX_SWAMP_BUBBLE, x, y, 0.0f, -speed, 0, life);
}

void stepWaterLine(int i, Player& player, const collision::Rect& body)
{
	Water& water = s_water[i];
	const auto& placement = waterLines[i];
	if (water.splashing && animAdvance(water.splash, clips, steps))
		water.splashing = false;
	const bool inside = player.hp > 0 && collision::overlap(body, placement.edge);
	if (inside != water.inside)
	{
		water.inside = inside;
		if (player.hp > 0)
			splash(water, player);
		if (inside)
		{
			water.wadingDelay = WADING_DELAY;
			water.bubbleDelay = 0;
			water.sampleDelay = SAMPLE_DELAY;
			water.lastX = player.x;
		}
		else if (collision::overlap(body, placement.above))
			s_underwater = false;
		else if (collision::overlap(body, placement.below))
		{
			s_underwater = true;
			player.vy = fminf(player.vy, PLAYER_MAX_FALL_SPEED * WATER_FALL_FACTOR);
			bubble(player.x, player.y - 4.0f, placement.y, 32.0f);
		}
	}
	if (!inside)
		return;
	if (water.wadingDelay > 0 && --water.wadingDelay > 0)
		return;

	const bool moving = player.x != water.lastX;
	water.wadingX = player.x + 1.0f;
	animPlay(water.wading, moving ? WADING_MOVING : WADING_STILL);
	animAdvance(water.wading, clips, steps);
	if (moving && water.bubbleDelay == 0)
		water.bubbleDelay = BUBBLE_DELAY;
	else if (water.bubbleDelay > 0 && --water.bubbleDelay == 0 && moving)
	{
		bubble(player.x + (player.facing < 0 ? 6.0f : -10.0f), player.y - 4.0f, placement.y, 32.0f);
		bubble(player.x, player.y - 4.0f, placement.y, 19.0f);
	}
	if (--water.sampleDelay == 0)
	{
		water.sampleDelay = SAMPLE_DELAY;
		water.lastX = player.x;
	}
}

} // namespace

void resetEffects()
{
	for (int i = 0; i < DRIP_COUNT; ++i)
	{
		unsigned seed = (unsigned)drips[i].x * 2654435761u;
		// Stable per-emitter sampling of the Normal difficulty range (0.75 to 1.25).
		s_drips[i] = { { DRIP, 0, 0 }, 0.75f + (float)(seed >> 16) / 131070.0f, 0.0f };
	}
	for (Drop& drop : s_drops)
		drop = {};
	for (Water& water : s_water)
	{
		water = {};
		water.wading = { WADING_STILL, 0, 0 };
	}
	s_inMud = s_underwater = false;
}

void beginPlayerStep(const Player& player)
{
	s_previousVy = player.vy;
	s_inMud = false;
	const auto body = collision::playerRect(player);
	for (const auto& line : waterLines)
		if (line.swamp && collision::overlap(line.edge, body))
			s_inMud = true;
}

float horizontalScale(const Player& player)
{
	return active() && s_inMud && !player.hurtTimer ? MUD_SLOWDOWN : 1.0f;
}

void adjustFall(Player& player, float dt, bool wasOnGround)
{
	if (!active() || !s_underwater || player.ladder || wasOnGround || player.dashing || player.wallJumpWait)
		return;
	if (player.wallSliding)
		player.vy = fminf(player.vy, PLAYER_WALLDRAG_SPEED * WATER_FALL_FACTOR);
	else if (player.vy == fminf(s_previousVy + PLAYER_GRAVITY * dt, PLAYER_MAX_FALL_SPEED))
		player.vy = fminf(s_previousVy + PLAYER_GRAVITY * dt * WATER_FALL_FACTOR,
		                  PLAYER_MAX_FALL_SPEED * WATER_FALL_FACTOR);
}

void stepEffects(Player& player, float dt)
{
	stepAcid(player, dt);
	const auto body = collision::playerRect(player);
	for (int i = 0; i < WATER_COUNT; ++i)
		stepWaterLine(i, player, body);
}

void drawAcid(float ox, float oy)
{
	for (int i = 0; i < DRIP_COUNT; ++i)
		drawAnim(s_drips[i].anim, drips[i].x + DRIP_SPRITE.x, drips[i].y + DRIP_SPRITE.y, ox, oy);
	for (const Drop& drop : s_drops)
		if (drop.active)
			drawAnim(drop.anim, drop.x, drop.y, ox, oy);
}

void drawWater(float ox, float oy)
{
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* fx = vfxAt(i);
		if (!fx || fx->anim != VFX_SWAMP_BUBBLE)
			continue;
		const int age = (int)((fx->lifeTotal - fx->life) * 60.0f);
		const int frame = age / steps[clips[BUBBLES].start].ticks % clips[BUBBLES].count;
		drawAnim({ BUBBLES, frame, 0 }, fx->x + (age / 12 % 2) * 2.0f, fx->y, ox, oy);
	}

	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, C2D_Color32(74, 53, 35, 202), 1.0f);
	for (int i = 0; i < WATER_COUNT; ++i)
	{
		const auto& line = waterLines[i];
		const Water& water = s_water[i];
		if (!line.visible)
			continue;
		const C2D_ImageTint* modulation = line.swamp ? &tint : nullptr;
		if (water.splashing)
			drawAnim(water.splash, water.splashX + WATER_SPLASH_SPRITE.x,
			         line.y + WATER_SPLASH_SPRITE.y, ox, oy, modulation);
		if (water.inside && water.wadingDelay == 0)
			drawAnim(water.wading, water.wadingX + WADING_SPRITE.x,
			         line.y + WADING_SPRITE.y, ox, oy, modulation);
	}
}

} } // namespace swamp::gimmicks
