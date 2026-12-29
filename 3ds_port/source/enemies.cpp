/* Intro Stage enemy glue: its StageEnemySet, the enemy shots (Hunter shot and City Stormer
 * missile) and the helpers its enemy modules share.  The pool, spawn cycle, hit, death, contact
 * damage and drawing live in enemy_system.cpp.  Each enemy type lives in intro_enemy_<type>.cpp.
 */
#include <math.h>
#include <string.h>

#include "camera.h"
#include "enemies.h"
#include "enemy_common.h"
#include "enemy_shot.h"
#include "enemy_system.h"
#include "game_state.h"
#include "game_view.h"
#include "gameplay_anims.h"
#include "intro_enemy_internal.h"
#include "stage.h"
#include "vfx.h"

using namespace introEnemy;

namespace {

constexpr float HUNTER_SHOT_RADIUS = 3.0f;
constexpr int HUNTER_SHOT_DAMAGE = introDamage(3);
constexpr int CITY_STORMER_MISSILE_DAMAGE = introDamage(2);

void explodeMissile(const Shot& shot)
{
	if (shot.targetVy >= 0.0f)
		vfxSpawnExplosion(shot.x, shot.y + 17.0f);
}

void expireMissile(Shot& shot)
{
	if (enemyNearView(shot.x, shot.y, 24.0f))
		explodeMissile(shot);
}

void accelerate(Shot& shot, float dt)
{
	shot.vx += (shot.targetVx - shot.vx) * 0.8f;
	shot.vy += (shot.targetVy - shot.vy) * 0.8f;
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
}

void updateHunterShot(Shot& shot, float dt)
{
	if (advance(shot.anim))
	{
		shot.active = false;
		return;
	}
	if (shot.anim.id == HUNTER_SHOT)
		accelerate(shot, dt);
}

void updateMissile(Shot& shot, float dt)
{
	if (advance(shot.anim))
	{
		expireMissile(shot);
		shot.active = false;
		return;
	}
	accelerate(shot, dt);
	bool vertical = shot.targetVy != 0.0f;
	float halfW = vertical ? 2.0f : 9.0f;
	float halfH = vertical ? 9.0f : 2.0f;
	if (stageBoxSolid(shot.x - halfW, shot.y - halfH, shot.x + halfW, shot.y + halfH))
	{
		explodeMissile(shot);
		shot.active = false;
	}
}

void touchHunterShot(Shot& shot, Player* player)
{
	if (shot.anim.id == HUNTER_SHOT &&
	    enemyOverlapsPlayer({ shot.x, shot.y, HUNTER_SHOT_RADIUS, HUNTER_SHOT_RADIUS }, *player))
	{
		playerDamage(player, HUNTER_SHOT_DAMAGE, shot.x);
		play(shot.anim, HUNTER_SHOT_HIT);
	}
}

void touchMissile(Shot& shot, Player* player)
{
	bool vertical = shot.targetVy != 0.0f;
	EnemyHurtBox box = { shot.x, shot.y, vertical ? 2.0f : 9.0f, vertical ? 9.0f : 2.0f };
	if (!enemyOverlapsPlayer(box, *player))
		return;
	playerDamage(player, CITY_STORMER_MISSILE_DAMAGE, shot.x);
	explodeMissile(shot);
	shot.active = false;
}

void drawHunterShot(const Shot& shot, const C2D_Image* images, float ox, float oy)
{
	drawIntroAnimation(images, shot.anim, shot.x + ox, shot.y + oy, false);
}

void drawMissile(const Shot& shot, const C2D_Image* images, float ox, float oy)
{
	const GameplayAnimId pose = shot.targetVy > 0.0f ? CITY_STORMER_MISSILE_DOWN
	                            : shot.targetVy < 0.0f ? CITY_STORMER_MISSILE_UP : CITY_STORMER_MISSILE;
	const C2D_Image image = images[gameplaySteps[gameplayAnims[pose].start].rect];
	const float left = roundf(shot.x + ox) - image.subtex->width * 0.5f;
	const float top = roundf(shot.y + oy) - image.subtex->height * 0.5f;
	if (left >= VIEW_RIGHT || left + image.subtex->width <= VIEW_X ||
	    top >= VIEW_BOTTOM || top + image.subtex->height <= VIEW_Y)
		return;
	C2D_DrawImageAt(image, left, top, 0.0f);
}

void drawDefault(const Enemy& e, const EnemyDrawCtx& ctx, bool flip)
{
	SpriteAnim anim = e.anim;
	if (gameState.lightsEnabled)
	{
		if (anim.id == BALL_DE_VOUX_WALK)
			anim.id = flip ? INTRO_LIT_BALL_DE_VOUX_WALK_RIGHT : INTRO_LIT_BALL_DE_VOUX_WALK_LEFT;
		else if (anim.id == BALL_DE_VOUX_TURN)
			anim.id = flip ? INTRO_LIT_BALL_DE_VOUX_TURN_RIGHT : INTRO_LIT_BALL_DE_VOUX_TURN_LEFT;
	}
	drawIntroAnimation(ctx.images, anim, ctx.x, ctx.y, flip, ctx.tint);
}

const EnemyDef INTRO_SMASHER_DEF = [] {
	EnemyDef def = SMASHER_DEF;
	def.init = [](Enemy& e, const Player& player) {
		e.dir = -1;
		SMASHER_DEF.init(e, player);
	};
	return def;
}();

// Indexed by EnemyType; null for the types this stage never spawns.
const EnemyDef* const INTRO_DEFS[ENEMY_TYPE_COUNT] = {
	&PHUNTER_DEF, &SPIKY_DEF, &TELLY_DEF, &BALL_DE_VOUX_DEF,
	&INTRO_SMASHER_DEF, &PUSHER_DEF, &CITY_STORMER_DEF, &BIRDY_DEF,
	nullptr, nullptr, nullptr, nullptr,
};

const ShotDef INTRO_SHOTS[SHOT_KIND_COUNT] = {
	/* HUNTER  */ { SPAWN_MARGIN, updateHunterShot, touchHunterShot, drawHunterShot, nullptr },
	/* MISSILE */ { 272.0f, updateMissile, touchMissile, drawMissile, expireMissile },
	/* METALL  */ {},
	/* CANNON  */ {},
};

bool s_introRightSpawned;

bool isIntroRightSpawn(const EnemySpawn& spawn)
{
	// intro_level.gd spawns SpawnEnemy3 when the player's origin crosses X = 70.
	return spawn.type == ENEMY_PHUNTER && spawn.x == 320.0f && spawn.y == -24.0f;
}

bool allowIntroSpawn(const EnemySpawn& spawn)
{
	return !spawn.opening && (s_introRightSpawned || !isIntroRightSpawn(spawn));
}

const StageEnemySet INTRO_SET = {
	.spawns = introEnemySpawns,
	.count = INTRO_ENEMY_COUNT,
	.defs = INTRO_DEFS,
	.damage = introDamage,
	.drawDefault = drawDefault,
	.spawnsEnabled = nullptr,
	.shots = INTRO_SHOTS,
	.dropAsProp = false,
	.armorFirst = false,
	.flashRefresh = false,
	.hitSfxOnKill = true,
	.shotsBeforeEnemies = true,
	.flameLoop = false,
	.spawnAllowed = allowIntroSpawn,
};

static_assert(INTRO_ENEMY_COUNT <= MAX_ENEMY_SPAWNS, "raise MAX_ENEMY_SPAWNS");

bool introBound()
{
	return enemySystemSet() == &INTRO_SET;
}

} // namespace

namespace introEnemy {

const GameplayStep& animationStep(const SpriteAnim& anim)
{
	return gameplaySteps[gameplayAnims[anim.id].start + anim.frame];
}

void snapWalkerOnSpawn(Enemy& enemy, const WalkerBody& body)
{
	enemySnapWalker(enemy.x, enemy.y, enemy.grounded, enemy.dir, body);
}

bool moveWalker(Enemy& enemy, float speed, float dt, const WalkerBody& body, bool stopAtLedge)
{
	return enemyMoveWalker(enemy.x, enemy.y, enemy.vy, enemy.grounded, enemy.dir,
	                       speed, dt, body, stopAtLedge, true);
}

void fireEnemyShot(float x, float y, float vx, float vy, int life, GameplayAnimId anim)
{
	EnemyShotKind kind = anim == CITY_STORMER_MISSILE ? SHOT_CITY_STORMER_MISSILE : SHOT_HUNTER;
	enemyShotSpawn({ true, kind, false, x, y, 0.0f, 0.0f, vx, vy, life, { anim, 0, 0 } });
}

void drawIntroAnimation(const C2D_Image* images, const SpriteAnim& anim, float x, float y,
                        bool flip, const C2D_ImageTint* tint)
{
	const GameplayStep& step = animationStep(anim);
	if (step.rect < 0)
		return;
	C2D_Image image = images[step.rect];
	float side = flip ? -1.0f : 1.0f;
	// Citro2D mirrors the UVs and keeps the same top-left pixel position.
	C2D_DrawImageAt(image, roundf(x) + (step.centerX2 * side - image.subtex->width) * 0.5f,
	                roundf(y) + (step.centerY2 - image.subtex->height) * 0.5f, 0.0f, tint, side);
}

} // namespace introEnemy

void enemiesReset(bool startInIntroRoom)
{
	s_introRightSpawned = false;
	enemySystemBind(INTRO_SET, startInIntroRoom);
}

void enemiesUpdate(const Player* player, float dt)
{
	if (!introBound())
		return;
	if (player->hp > 0)
	{
		const float originX = player->x - PLAYER_GODOT_X_OFFSET;
		const bool opening = originX < 550.0f;
		const bool right = !s_introRightSpawned && originX > 70.0f;
		for (int i = 0; (opening || right) && i < INTRO_ENEMY_COUNT; ++i)
		{
			const auto& spawn = introEnemySpawns[i];
			const float dx = player->x - spawn.x, dy = player->y - spawn.y;
			if (opening && spawn.opening && dx * dx + dy * dy <= 600.0f * 600.0f)
				enemySystemSpawnMarked(i, *player);
			if (right && isIntroRightSpawn(spawn))
				s_introRightSpawned = enemySystemSpawnMarked(i, *player);
		}
	}
	enemySystemUpdate(*player, dt);
}

void enemiesDamagePlayer(Player* player)
{
	if (introBound())
		enemySystemDamagePlayer(player);
}

int enemiesActiveCount()
{
	return introBound() ? enemySystemActiveCount() : 0;
}

bool enemiesShotAt(int index, EnemyShotView& view)
{
	if (!introBound() || index < 0 || index >= MAX_ENEMY_SHOTS)
		return false;

	const Shot& shot = enemyShotAt(index);
	if (!shot.active)
		return false;

	view = { shot.x, shot.y, shot.kind == SHOT_CITY_STORMER_MISSILE,
	         shot.anim.id == HUNTER_SHOT_HIT };
	return true;
}

void enemiesDraw(const C2D_Image* images, float offsetX, float offsetY)
{
	if (introBound())
		enemySystemDraw(images, offsetX, offsetY, 0);
}
