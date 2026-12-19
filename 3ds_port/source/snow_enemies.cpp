#include <math.h>

#include "enemy_catalog.h"
#include "props.h"
#include "snow_enemy_internal.h"
#include "snow_enemy_spawns.h"

namespace snow { namespace enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(snowEnemySpawns) / sizeof(snowEnemySpawns[0]);
constexpr int BOSS_CHECKPOINT = 2;
static_assert(MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Snow has too many enemy spawn markers");

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(rects[0])];
int s_smoke;
int s_checkpoint;
ShotDef s_shots[SHOT_KIND_COUNT];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];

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
	return s_checkpoint != BOSS_CHECKPOINT;
}

void drawDefault(const Enemy& e, const EnemyDrawCtx& ctx, bool flip)
{
	introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
}

const StageEnemySet SET = {
	.spawns = snowEnemySpawns,
	.count = MARKER_COUNT,
	.defs = s_defs,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; }, // damage.gd, normal Snow
	.drawDefault = drawDefault,
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.armorFirst = true,
	.hitFlashBlend = 0.6f,
};

void bindDefs()
{
	s_defs[ENEMY_SMASHER] = &SMASHER_DEF;
	s_defs[ENEMY_ICE_JUMPER] = &ICE_JUMPER_DEF;
	s_defs[ENEMY_WOLF] = &WOLF_DEF;
	s_defs[ENEMY_WOLF_ICE_BLOCK] = &WOLF_BLOCK_DEF;
	s_defs[ENEMY_STORK] = &STORK_DEF;
	s_defs[ENEMY_FROST_RAVEN] = &FROST_RAVEN_DEF;
	s_defs[ENEMY_FROST_HOGANMER] = &FROST_HOGANMER_DEF;
	s_defs[ENEMY_RIDE_ARMOR] = &RIDE_ARMOR_DEF;
}

}

bool load()
{
	if (!texLoad("romfs:/snow_enemies.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(rects) / sizeof(rects[0]); ++i)
	{
		const auto& r = rects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
	}
	s_smoke = vfxFindAnim("dashSmoke");
	bindDefs();
	setShotDefs(s_shots);
	return true;
}

void exit()
{
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

C2D_Image image(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

void reset(int checkpoint)
{
	enemySystemBind(SET, false);
	frostParticlesReset();
	rideReset();
	s_checkpoint = checkpoint;
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	if (player->hp <= 0)
		return;
	enemySystemUpdate(*player, dt);
	frostParticlesUpdate(dt);
}

void damagePlayer(Player* player)
{
	enemySystemDamagePlayer(player);
}

void draw(const C2D_Image* gameplayImages, float ox, float oy)
{
	enemySystemDraw(gameplayImages, ox, oy, 0);
	frostParticlesDraw(ox, oy);
}

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, clips, steps);
}

void drawClip(const SpriteAnim& anim, float x, float y, bool flipX, const C2D_ImageTint* tint, C2D_Image litFrame)
{
	const auto& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = litFrame.subtex ? litFrame : image(step.rect);
	const float sx = flipX ? -1.0f : 1.0f;
	C2D_DrawImageAt(sprite, roundf(x) + (step.centerX2 * sx - sprite.subtex->width) * 0.5f,
	                roundf(y) + (step.centerY2 - sprite.subtex->height) * 0.5f,
	                0.0f, tint, sx, 1.0f);
}

void smoke(float x, float y, bool flip)
{
	if (s_smoke >= 0 && enemyNearView(x, y, 24.0f))
		vfxSpawn(s_smoke, x, y, 0.0f, -10.0f, flip, vfxAnimLength(s_smoke));
}

void moveFlying(Enemy& e, float dt, float dx, float dy, float halfW, float halfH)
{
	const float x = e.x + dx;
	const float y = e.y + dy;
	if (!worldBoxSolid(x + e.vx * dt - halfW, y - halfH, x + e.vx * dt + halfW, y + halfH))
		e.x += e.vx * dt;
	else
		e.vx = 0.0f;
	const float nextY = y + e.vy * dt;
	if (!worldBoxSolid(e.x + dx - halfW, nextY - halfH, e.x + dx + halfW, nextY + halfH))
		e.y += e.vy * dt;
	else
		e.vy = 0.0f;
}

EnemyHurtBox hiddenBox(const Enemy& e)
{
	return { e.x, e.y + 100000.0f, 0.0f, 0.0f };
}

} }
