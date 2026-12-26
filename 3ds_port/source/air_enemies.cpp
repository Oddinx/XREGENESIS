#include <math.h>

#include "air_enemy_internal.h"
#include "collectibles.h"
#include "enemy_catalog.h"
#include "enemy_system.h"
#include "air_enemy_spawns.h"

namespace air::enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(airEnemySpawns) / sizeof(*airEnemySpawns);
static_assert(MARKER_COUNT == 111 && MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Invalid Air spawn count");

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(*rects)];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];
ShotDef s_shots[SHOT_KIND_COUNT];
int s_checkpoint;
bool s_heartSpawned, s_etankSpawned;

bool spawnsEnabled()
{
	return s_checkpoint != AIR_FINAL_ENEMY_CHECKPOINT;
}

const StageEnemySet SET = {
	.spawns = airEnemySpawns,
	.count = MARKER_COUNT,
	.defs = s_defs,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; },
	.drawDefault = [](const Enemy& e, const EnemyDrawCtx& ctx, bool flip) {
		introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
	},
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.armorFirst = true,
	.hitFlashBlend = 0.6f,
	.trainWeaponHits = true,
	.drawOverride = drawReusedEnemy,
};

void bindDefs()
{
	s_defs[ENEMY_COPTER] = &train::enemies::COPTER_DEF;
	s_defs[ENEMY_CANNON_DRIVER] = &swamp::enemies::DRIVER_DEF;
	s_defs[ENEMY_AIR_CANNON] = &AIR_CANNON_DEF;
	s_defs[ENEMY_PHUNTER] = &introEnemy::PHUNTER_DEF;
	s_defs[ENEMY_GROUND_CANNON] = &swamp::enemies::CANNON_DEF;
	s_defs[ENEMY_JAMMINGER] = &JAMMINGER_DEF;
	s_defs[ENEMY_STORK] = &snow::enemies::STORK_DEF;
	s_defs[ENEMY_BIRDY] = &introEnemy::BIRDY_DEF;
	s_defs[ENEMY_PUSHER] = &introEnemy::PUSHER_DEF;

	// Desert supplies Phunter's shot. Swamp replaces the overlapping Hopper entry.
	desert::enemies::setShotDefs(s_shots);
	swamp::enemies::setShotDefs(s_shots);
	s_shots[SHOT_TRAIN_COPTER_BOMB] = train::enemies::COPTER_BOMB_DEF;
	// Fire uses the same update, touch and draw callbacks for both projectiles.
	s_shots[SHOT_WALL_CANNON] = fireEnemy::metallShotDef();
}

void spawnTank(CollectibleKind kind, float x, float y, bool& spawned)
{
	if (!spawned && enemyNearView(x, y, ENEMY_SPAWN_MARGIN))
	{
		collectiblesSpawn(kind, MAV_AIR, x, y);
		spawned = true;
	}
}

void drawStep(const AnimStep& step, float x, float y, const C2D_ImageTint* tint,
              float angle, float offsetX, float offsetY, bool mirror = false)
{
	if (step.rect < 0)
		return;
	const C2D_Image sprite = image(step.rect);
	const float sx = mirror ? -1.0f : 1.0f;
	const float dx = step.centerX2 * 0.5f * sx + offsetX;
	const float dy = step.centerY2 * 0.5f + offsetY;
	if (angle == 0.0f)
	{
		C2D_DrawImageAt(sprite, roundf(x + dx - sprite.subtex->width * 0.5f),
		                roundf(y + dy - sprite.subtex->height * 0.5f), 0.0f, tint, sx);
		return;
	}
	const float c = cosf(angle), s = sinf(angle);
	C2D_DrawImageAtRotated(sprite, roundf(x + dx * c - dy * s), roundf(y + dx * s + dy * c),
	                       0.0f, angle, tint);
}

}

bool load()
{
	if (!texLoad("romfs:/air_enemies.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(rects) / sizeof(*rects); ++i)
	{
		const ArtRect& rect = rects[i];
		s_subtextures[i] = { (u16)rect.w, (u16)rect.h, (float)rect.x / s_texture.width,
		                     1.0f - (float)rect.y / s_texture.height,
		                     (float)(rect.x + rect.w) / s_texture.width,
		                     1.0f - (float)(rect.y + rect.h) / s_texture.height };
	}
	bindDefs();
	return true;
}

void exit()
{
	if (enemySystemSet() == &SET)
		enemySystemUnbind();
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

void reset(int checkpoint, const Player& player)
{
	enemySystemBind(SET, false);
	s_checkpoint = checkpoint;
	s_heartSpawned = gameStateHasHeart(MAV_AIR);
	s_etankSpawned = gameStateHasEtank(MAV_AIR);
	enemySystemSpawnForTransition(player);
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	if (player->hp > 0 && spawnsEnabled())
	{
		spawnTank(COLLECTIBLE_HEART, AIR_HEART_X, AIR_HEART_Y, s_heartSpawned);
		spawnTank(COLLECTIBLE_ETANK, AIR_ETANK_X, AIR_ETANK_Y, s_etankSpawned);
	}
	enemySystemUpdate(*player, dt);
}

void damagePlayer(Player* player)
{
	enemySystemDamagePlayer(player);
}

void draw(const C2D_Image* gameplayImages, float ox, float oy)
{
	enemySystemDraw(gameplayImages, ox, oy, 0);
}

C2D_Image image(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

void drawClip(const SpriteAnim& anim, float x, float y, const C2D_ImageTint* tint,
              float angle, float offsetX, float offsetY)
{
	const AnimStep& step = gameState.lightsEnabled
	    ? litSteps[litStarts[nativeLitClips[anim.id]][0] + anim.frame]
	    : steps[clips[anim.id].start + anim.frame];
	drawStep(step, x, y, tint, angle, offsetX, offsetY);
}

void drawAppearance(LitClip clip, int frame, float x, float y, const C2D_ImageTint* tint,
                    bool mirror, bool lights)
{
	const int start = litStarts[clip][lights ? int(mirror) : 2];
	drawStep(litSteps[start + frame], x, y, tint, 0.0f, 0.0f, 0.0f, !lights && mirror);
}

}
