#include "copter_bomb.h"

#include <math.h>

#include "audio.h"
#include "enemy_catalog.h"
#include "game_state.h"
#include "gameplay_anims.h"
#include "props.h"
#include "stage.h"

namespace copterBomb {
namespace {

// copter_shot.gd and copter_shot.tscn.
constexpr float FALL_SPEED = 200.0f;
constexpr float FALL_RESPONSE = 0.8f;
constexpr float PLAYER_RANGE = 400.0f;
constexpr float EXPLOSION_Y = 18.0f;
constexpr int FUSE_TICKS = 120;
constexpr int LIFE_TICKS = 300;
constexpr int DAMAGE = 3;
constexpr int EXPLOSION_FRAME = 3;
constexpr int EMPTY_FRAME = 4;
constexpr WalkerBody BODY = { RADIUS, 14, 0.0f, 0.0f };

bool landOnSurface(Shot& shot, float dt)
{
	const float feet = shot.y + RADIUS;
	const float next = feet + shot.vy * dt;
	const int floor = enemyWalkerFloor(shot.x, BODY, (int)ceilf(feet), (int)floorf(next));
	const bool landed = floor != STAGE_NO_ROW;
	shot.y = (landed ? (float)floor : next) - RADIUS;
	return landed;
}

bool isSolid(float x, float y)
{
	return worldBoxSolid(x - RADIUS, y - RADIUS, x + RADIUS, y + RADIUS);
}

bool landAgainstSolid(Shot& shot, float dt)
{
	if (shot.vy <= 0.0f)
		return false;
	const float next = shot.y + shot.vy * dt;
	if (!isSolid(shot.x, next))
	{
		shot.y = next;
		return false;
	}
	// Recover a bomb dropped partly inside an arena slope before settling.
	float clear = shot.y;
	const float limit = shot.y - 2.0f * RADIUS;
	while (clear > limit && isSolid(shot.x, clear))
		clear -= 1.0f;
	if (clear > limit)
	{
		float solid = next;
		for (int i = 0; i < 5; ++i)
		{
			const float middle = (clear + solid) * 0.5f;
			if (isSolid(shot.x, middle))
				solid = middle;
			else
				clear = middle;
		}
		shot.y = clear;
	}
	return true;
}

GameplayAnimId trainBombAppearance(const Shot& shot)
{
	const bool countdown = !isFalling(shot);
	if (!gameState.lightsEnabled)
		return countdown ? TRAIN_COPTER_BOMB_COUNTDOWN_UNLIT : TRAIN_COPTER_BOMB_IDLE_UNLIT;
	if (!countdown)
		return TRAIN_COPTER_BOMB_IDLE_INITIAL;
	if (shot.motionTicks < TRAIN_BOMB_FLASH_TICKS[0])
		return TRAIN_COPTER_BOMB_COUNTDOWN_INITIAL;

	int toggles = 0;
	for (int tick : TRAIN_BOMB_FLASH_TICKS)
	{
		if (shot.motionTicks < tick)
			break;
		++toggles;
	}
	constexpr int last = TRAIN_BOMB_FLASH_TICKS[sizeof(TRAIN_BOMB_FLASH_TICKS) / sizeof(int) - 1];
	if (shot.motionTicks >= last)
		toggles += (shot.motionTicks - last) / TRAIN_BOMB_FAST_FLASH_TICKS;
	return toggles % 2 ? TRAIN_COPTER_BOMB_COUNTDOWN_FLASH : TRAIN_COPTER_BOMB_COUNTDOWN_DIM;
}

}

void drop(EnemyShotKind kind, float x, float y, float playerX, float playerY)
{
	const float dx = x - playerX, dy = y - playerY;
	if (dx * dx + dy * dy > PLAYER_RANGE * PLAYER_RANGE)
		return;
	Shot shot = {};
	shot.kind = kind;
	shot.x = x;
	shot.y = y;
	shot.life = LIFE_TICKS;
	shot.anim.id = COPTER_BOMB_IDLE;
	enemyShotSpawn(shot);
}

bool isFalling(const Shot& shot)
{
	return shot.anim.id == COPTER_BOMB_IDLE;
}

void detonate(Shot& shot, const Rules& rules)
{
	if (shot.hit)
		return;
	if (isFalling(shot))
		shot.motionTicks = 0;
	shot.hit = true;
	shot.vy = 0.0f;
	shot.anim = { COPTER_BOMB_COUNTDOWN, EXPLOSION_FRAME, 0 };
	audioPlaySfx(SFX_SMALL_BOMB);
	rules.explosion(shot.x, shot.y + EXPLOSION_Y);
}

void update(Shot& shot, float dt, const Rules& rules)
{
	if (!shot.hit)
	{
		const bool falling = isFalling(shot);
		if (falling)
			shot.vy += (FALL_SPEED - shot.vy) * FALL_RESPONSE;
		const bool landed = rules.ground == Ground::TopSurface ? landOnSurface(shot, dt) : landAgainstSolid(shot, dt);
		if (landed)
			shot.vy = 0.0f;
		if (falling && (landed || ++shot.motionTicks >= FUSE_TICKS))
		{
			animPlay(shot.anim, COPTER_BOMB_COUNTDOWN);
			shot.motionTicks = 0;
		}
		else if (!falling)
			++shot.motionTicks;
	}
	animAdvance(shot.anim, gameplayAnims, gameplaySteps);
	if (shot.anim.id != COPTER_BOMB_COUNTDOWN)
		return;
	if (shot.anim.frame == EXPLOSION_FRAME)
		detonate(shot, rules);
	if (shot.anim.frame >= EMPTY_FRAME)
		shot.active = false;
}

void touch(Shot& shot, Player* player, float damageSourceX, const Rules& rules)
{
	const float radius = shot.hit ? 2.0f * RADIUS : RADIUS;
	if (!enemyOverlapsPlayer({ shot.x, shot.y, radius, radius }, *player))
		return;
	if (rules.explodeOnTouch)
		detonate(shot, rules);
	playerDamage(player, DAMAGE, damageSourceX);
}

void draw(const Shot& shot, const C2D_Image* images, float ox, float oy)
{
	SpriteAnim appearance = shot.anim;
	if (shot.kind == SHOT_TRAIN_COPTER_BOMB)
		appearance.id = trainBombAppearance(shot);
	introEnemy::drawIntroAnimation(images, appearance, shot.x + ox, shot.y + oy, false, nullptr);
}

}
