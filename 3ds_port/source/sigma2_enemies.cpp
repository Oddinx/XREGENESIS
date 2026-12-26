#include <math.h>

#include "enemy_catalog.h"
#include "enemy_system.h"
#include "sigma2_enemies.h"
#include "sigma2_enemy_internal.h"
#include "sigma2_enemy_spawns.h"
#include "sigma2_progression.h"
#include "tex_loader.h"

namespace sigma2 { namespace enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(sigma2EnemySpawns) / sizeof(*sigma2EnemySpawns);
static_assert(MARKER_COUNT == 84 && MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Invalid Sigma 2 spawn count");

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(*rects)];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];
ShotDef s_shots[SHOT_KIND_COUNT];
int s_checkpoint;
unsigned s_tick;

// introEnemy::SMASHER_DEF forces dir = -1 in init; Sigma 2 spawns Smashers facing right (dir = 1).
const EnemyDef SMASHER_DEF = [] {
	EnemyDef def = introEnemy::SMASHER_DEF;
	def.init = [](Enemy& e, const Player& player) {
		const int dir = e.dir;
		introEnemy::SMASHER_DEF.init(e, player);
		e.dir = dir;
	};
	return def;
}();

bool spawnsEnabled()
{
	return s_checkpoint != SIGMA2_FINAL_CHECKPOINT;
}

void drawDefault(const Enemy& e, const EnemyDrawCtx& ctx, bool flip)
{
	introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
}

const StageEnemySet SET = {
	.spawns = sigma2EnemySpawns,
	.count = MARKER_COUNT,
	.defs = s_defs,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; },
	.drawDefault = drawDefault,
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.armorFirst = true,
	.hitFlashBlend = 0.6f,
	.trainWeaponHits = true,
};

void bindDefs()
{
	s_defs[ENEMY_SPIKE_ROLLER] = &desert::enemies::SPIKE_ROLLER_DEF;
	s_defs[ENEMY_PUSHER] = &introEnemy::PUSHER_DEF;
	s_defs[ENEMY_SMASHER] = &SMASHER_DEF;
	s_defs[ENEMY_FROST_HOGANMER] = &snow::enemies::FROST_HOGANMER_DEF;
	s_defs[ENEMY_SPIKY] = &introEnemy::SPIKY_DEF;
	s_defs[ENEMY_AIR_CANNON] = &air::enemies::AIR_CANNON_DEF;
	s_defs[ENEMY_ICE_JUMPER] = &snow::enemies::ICE_JUMPER_DEF;
	s_defs[ENEMY_FALLING_SPIKE] = &FALLING_SPIKE_DEF;
	s_defs[ENEMY_WALL_CANNON] = &fireEnemy::CANNON_DEF;
	s_defs[ENEMY_SPINE] = &desert::enemies::SPINE_DEF;
	s_defs[ENEMY_ICE_SPIKE_PLATFORM] = &ICE_SPIKE_PLATFORM_DEF;
	s_defs[ENEMY_JAMMINGER] = &air::enemies::JAMMINGER_DEF;
	s_defs[ENEMY_WOLF] = &snow::enemies::WOLF_DEF;
	s_defs[ENEMY_WOLF_ICE_BLOCK] = &snow::enemies::WOLF_BLOCK_DEF;

	snow::enemies::setShotDefs(s_shots);
	s_shots[SHOT_WALL_CANNON] = fireEnemy::metallShotDef();
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/sigma2_enemies.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(rects) / sizeof(*rects); ++i)
	{
		const ArtRect& r = rects[i];
		s_subtextures[i] = {
			static_cast<u16>(r.w), static_cast<u16>(r.h),
			static_cast<float>(r.x) / s_texture.width,
			1.0f - static_cast<float>(r.y) / s_texture.height,
			static_cast<float>(r.x + r.w) / s_texture.width,
			1.0f - static_cast<float>(r.y + r.h) / s_texture.height,
		};
	}
	bindDefs();
	return true;
}

void exit()
{
	if (enemySystemSet() == &SET)
		enemySystemUnbind();
	resetIceState();
	snow::enemies::frostParticlesReset();
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

void reset(int checkpoint)
{
	enemySystemBind(SET, false);
	resetIceState();
	snow::enemies::frostParticlesReset();
	s_checkpoint = checkpoint;
	s_tick = 0;
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	setIcePlayer(player);
	++s_tick;
	enemySystemUpdate(*player, dt);
	snow::enemies::frostParticlesUpdate(dt);
	syncPlatformSolids();
}

void damagePlayer(Player* player)
{
	enemySystemDamagePlayer(player);
}

void draw(const C2D_Image* gameplayImages, float ox, float oy)
{
	enemySystemDraw(gameplayImages, ox, oy, s_tick);
	snow::enemies::frostParticlesDraw(ox, oy);
}

C2D_Image image(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

C2D_Image debrisImage(int rect)
{
	constexpr int count = sizeof(rects) / sizeof(*rects);
	return s_texture.data && rect >= 0 && rect < count ? image(rect) : C2D_Image{};
}

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, clips, steps);
}

void drawRect(int rect, float x, float y, const C2D_ImageTint* tint)
{
	if (rect < 0 || !s_texture.data)
		return;
	const C2D_Image sprite = image(rect);
	C2D_DrawImageAt(sprite, roundf(x - sprite.subtex->width * 0.5f),
	                roundf(y - sprite.subtex->height * 0.5f), 0.0f, tint);
}

void drawClip(const SpriteAnim& anim, float x, float y, const C2D_ImageTint* tint)
{
	const ArtStep& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0 || !s_texture.data)
		return;
	const C2D_Image sprite = image(step.rect);
	C2D_DrawImageAt(sprite, roundf(x + (step.centerX2 - sprite.subtex->width) * 0.5f),
	                roundf(y + (step.centerY2 - sprite.subtex->height) * 0.5f), 0.0f, tint);
}

} } // namespace sigma2::enemies
