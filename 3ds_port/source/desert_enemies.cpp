#include <math.h>

#include "desert_enemy_internal.h"
#include "desert_enemy_spawns.h"
#include "enemy_catalog.h"
#include "game_state.h"
#include "gameplay_anims.h"
#include "props.h"

namespace desert { namespace enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(desertEnemySpawns) / sizeof(desertEnemySpawns[0]);
constexpr int FINAL_CHECKPOINT = 4;
static_assert(MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Desert has too many enemy spawn markers");

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(rects[0])];
int s_smoke;
int s_smallSmoke;
int s_checkpoint;
unsigned s_tick;
u8 s_terrainBrightness = 255;
C2D_ImageTint s_terrainTint;
bool s_stormerSpawned[2];
ShotDef s_shots[SHOT_KIND_COUNT];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];

bool spawnsEnabled()
{
	return s_checkpoint != FINAL_CHECKPOINT;
}

bool spawnAllowed(const EnemySpawn& spawn)
{
	if (spawn.type != ENEMY_SAND_STORMER)
		return true;
	const ptrdiff_t index = &spawn - desertEnemySpawns;
	return index >= 0 && index < 2 && !s_stormerSpawned[index];
}

void drawDefault(const Enemy& e, const EnemyDrawCtx& ctx, bool flip)
{
	if (e.type == ENEMY_PHUNTER)
	{
		constexpr int art[][3] = {
			{ DESERT_PHUNTER_IDLE_LEFT, DESERT_PHUNTER_IDLE_RIGHT, DESERT_PHUNTER_IDLE_RAW },
			{ DESERT_PHUNTER_RUN_LEFT, DESERT_PHUNTER_RUN_RIGHT, DESERT_PHUNTER_RUN_RAW },
			{ DESERT_PHUNTER_SHOOT_LEFT, DESERT_PHUNTER_SHOOT_RIGHT, DESERT_PHUNTER_SHOOT_RAW },
			{ DESERT_PHUNTER_HURT_LEFT, DESERT_PHUNTER_HURT_RIGHT, DESERT_PHUNTER_HURT_RAW },
			{ DESERT_PHUNTER_DYING_SABER_LEFT, DESERT_PHUNTER_DYING_SABER_RIGHT, DESERT_PHUNTER_DYING_SABER_RAW },
		};
		int pose = 0;
		switch (e.anim.id)
		{
			case PHUNTER_RUN: pose = 1; break;
			case PHUNTER_SHOOT: pose = 2; break;
			case PHUNTER_HURT: pose = 3; break;
			case PHUNTER_DYING_SABER: pose = 4; break;
		}
		const bool lights = gameState.lightsEnabled;
		const SpriteAnim anim = { art[pose][lights ? int(flip) : 2], e.anim.frame, 0 };
		drawClip(anim, ctx.x, ctx.y, !lights && flip, ctx.tint);
		return;
	}
	introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
}

const StageEnemySet SET = {
	.spawns = desertEnemySpawns,
	.count = MARKER_COUNT,
	.defs = s_defs,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; }, // damage.gd, normal Desert
	.drawDefault = drawDefault,
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.armorFirst = true,
	.spawnAllowed = spawnAllowed,
	.hitFlashBlend = 0.6f,
};

void bindDefs()
{
	s_defs[ENEMY_PHUNTER] = &introEnemy::PHUNTER_DEF;
	s_defs[ENEMY_SPIKY] = &introEnemy::SPIKY_DEF;
	s_defs[ENEMY_TELLY] = &introEnemy::TELLY_DEF;
	s_defs[ENEMY_HOPPER_SR] = &HOPPER_DEF;
	s_defs[ENEMY_BATTON_BONE] = &BAT_DEF;
	s_defs[ENEMY_TURN_CANNON] = &TURN_CANNON_DEF;
	s_defs[ENEMY_SPIKE_ROLLER] = &SPIKE_ROLLER_DEF;
	s_defs[ENEMY_SPINE] = &SPINE_DEF;
	s_defs[ENEMY_ASPIS] = &ASPIS_DEF;
	s_defs[ENEMY_SAND_STORMER] = &SAND_STORMER_DEF;
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/desert_enemies.t3x", s_texture, TextureMemory::Ram))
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
	s_smallSmoke = vfxFindAnim("smallSmoke");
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
	s_checkpoint = checkpoint;
	s_tick = 0;
	s_stormerSpawned[0] = checkpoint >= 1;
	s_stormerSpawned[1] = checkpoint >= 4;
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	++s_tick;
	enemySystemUpdate(*player, dt);
}

void damagePlayer(Player* player)
{
	enemySystemDamagePlayer(player);
}

void draw(const C2D_Image* gameplayImages, float ox, float oy, u8 terrainBrightness)
{
	s_terrainBrightness = terrainBrightness;
	if (terrainBrightness < 255)
		C2D_PlainImageTint(&s_terrainTint,
		                   C2D_Color32(terrainBrightness, terrainBrightness, terrainBrightness, 255), 1.0f);
	enemySystemDraw(gameplayImages, ox, oy, s_tick);
	s_terrainBrightness = 255;
}

u8 terrainBrightness()
{
	return s_terrainBrightness;
}

u8 selfLitBrightness(float reduction)
{
	// enemy_base.gd adds Desert's 0.5 ambient level to SelfLight, offsetting
	// AmbientLight's 0.5 subtraction. Approximate the resulting sprite light uniformly.
	return gameState.lightsEnabled ? (u8)(255.0f * (1.0f - reduction) + 0.5f) : 255;
}

bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, clips, steps);
}

void drawClip(const SpriteAnim& anim, float x, float y, bool flipX,
              const C2D_ImageTint* tint, float angle, u8 brightness)
{
	const auto& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = image(step.rect);
	const bool shaded = !tint && brightness < 255;
	C2D_ImageTint shade;
	if (shaded)
	{
		C2D_PlainImageTint(&shade, C2D_Color32(brightness, brightness, brightness, 255), 1.0f);
		C2D_SetTintMode(C2D_TintMult);
		tint = &shade;
	}
	if (angle != 0.0f)
	{
		// The atlas trims transparent borders. Rotate their offset with the sprite.
		const float dx = step.centerX2 * 0.5f;
		const float dy = step.centerY2 * 0.5f;
		const float c = cosf(angle), s = sinf(angle);
		C2D_DrawImageAtRotated(sprite, roundf(x + dx * c - dy * s), roundf(y + dx * s + dy * c),
		                       0.0f, angle, tint);
	}
	else
	{
		const float sx = flipX ? -1.0f : 1.0f;
		C2D_DrawImageAt(sprite, roundf(x) + (step.centerX2 * sx - sprite.subtex->width) * 0.5f,
		                roundf(y) + (step.centerY2 - sprite.subtex->height) * 0.5f,
		                0.0f, tint, sx, 1.0f);
	}
	if (shaded)
		C2D_SetTintMode(C2D_TintSolid);
}

void drawClipClipped(const DesertEnemyStep& step, float x, float y, bool flipX,
                     float maxBottom, const C2D_ImageTint* tint)
{
	if (step.rect < 0)
		return;
	C2D_Image sprite = image(step.rect);
	Tex3DS_SubTexture subtex = *sprite.subtex;
	const float sx = flipX ? -1.0f : 1.0f;
	const float drawX = roundf(x) + (step.centerX2 * sx - subtex.width) * 0.5f;
	const float drawY = roundf(y) + (step.centerY2 - subtex.height) * 0.5f;
	if (drawY >= maxBottom)
		return;
	if (drawY + subtex.height > maxBottom)
	{
		const u16 visibleH = (u16)(maxBottom - drawY);
		if (visibleH == 0)
			return;
		const float ratio = (float)visibleH / (float)subtex.height;
		subtex.bottom = subtex.top + (subtex.bottom - subtex.top) * ratio;
		subtex.height = visibleH;
		sprite.subtex = &subtex;
	}
	C2D_DrawImageAt(sprite, drawX, drawY, 0.0f, tint, sx, 1.0f);
}

void drawRect(int rect, float x, float y, bool flipX, const C2D_ImageTint* tint, float angle)
{
	if (rect < 0)
		return;
	const C2D_Image sprite = image(rect);
	const bool shaded = !tint && s_terrainBrightness < 255;
	const C2D_ImageTint* activeTint = shaded ? &s_terrainTint : tint;
	if (shaded)
		C2D_SetTintMode(C2D_TintMult);
	if (angle != 0.0f)
		C2D_DrawImageAtRotated(sprite, roundf(x), roundf(y), 0.0f, angle, activeTint);
	else
	{
		const float sx = flipX ? -1.0f : 1.0f;
		C2D_DrawImageAt(sprite, roundf(x) - sprite.subtex->width * 0.5f,
		                roundf(y) - sprite.subtex->height * 0.5f, 0.0f, activeTint, sx, 1.0f);
	}
	if (shaded)
		C2D_SetTintMode(C2D_TintSolid);
}

void smoke(float x, float y, bool flip)
{
	if (s_smoke >= 0 && enemyNearView(x, y, 24.0f))
		vfxSpawn(s_smoke, x, y, 0.0f, -10.0f, flip, vfxAnimLength(s_smoke));
}

void smallSmoke(float x, float y)
{
	if (s_smallSmoke >= 0 && enemyNearView(x, y, 24.0f))
		vfxSpawn(s_smallSmoke, x, y, 0.0f, 0.0f, false, vfxAnimLength(s_smallSmoke));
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

void markStormerSpawned(int spawnIndex)
{
	if (spawnIndex >= 0 && spawnIndex < 2)
		s_stormerSpawned[spawnIndex] = true;
}

} }
