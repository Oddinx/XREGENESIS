#include <math.h>

#include "audio.h"
#include "camera.h"
#include "game_state.h"
#include "stage_manager.h"
#include "props.h"
#include "snow_enemy_internal.h"
#include "weapons.h"

namespace snow { namespace enemies {
namespace {

constexpr WalkerBody BODY = { 19.5f, 33, 0.0f, 0.0f };
constexpr WalkerBody BLOCK_BODY = { 7.0f, 32, 16.0f, 0.0f };
constexpr float SIGHT = 350.0f;
constexpr float RAY_LOW = 7.0f;
constexpr float RAY_HIGH = 45.0f;
constexpr int ROAR_TICKS = 121;  // roarTimer 2.02 s
constexpr int DYING_TICKS = 78;  // dyingTimer 1.3 s
constexpr int BLOCK_HP = 12;
constexpr float BLOCK_SPEED = 180.0f;
constexpr float BLOCK_SPAWN_X = 58.0f;
constexpr float BLOCK_SPAWN_Y = -40.0f;

bool rayHitsPlayer(const Enemy& e, const Player& player, float height)
{
	const float dx = (player.x - PLAYER_GODOT_X_OFFSET - e.x) * e.dir;
	const float y = e.y - height;
	return dx > -PLAYER_HITBOX_WIDTH * 0.5f && dx < SIGHT &&
	       y >= player.y - PLAYER_HITBOX_HEIGHT && y <= player.y;
}

// SignalBus.wolf_ice_push
void pushBlocks()
{
	for (Enemy& other : enemyPool)
		if (other.active && other.type == ENEMY_WOLF_ICE_BLOCK)
			other.flag = true;
}

void init(Enemy& e, const Player&)
{
	animPlay(e.anim, WOLF_IDLE);
	enemySnapWalker(e.x, e.y, e.grounded, e.dir, BODY);
}

void startRoar(Enemy& e, const Player& player)
{
	animPlay(e.anim, WOLF_ROAR);
	e.state = 1;
	e.timer1 = ROAR_TICKS;
	e.flag = false;
	enemySystemSpawn({ ENEMY_WOLF_ICE_BLOCK, e.x + BLOCK_SPAWN_X * e.dir, e.y + BLOCK_SPAWN_Y,
	                   e.dir, false, false }, player);
}

void update(Enemy& e, const Player& player, float dt)
{
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, BODY, false);
	if (e.state == 0)
	{
		if (e.anim.id == WOLF_IDLE &&
		    (rayHitsPlayer(e, player, RAY_LOW) || rayHitsPlayer(e, player, RAY_HIGH)))
			startRoar(e, player);
	}
	else if (e.anim.id == WOLF_ROAR)
	{
		if (--e.timer1 <= 0)
			animPlay(e.anim, WOLF_THROW);
	}
	else if (e.anim.id == WOLF_THROW)
	{
		if (e.anim.frame == 6 && !e.flag)
		{
			e.flag = true;
			pushBlocks();
		}
		else if (e.anim.frame == 9)
		{
			animPlay(e.anim, WOLF_IDLE);
			e.state = 0;
		}
	}
	advance(e.anim);
}

bool onHit(Enemy& e)
{
	if (e.hp > 0)
		return false;
	animPlay(e.anim, weaponsApplyingSaberHit() ? WOLF_DYING_SABER : WOLF_DYING);
	e.deathTimer = DYING_TICKS;
	e.state = 2;
	enemySpawnDeathBursts(e.x, e.y);
	return true;
}

void updateDying(Enemy& e, float dt)
{
	enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, 0.0f, dt, BODY, false);
	advance(e.anim);
	if ((DYING_TICKS - e.deathTimer) % ENEMY_DEATH_BURST_TICKS == 0)
		enemySpawnDeathBursts(e.x, e.y);
}

void initBlock(Enemy& e, const Player&)
{
	animPlay(e.anim, ICE_BLOCK);
	e.hp = BLOCK_HP;
}

void destroyBlock(Enemy& e)
{
	audioPlaySfx(SFX_ICE_BREAK);
	enemyKill(e);
}

void updateBlock(Enemy& e, const Player&, float dt)
{
	float speed = 0.0f;
	if (e.anim.id == ICE_BLOCK)
	{
		if (e.anim.frame == 5)
		{
			if (e.grounded)
			{
				e.vy = 0.0f;
				animPlay(e.anim, ICE_BLOCK_SHINE);
				cameraShake(1.5f);
			}
			else
				e.vy += (BLOCK_SPEED - e.vy) * 0.15f;
		}
		else
			e.vy = 0.0f;
	}
	else
	{
		if (e.flag && e.anim.frame >= 4)
		{
			if (!e.flag2)
			{
				e.flag2 = true;
				audioPlaySfx(SFX_HEAVY_STEP);
				animPlay(e.anim2, ICE_BLOCK_FX);
			}
			speed = BLOCK_SPEED * e.dir;
		}
	}
	const bool blocked = enemyMoveWalker(e.x, e.y, e.vy, e.grounded, e.dir, speed, dt, BLOCK_BODY,
	                                     false, true, 0.0f);
	if (blocked || (e.flag2 && worldBoxSolid(e.x - 10.0f, e.y - 2.0f, e.x + 10.0f, e.y + 2.0f)))
	{
		destroyBlock(e);
		return;
	}
	advance(e.anim);
	if (e.flag2)
		advance(e.anim2);
}

void drawBlock(const Enemy& e, const EnemyDrawCtx& c)
{
	drawClip(e.anim, c.x, c.y, e.dir > 0, c.tint);
	if (e.flag2)
		drawClip(e.anim2, c.x + (e.dir > 0 ? -25.0f : 26.0f), c.y + 8.0f, e.dir > 0, c.tint);
}

}

const EnemyDef WOLF_DEF = {
	.hp = 28, .contactDamage = 6, .init = init, .update = update, .updateDying = updateDying,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y - 29.5f, 21.0f, 27.5f }; },
	.onHit = onHit,
	.debris = [](const Enemy& e) { debris(e, wolfDebris); },
	.draw = [](const Enemy& e, const EnemyDrawCtx& c) {
		const bool fortress = stageManagerCurrent() == STAGE_SIGMA2;
		const bool snowStage = stageManagerCurrent() == STAGE_SNOW;
		C2D_Image litFrame = {};
		if ((fortress || snowStage) && gameState.lightsEnabled)
		{
			const int step = clips[e.anim.id].start + e.anim.frame - wolfStepStart;
			const int rect = fortress ? sigma2WolfRects[step] : snowWolfRects[step];
			if (rect >= 0)
				litFrame = image(rect);
		}
		drawClip(e.anim, c.x, c.y - 36.0f, e.dir > 0, c.tint, litFrame, fortress);
	},
	.drawMargin = 64.0f, .blinkWhenDying = true, .weakToFire = true, .sceneDeathExplosion = true,
};

const EnemyDef WOLF_BLOCK_DEF = {
	.hp = BLOCK_HP, .contactDamage = 3, .init = initBlock, .update = updateBlock,
	.hurtBox = [](const Enemy& e) { return EnemyHurtBox{ e.x, e.y, 7.0f, 16.0f }; },
	.debris = [](const Enemy& e) {
		for (int i = 0; i < 3; ++i)
			vfxSpawnDebris(blockParts[i], e.x, e.y, (i & 1) ? -e.dir : e.dir, DEBRIS_SNOW_ENEMIES);
	},
	.draw = drawBlock,
	.drawMargin = 48.0f, .explodeOnContact = true, .noDrop = true,
	.customDeathDebris = true,
};

} }
