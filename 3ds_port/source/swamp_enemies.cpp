#include <math.h>

#include "enemy_catalog.h"
#include "game_state.h"
#include "gameplay_anims.h"
#include "props.h"
#include "swamp_enemy_internal.h"
#include "swamp_enemy_spawns.h"

namespace swamp { namespace enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(swampEnemySpawns) / sizeof(swampEnemySpawns[0]);
constexpr int SPIDER_COUNT = sizeof(swampSpiderTriggers) / sizeof(swampSpiderTriggers[0]);
constexpr int LAST_CHECKPOINT = 4;
static_assert(MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Swamp has too many enemy spawn markers");

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(rects[0])];
int s_smoke;
int s_checkpoint;
bool s_respawnAllowed;
bool s_spiderSpawned[SPIDER_COUNT];
ShotDef s_shots[SHOT_KIND_COUNT];

const EnemyDef BALL_DEF = [] {
	EnemyDef def = introEnemy::BALL_DE_VOUX_DEF;
	def.init = [](Enemy& e, const Player& player) {
		const int dir = e.dir;
		introEnemy::BALL_DE_VOUX_DEF.init(e, player);
		e.dir = dir;
	};
	return def;
}();

const EnemyDef* const DEFS[ENEMY_TYPE_COUNT] = {
	nullptr, &introEnemy::SPIKY_DEF, nullptr, &BALL_DEF,
	nullptr, nullptr, nullptr, &introEnemy::BIRDY_DEF,
	&fireEnemy::SWAMP_METALL_DEF, nullptr, nullptr, nullptr,
	&HOPPER_DEF, &DRIVER_DEF, &BAT_DEF, &CANNON_DEF, &TOMBORT_DEF, &SPIDER_DEF,
};

bool spawnsEnabled()
{
	return s_checkpoint < LAST_CHECKPOINT;
}

bool spawnAllowed(const EnemySpawn& spawn)
{
	return s_respawnAllowed || !spawn.requiresRespawn;
}

void drawDefault(const Enemy& e, const EnemyDrawCtx& ctx, bool flip)
{
	if (e.type == ENEMY_BALL_DE_VOUX)
	{
		SpriteAnim anim = e.anim;
		const bool walking = anim.id == BALL_DE_VOUX_WALK;
		if (!gameState.lightsEnabled)
			anim.id = walking ? BALL_WALK : BALL_TURN;
		else if (walking)
			anim.id = flip ? BALL_WALK_RIGHT : BALL_WALK_LEFT;
		else
			anim.id = flip ? BALL_TURN_RIGHT : BALL_TURN_LEFT;
		drawClip(anim, ctx.x, ctx.y, flip, ctx.tint, false, true);
		return;
	}
	introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
}

const StageEnemySet SET = {
	.spawns = swampEnemySpawns,
	.count = MARKER_COUNT,
	.defs = DEFS,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; }, // damage.gd, normal Swamp
	.drawDefault = drawDefault,
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.armorFirst = true,
	.spawnAllowed = spawnAllowed,
	.hitFlashBlend = 0.6f,
};

void spawnSpiders(const Player& player)
{
	const float x = player.x - PLAYER_GODOT_X_OFFSET;
	for (int i = 0; i < SPIDER_COUNT; ++i)
		if (!s_spiderSpawned[i] && x > swampSpiderTriggers[i].playerX)
			s_spiderSpawned[i] = enemySystemSpawn(swampSpiderTriggers[i].spawn, player);
}

}

bool load()
{
	if (!texLoad("romfs:/swamp_enemies.t3x", s_texture, TextureMemory::Ram))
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
	setShotDefs(s_shots);
	s_shots[SHOT_METALL] = fireEnemy::metallShotDef();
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
	s_checkpoint = checkpoint;
	s_respawnAllowed = checkpoint < 3;
	for (bool& spawned : s_spiderSpawned)
		spawned = checkpoint >= 3;
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	if (player->hp > 0 && spawnsEnabled())
		spawnSpiders(*player);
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

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, clips, steps);
}

void drawClip(const SpriteAnim& anim, float x, float y, bool flipX,
              const C2D_ImageTint* tint, bool flipY, bool snapToPixel)
{
	const auto& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = image(step.rect);
	const float sx = flipX ? -1.0f : 1.0f;
	const float sy = flipY ? -1.0f : 1.0f;
	float left = roundf(x) + (step.centerX2 * sx - sprite.subtex->width) * 0.5f;
	float top = roundf(y) + (step.centerY2 * sy - sprite.subtex->height) * 0.5f;
	if (snapToPixel)
	{
		// Ball De Voux's 59 px source canvas leaves the cropped quad on half pixels.
		left = floorf(left + 0.5f);
		top = floorf(top + 0.5f);
	}
	C2D_DrawImageAt(sprite, left, top, 0.0f, tint, sx, sy);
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

} }
