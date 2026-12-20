#include <algorithm>
#include <cmath>

#include "enemy_system.h"
#include "game_state.h"
#include "props.h"
#include "stage.h"
#include "water.h"
#include "water_bubble_frames.h"
#include "water_enemy_internal.h"
#include "water_gimmicks.h"

namespace water::enemies {
namespace {

constexpr float SPEED = 55.0f, VERTICAL_SPEED = 5.0f;
constexpr float BODY_OFFSET_X = -5.0f, BODY_RADIUS = 15.0f;
constexpr int TURN_TICKS = 24;
constexpr int HURT_HP = 4;
constexpr int RECOVERY_STEP = 4, RECOVERY_LIMIT = 32; // Body diameter rounded up to a search step.
constexpr int RECOVERY_DIRECTIONS[][2] = { {0, -1}, {0, 1}, {-1, 0}, {1, 0} };
// BubbleParticles emits two particles with a 0.5 s lifetime at speed scale 1.1.
constexpr float BUBBLE_SPEED_SCALE = 1.1f;
constexpr float BUBBLE_LIFE = 0.5f / BUBBLE_SPEED_SCALE;
constexpr int BUBBLE_TICKS = static_cast<int>(BUBBLE_LIFE * 60.0f / 2.0f + 0.5f);
constexpr float BUBBLE_GRAVITY = -20.0f * BUBBLE_SPEED_SCALE * BUBBLE_SPEED_SCALE;
constexpr float BUBBLE_ALPHA = 166.0f / 255.0f;
constexpr float BUBBLE_MIN_SCALE = 0.1f, BUBBLE_MAX_SCALE = 1.0f;
constexpr float BUBBLE_MIN_CYCLES = 0.3f, BUBBLE_MAX_CYCLES = 1.1f;
constexpr float BUBBLE_RING_RADIUS = 10.0f, BUBBLE_RING_HALF_HEIGHT = 10.0f;
constexpr float FULL_TURN = 6.28318531f;
constexpr int BUBBLE_FRAME_COUNT = sizeof(waterBubbleFrames) / sizeof(*waterBubbleFrames);

u32 s_bubbleRandom = 0x9D4C36E7u;

float bubbleRandom()
{
	s_bubbleRandom ^= s_bubbleRandom << 13;
	s_bubbleRandom ^= s_bubbleRandom >> 17;
	s_bubbleRandom ^= s_bubbleRandom << 5;
	return (s_bubbleRandom >> 16) * (1.0f / 65536.0f);
}

void emitBubble(const Enemy& e)
{
	const float tailX = e.x - 17.0f * e.dir, tailY = e.y - 3.0f;
	if (!enemyNearView(tailX, tailY, 20.0f))
		return;

	// Project the ring around Godot's (1, 1, 1) axis onto the XY plane.
	const float angle = bubbleRandom() * FULL_TURN;
	const float axial = (2.0f * bubbleRandom() - 1.0f) * BUBBLE_RING_HALF_HEIGHT * 0.57735027f;
	const float diagonal = axial + std::cos(angle) * BUBBLE_RING_RADIUS * 0.40824829f;
	const float across = std::sin(angle) * BUBBLE_RING_RADIUS * 0.70710678f;
	const float scale = BUBBLE_MIN_SCALE + bubbleRandom() * (BUBBLE_MAX_SCALE - BUBBLE_MIN_SCALE);
	const float cycles = BUBBLE_MIN_CYCLES + bubbleRandom() * (BUBBLE_MAX_CYCLES - BUBBLE_MIN_CYCLES);
	// A small horizontal drift approximates the scene's GPU turbulence.
	const float drift = (2.0f * bubbleRandom() - 1.0f) * 4.0f;
	vfxSpawnParticle(tailX + diagonal + across, tailY + diagonal - across, drift, 0.0f,
	                 BUBBLE_GRAVITY, BUBBLE_LIFE, 0, 0, VfxParticleStyle::PropFishBubble, {scale, cycles});
}

// RayCast2D origins and endpoints in prop_fish.tscn, by facing.
struct Ray { int x0, y0, x1, y1; };
constexpr Ray LEFT[] = { {-18, 2, -43, 2}, {-18, -12, -43, -12}, {-17, -14, -24, -22}, {-16, 5, -24, 12} };
constexpr Ray RIGHT[] = { {19, 2, 44, 2}, {19, -12, 44, -12}, {19, -15, 26, -22}, {17, 4, 24, 12} };
constexpr Ray UP[] = { {14, -15, 14, -36}, {-13, -15, -13, -36} };
constexpr Ray DOWN[] = { {14, 4, 14, 30}, {-13, 4, -13, 30} };

template <size_t N>
bool seesTerrain(const Enemy& e, const Ray (&rays)[N])
{
	for (const Ray& ray : rays)
	{
		const int x = (int)std::floor(e.x), y = (int)std::floor(e.y);
		const int dx = ray.x1 - ray.x0, dy = ray.y1 - ray.y0;
		if (!worldBoxSolid(x + std::min(ray.x0, ray.x1), y + std::min(ray.y0, ray.y1),
		                   x + std::max(ray.x0, ray.x1) + 1, y + std::max(ray.y0, ray.y1) + 1))
			continue;
		if (dx == 0 || dy == 0)
			return true;
		const int length = std::max(std::abs(dx), std::abs(dy));
		for (int i = 0; i <= length; ++i)
			if (worldSolidPixel(x + ray.x0 + dx * i / length, y + ray.y0 + dy * i / length))
				return true;
	}
	return false;
}

bool bodyBlocked(float x, float y, bool terrainOnly = false)
{
	// Test the scene's circular body against the occupied pixel columns.
	const float cx = x + BODY_OFFSET_X;
	const float left = cx - BODY_RADIUS, right = cx + BODY_RADIUS;
	const float top = y - BODY_RADIUS, bottom = y + BODY_RADIUS;
	const bool blocked = terrainOnly ? stageBoxSolid(left, top, right, bottom) :
	                                   worldBoxSolid(left, top, right, bottom);
	if (!blocked)
		return false;
	const int last = (int)std::ceil(right);
	for (int col = (int)std::floor(left); col < last; ++col)
	{
		const float dx = std::max(0.0f, std::max(col - cx, cx - (col + 1)));
		const float extent = std::sqrt(BODY_RADIUS * BODY_RADIUS - dx * dx);
		const int firstRow = (int)std::floor(y - extent), lastRow = (int)std::ceil(y + extent);
		if (terrainOnly ? stageColumnSolid(col, firstRow, lastRow) : worldColumnSolid(col, firstRow, lastRow))
			return true;
	}
	return false;
}

bool pushBySinkingHull(Enemy& e)
{
	const float cx = e.x + BODY_OFFSET_X;
	const float push = gimmicks::sinkingHullPush(cx, e.y, BODY_RADIUS);
	if (push <= 0.0f)
		return false;

	float nextY = e.y + push;
	if (bodyBlocked(e.x, nextY, true))
	{
		// The moving hull can push into the spike area above the solid floor.
		float clearY = e.y;
		for (int i = 0; i < 4; ++i)
		{
			const float middle = (clearY + nextY) * 0.5f;
			if (bodyBlocked(e.x, middle, true))
				nextY = middle;
			else
				clearY = middle;
		}
		nextY = clearY;
	}
	e.y = nextY;
	if (!gimmicks::circleTouchesStaticSpikes(cx, e.y, BODY_RADIUS))
		return false;
	enemyKill(e);
	return true;
}

bool canRecoverTo(const Enemy& e, float x, float y)
{
	return !water::surfaceRayHits(x, e.y - BODY_RADIUS, y - BODY_RADIUS) && !bodyBlocked(x, y);
}

void recoverBody(Enemy& e)
{
	// A platform entering the collision neighborhood can already overlap the fish.
	if (!bodyBlocked(e.x, e.y))
		return;
	for (int distance = RECOVERY_STEP; distance <= RECOVERY_LIMIT; distance += RECOVERY_STEP)
		for (const auto& dir : RECOVERY_DIRECTIONS)
		{
			int step = distance;
			if (!canRecoverTo(e, e.x + dir[0] * step, e.y + dir[1] * step))
				continue;
			while (step > distance - RECOVERY_STEP + 1 &&
			       canRecoverTo(e, e.x + dir[0] * (step - 1), e.y + dir[1] * (step - 1)))
				--step;
			e.x += dir[0] * step;
			e.y += dir[1] * step;
			e.vx = e.vy = 0.0f;
			if (dir[0])
				e.dir = dir[0];
			else
				e.state = dir[1];
			return;
		}
}

bool seesSurface(const Enemy& e)
{
	for (const Ray& ray : UP)
		if (water::surfaceRayHits(e.x + ray.x0, e.y + ray.y0, e.y + ray.y1))
			return true;
	return false;
}

void turnAway(Enemy& e)
{
	e.vx = 0.0f;
	if (e.timer1 == 0)
	{
		e.timer1 = TURN_TICKS;
		e.dir = -e.dir;
	}
}

void swim(Enemy& e, float dt)
{
	const float x = e.x + e.vx * dt, y = e.y + e.vy * dt;
	if (e.vx != 0.0f && bodyBlocked(x, e.y))
		turnAway(e);
	else
		e.x = x;
	if (!bodyBlocked(e.x, y))
		e.y = y;
	else
	{
		if (e.vy * e.state > 0.0f)
			e.state = -e.state;
		e.vy = 0.0f;
		recoverBody(e);
	}
}

void update(Enemy& e, const Player&, float dt)
{
	if (pushBySinkingHull(e))
		return;
	if (e.timer1 > 0)
		--e.timer1;
	const bool slowed = e.anim2.frame == 3 || e.anim2.frame == 4;
	const float speed = slowed ? SPEED / 3.0f : SPEED;
	const float blend = dt * 4.0f;
	e.vx += ((e.flag ? 0.0f : speed * e.dir) - e.vx) * blend;
	e.vy = e.flag ? VERTICAL_SPEED : e.vy + (VERTICAL_SPEED * e.state - e.vy) * blend;

	if (e.dir < 0 ? seesTerrain(e, LEFT) : seesTerrain(e, RIGHT))
		turnAway(e);
	if (e.state < 0 ? seesSurface(e) || seesTerrain(e, UP) : seesTerrain(e, DOWN))
		e.state = -e.state;

	swim(e, dt);
	if (!e.flag)
	{
		advance(e.anim2);
		if (++e.timer2 == BUBBLE_TICKS)
		{
			e.timer2 = 0;
			emitBubble(e);
		}
	}
	if (!e.flag || ++e.timer3 % 5 == 0)
		advance(e.anim);
}

bool onHit(Enemy& e)
{
	if (!e.flag && e.hp <= HURT_HP && e.hp > 0)
	{
		e.flag = true;
		vfxSpawnExplosion(e.x + 8.0f, e.y + 15.0f, true);
		vfxSpawnDebris(BROKEN_FIN, e.x + 8.0f * e.dir, e.y + 7.0f, -e.dir, DEBRIS_WATER_ENEMIES);
	}
	return false;
}

}

void drawPropFishBubbles(float ox, float oy)
{
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, BUBBLE_ALPHA);
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* bubble = vfxAt(i);
		if (!bubble || bubble->anim != VFX_PROP_FISH_BUBBLE || !enemyNearView(bubble->x, bubble->y, 8.0f))
			continue;
		const float progress = 1.0f - bubble->life / bubble->lifeTotal;
		const auto& animation = bubble->particleAnimation;
		const int frame = std::min((int)(progress * animation.cycles * BUBBLE_FRAME_COUNT), BUBBLE_FRAME_COUNT - 1);
		const C2D_Image image = gimmicks::debrisImage(waterBubbleFrames[frame]);
		C2D_DrawImageAtRotated(image, std::round(bubble->x + ox), std::round(bubble->y + oy),
		                       0.0f, 0.0f, &tint, animation.scale, animation.scale);
	}
}

const EnemyDef PROP_FISH_DEF = {
	.hp = 8, .contactDamage = 4,
	.init = [](Enemy& e, const Player&) {
		e.state = 1;
		e.timer2 = BUBBLE_TICKS - 1;
		animPlay(e.anim, PROP_FISH_BODY);
		animPlay(e.anim2, PROP_FISH_FIN);
	},
	.update = update,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, 17.0f, 9.0f }; },
	.onHit = onHit,
	.debris = [](const Enemy& e) { spawnDebris(e, prop_fishDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		SpriteAnim body = e.anim, fin = e.anim2;
		if (gameState.lightsEnabled)
		{
			body.id = PROP_FISH_BODY_LIT;
			fin.id = PROP_FISH_FIN_LIT;
		}
		drawClip(body, c.x, c.y, e.dir > 0, c.tint);
		if (!e.flag)
			drawClip(fin, c.x + 8.0f * e.dir, c.y + 12.0f, e.dir > 0, c.tint);
	},
	.drawMargin = 32.0f,
};

}
