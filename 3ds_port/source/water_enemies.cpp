#include <cmath>

#include "collectibles.h"
#include "enemy_catalog.h"
#include "enemy_system.h"
#include "weapons.h"
#include "water_enemies.h"
#include "water_enemy_internal.h"
#include "water_enemy_spawns.h"
#include "water_gimmicks.h"

namespace water::enemies {
namespace {

constexpr int SPAWN_COUNT = sizeof(waterEnemySpawns) / sizeof(*waterEnemySpawns);
static_assert(SPAWN_COUNT == 80 && SPAWN_COUNT <= MAX_ENEMY_SPAWNS, "Invalid Water spawn count");

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(*rects)];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];
ShotDef s_shots[SHOT_KIND_COUNT];
int s_checkpoint;
bool s_heartSpawned, s_etankSpawned;

bool spawnsEnabled()
{
	return s_checkpoint != WATER_FINAL_ENEMY_CHECKPOINT;
}

const StageEnemySet SET = {
	.spawns = waterEnemySpawns,
	.count = SPAWN_COUNT,
	.defs = s_defs,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; },
	.drawDefault = [](const Enemy& e, const EnemyDrawCtx& ctx, bool flip) {
		introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
	},
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.hitFlashBlend = 0.6f,
	.trainWeaponHits = true,
	.hitTellyTarget = gimmicks::hitShipWithTelly,
};

void bindDefs()
{
	s_defs[ENEMY_HOPPER_SR] = &swamp::enemies::HOPPER_DEF;
	s_defs[ENEMY_BATTON_BONE] = &swamp::enemies::BAT_DEF;
	s_defs[ENEMY_TOMBORT] = &swamp::enemies::TOMBORT_DEF;
	s_defs[ENEMY_TELLY] = &introEnemy::TELLY_DEF;
	s_defs[ENEMY_CLAM] = &CLAM_DEF;
	s_defs[ENEMY_PROP_FISH] = &PROP_FISH_DEF;
	s_defs[ENEMY_VICTOROID] = &VICTOROID_DEF;
	s_defs[ENEMY_JELLY_FISH] = &JELLY_FISH_DEF;
	s_defs[ENEMY_UTUBORITA] = &UTUBORITA_DEF;

	swamp::enemies::setShotDefs(s_shots);
	s_shots[SHOT_WATER_CLAM] = CLAM_SHOT_DEF;
	s_shots[SHOT_WATER_VICTOROID] = VICTOROID_SHOT_DEF;
}

void spawnTank(CollectibleKind kind, const float (&pos)[2], bool& spawned)
{
	if (!spawned && enemyNearView(pos[0], pos[1], ENEMY_SPAWN_MARGIN))
	{
		collectiblesSpawn(kind, MAV_WATER, pos[0], pos[1]);
		spawned = true;
	}
}

}

bool load()
{
	if (!texLoad("romfs:/water_enemies.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(rects) / sizeof(*rects); ++i)
	{
		const ArtRect& r = rects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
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

void reset(int checkpoint)
{
	enemySystemBind(SET, false);
	s_checkpoint = checkpoint;
	s_heartSpawned = gameStateHasHeart(MAV_WATER);
	s_etankSpawned = gameStateHasEtank(MAV_WATER);
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	if (player->hp <= 0)
		return;
	if (spawnsEnabled())
	{
		spawnTank(COLLECTIBLE_ETANK, waterEtankSpawn, s_etankSpawned);
		spawnTank(COLLECTIBLE_HEART, waterHeartSpawn, s_heartSpawned);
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
	drawPropFishBubbles(ox, oy);
}

C2D_Image debrisImage(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

float playerDistanceSquared(const Enemy& e, const Player& player)
{
	const float dx = player.x - PLAYER_GODOT_X_OFFSET - e.x, dy = player.y - e.y;
	return dx * dx + dy * dy;
}

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, clips, steps);
}

C2D_Image clipFrame(const SpriteAnim& anim, float x, float y, bool flip, C2D_DrawParams& params)
{
	const ArtStep& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0)
		return {};
	const C2D_Image sprite = debrisImage(step.rect);
	const float sx = flip ? -1.0f : 1.0f;
	params = { { std::round(x + (step.centerX2 * sx - sprite.subtex->width) * 0.5f),
	             std::round(y + (step.centerY2 - sprite.subtex->height) * 0.5f),
	             sx * sprite.subtex->width, float(sprite.subtex->height) }, {}, 0.0f, 0.0f };
	return sprite;
}

void drawClip(const SpriteAnim& anim, float x, float y, bool flip, const C2D_ImageTint* tint)
{
	C2D_DrawParams params;
	const C2D_Image sprite = clipFrame(anim, x, y, flip, params);
	if (sprite.subtex)
		C2D_DrawImage(sprite, &params, tint);
}

void drawCentered(C2D_Image image, float x, float y, float angle, const C2D_ImageTint* tint)
{
	C2D_DrawImageAtRotated(image, std::round(x), std::round(y), 0.0f, angle, tint);
}

void spawnBubble(float x, float y, float speed)
{
	if (enemyNearView(x, y, 16.0f))
		vfxSpawnParticle(x, y, 0, -speed, 0, 0.8f, 0, 0, VfxParticleStyle::WaterBubble);
}

void traceBox(BusterSweep& sweep, int index, const EnemyHurtBox& box)
{
	sweep.test(box.x - box.halfW, box.y - box.halfH, box.x + box.halfW, box.y + box.halfH,
	           BUSTER_ENEMY, index, false, 1);
}

}
