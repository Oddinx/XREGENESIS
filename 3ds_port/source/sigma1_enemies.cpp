#include <algorithm>
#include <cmath>
#include <math.h>

#include "enemy_catalog.h"
#include "enemy_system.h"
#include "gameplay_anims.h"
#include "lighting.h"
#include "ride_armor.h"
#include "sigma1_art.h"
#include "sigma1_enemies.h"
#include "sigma1_enemy_internal.h"
#include "sigma1_enemy_spawns.h"
#include "sigma1_gimmicks.h"
#include "sigma1_internal.h"
#include "sigma1_lights.h"
#include "sigma1_progression.h"
#include "sigma1_stage.h"
#include "snow_enemies.h"
#include "tex_loader.h"
#include "weapons.h"

namespace sigma1::enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(sigma1EnemySpawns) / sizeof(*sigma1EnemySpawns);
static_assert(MARKER_COUNT == 119 && MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Invalid Sigma 1 spawn count");

constexpr float HUNTER_SHOT_RADIUS = 3.0f;
constexpr int HUNTER_SHOT_DAMAGE = 3;
constexpr float BUBBLE_ALPHA = 166.0f / 255.0f;
constexpr float HOGAN_FLAME_RADIUS = 56.0f;
constexpr float HOGAN_FLAME_RGB[3] = { 0.95f, 0.45f, 0.15f };
constexpr float PLATFORM_JET_RADIUS = 36.0f;
constexpr float PLATFORM_JET_RGB[3] = { 0.50f, 0.72f, 1.00f };
constexpr unsigned DYNAMIC_LIGHT_MASK = 16u | 4u | 2u;

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(*rects)];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];
ShotDef s_shots[SHOT_KIND_COUNT];
int s_checkpoint;
unsigned s_tick;
float s_enemyFlameVolume;

bool spawnsEnabled()
{
	return s_checkpoint != 1;
}

bool spawnAllowed(const EnemySpawn& spawn)
{
	const int index = static_cast<int>(&spawn - sigma1EnemySpawns);
	return s_checkpoint != SIGMA1_FINAL_CHECKPOINT ||
	       (index != SIGMA1_SKIP_CP7_A && index != SIGMA1_SKIP_CP7_B);
}

void drawDefault(const Enemy& e, const EnemyDrawCtx& ctx, bool flip)
{
	introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
}

void updateHunterShot(Shot& shot, float dt)
{
	if (animAdvance(shot.anim, gameplayAnims, gameplaySteps))
	{
		shot.active = false;
		return;
	}
	if (shot.anim.id == HUNTER_SHOT)
	{
		shot.vx += (shot.targetVx - shot.vx) * 0.8f;
		shot.vy += (shot.targetVy - shot.vy) * 0.8f;
		shot.x += shot.vx * dt;
		shot.y += shot.vy * dt;
	}
}

void touchHunterShot(Shot& shot, Player* player)
{
	if (shot.anim.id == HUNTER_SHOT &&
	    enemyOverlapsPlayer({ shot.x, shot.y, HUNTER_SHOT_RADIUS, HUNTER_SHOT_RADIUS }, *player))
	{
		playerDamage(player, HUNTER_SHOT_DAMAGE, shot.x);
		animPlay(shot.anim, HUNTER_SHOT_HIT);
	}
}

void drawHunterShot(const Shot& shot, const C2D_Image* images, float ox, float oy)
{
	introEnemy::drawIntroAnimation(images, shot.anim, shot.x + ox, shot.y + oy, false, nullptr);
}

void damageStage(Player* player)
{
	sigma1::damagePlayer(player);
	sigma1::gimmicks::damagePlayer(player);
}

void punchStage(float left, float top, float right, float bottom, uint32_t* hits, int damage)
{
	static_assert(rideArmor::PUNCH_HIT_WORDS >= DESERT_SHOT_HIT_WORDS, "Sigma 1 punch mask is too small");
	const float x = (left + right) * 0.5f;
	const float y = (top + bottom) * 0.5f;
	for (;;)
	{
		BusterSweep sweep = {};
		sweep.fromX = sweep.toX = x;
		sweep.y = y;
		sweep.halfW = (right - left) * 0.5f;
		sweep.halfH = (bottom - top) * 0.5f;
		sweep.impactX = INFINITY;
		sweep.weapon = WEAPON_BUSTER;
		sweep.desertHits = hits;
		sigma1::gimmicks::trace(sweep);
		if (sweep.target == BUSTER_NO_TARGET)
			return;
		hits[sweep.index / 32] |= 1u << (sweep.index % 32);
		if (!sweep.armored)
			sigma1::gimmicks::hit(sweep.index, damage, WEAPON_BUSTER);
	}
}

const rideArmor::StageHooks RIDE_HOOKS = { sigma1::doorActive, damageStage, punchStage, nullptr };

const StageEnemySet SET = {
	.spawns = sigma1EnemySpawns,
	.count = MARKER_COUNT,
	.defs = s_defs,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; },
	.drawDefault = drawDefault,
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.armorFirst = true,
	.spawnAllowed = spawnAllowed,
	.hitFlashBlend = 0.6f,
	.trainWeaponHits = true,
};

void bindDefs()
{
	s_defs[ENEMY_HEAD_BANGER] = &train::enemies::HEAD_BANGER_DEF;
	s_defs[ENEMY_TURN_CANNON] = &desert::enemies::TURN_CANNON_DEF;
	s_defs[ENEMY_BIRDY] = &introEnemy::BIRDY_DEF;
	s_defs[ENEMY_JAMMINGER] = &air::enemies::JAMMINGER_DEF;
	s_defs[ENEMY_CANNON_DRIVER] = &swamp::enemies::DRIVER_DEF;
	s_defs[ENEMY_VICTOROID] = &water::enemies::VICTOROID_DEF;
	s_defs[ENEMY_TOMBORT] = &swamp::enemies::TOMBORT_DEF;
	s_defs[ENEMY_PHUNTER] = &introEnemy::PHUNTER_DEF;
	s_defs[ENEMY_HOGANMER] = &fireEnemy::HOGAN_DEF;
	s_defs[ENEMY_CATERKILLER] = &CATERKILLER_DEF;
	s_defs[ENEMY_PROP_FISH] = &water::enemies::PROP_FISH_DEF;
	s_defs[ENEMY_CLAM] = &water::enemies::CLAM_DEF;
	s_defs[ENEMY_EXPLODING_PLATFORM] = &EXPLODING_PLATFORM_DEF;
	s_defs[ENEMY_RIDE_ARMOR] = &snow::enemies::RIDE_ARMOR_DEF;

	desert::enemies::setShotDefs(s_shots);
	swamp::enemies::setShotDefs(s_shots);
	s_shots[SHOT_HUNTER] = { ENEMY_SPAWN_MARGIN, updateHunterShot, touchHunterShot, drawHunterShot, nullptr };
	s_shots[SHOT_TRAIN_CANNON_BALL] = train::enemies::CANNON_BALL_DEF;
	s_shots[SHOT_WATER_CLAM] = water::enemies::CLAM_SHOT_DEF;
	s_shots[SHOT_WATER_VICTOROID] = water::enemies::VICTOROID_SHOT_DEF;
	s_shots[SHOT_CATERKILLER] = CATERKILLER_SHOT_DEF;
}

void drawPropFishBubbles(float ox, float oy)
{
	const int frameCount = sigma1Anims[SIGMA1_WATER_BUBBLE].count;
	C2D_ImageTint tint;
	C2D_AlphaImageTint(&tint, BUBBLE_ALPHA);
	for (int i = 0; i < MAX_VFX; ++i)
	{
		const Vfx* bubble = vfxAt(i);
		if (!bubble || bubble->anim != VFX_PROP_FISH_BUBBLE || !enemyNearView(bubble->x, bubble->y, 8.0f))
			continue;
		const float progress = 1.0f - bubble->life / bubble->lifeTotal;
		const auto& animation = bubble->particleAnimation;
		const int frame = std::min(static_cast<int>(progress * animation.cycles * frameCount), frameCount - 1);
		const C2D_Image sprite = sigma1::animImage({ SIGMA1_WATER_BUBBLE, frame, 0 });
		if (sprite.subtex)
			C2D_DrawImageAtRotated(sprite, std::round(bubble->x + ox), std::round(bubble->y + oy),
			                       0.0f, 0.0f, &tint, animation.scale, animation.scale);
	}
}

} // namespace

bool isBound()
{
	return enemySystemSet() == &SET;
}

bool load()
{
	if (!texLoad("romfs:/sigma1_enemies.t3x", s_texture, TextureMemory::Ram))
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
	{
		enemyPlayFlameLoop(0.0f);
		enemySystemUnbind();
		rideArmor::bindStage(nullptr);
	}
	snow::enemies::rideReset();
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

void reset(int checkpoint)
{
	enemySystemBind(SET, false);
	rideArmor::bindStage(&RIDE_HOOKS);
	snow::enemies::rideReset();
	s_enemyFlameVolume = 0.0f;
	enemyPlayFlameLoop(0.0f);
	fireEnemy::hoganFlamesReset();
	s_checkpoint = checkpoint;
	s_tick = 0;
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	if (player->hp <= 0)
	{
		s_enemyFlameVolume = 0.0f;
		return;
	}
	++s_tick;
	s_enemyFlameVolume = enemySystemUpdate(*player, dt);
	fireEnemy::hoganFlamesUpdate(dt);
}

void damagePlayer(Player* player)
{
	if (snow::enemies::rideBoarded())
	{
		snow::enemies::rideDamage(*player);
		return;
	}
	enemySystemDamagePlayer(player);
}

void overrideInput(PlayerInput& input, const Player& player)
{
	snow::enemies::rideCaptureInput(input, player);
}

void postPlayer(Player& player)
{
	sigma1::gimmicks::refreshSolids();
	snow::enemies::rideUpdate(player);
	enemyPlayFlameLoop(player.hp > 0 ? s_enemyFlameVolume : 0.0f);
}

bool rideBoarded()
{
	return snow::enemies::rideBoarded();
}

bool rideHidesPlayer(const Player& player)
{
	return snow::enemies::rideHidesPlayer(player);
}

void rideDrawHud(float viewX, float viewY)
{
	snow::enemies::rideDrawHud(viewX, viewY);
}

void submitLights()
{
	if (!lighting::waterLightsActive() || enemySystemSet() != &SET)
		return;
	for (const Enemy& enemy : enemyPool)
	{
		if (!enemy.active || enemy.hp <= 0)
			continue;
		if (enemy.type == ENEMY_HOGANMER)
		{
			EnemyHurtBox flame;
			if (!fireEnemy::HOGAN_DEF.flameBox(enemy, flame) ||
			    !enemyNearView(flame.x, flame.y, HOGAN_FLAME_RADIUS))
				continue;
			lighting::addWaterLight(flame.x, flame.y, HOGAN_FLAME_RADIUS, HOGAN_FLAME_RADIUS,
			                        0.0f, HOGAN_FLAME_RGB, DYNAMIC_LIGHT_MASK,
			                        sigma1LightSamples[0],
			                        SIGMA1_LIGHT_GRADIENT_SIZE, SIGMA1_LIGHT_GRADIENT_SIZE);
		}
		else if (enemy.type == ENEMY_EXPLODING_PLATFORM && enemy.state != 2 &&
		         enemyNearView(enemy.x, enemy.y + 22.0f, PLATFORM_JET_RADIUS))
		{
			lighting::addWaterLight(enemy.x, enemy.y + 22.0f, PLATFORM_JET_RADIUS, PLATFORM_JET_RADIUS,
			                        0.0f, PLATFORM_JET_RGB, DYNAMIC_LIGHT_MASK,
			                        sigma1LightSamples[0],
			                        SIGMA1_LIGHT_GRADIENT_SIZE, SIGMA1_LIGHT_GRADIENT_SIZE);
		}
	}
}

void draw(const C2D_Image* gameplayImages, float ox, float oy)
{
	enemySystemDraw(gameplayImages, ox, oy, s_tick);
	drawPropFishBubbles(ox, oy);
}

void drawFlames(float ox, float oy)
{
	fireEnemy::hoganFlamesDraw(ox, oy);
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

void drawRect(int rect, float x, float y, bool flipX, const C2D_ImageTint* tint, float alpha)
{
	if (rect < 0)
		return;
	const C2D_Image sprite = image(rect);
	const float sx = flipX ? -1.0f : 1.0f;
	const C2D_DrawParams params = {
		{ roundf(x) - sprite.subtex->width * 0.5f, roundf(y) - sprite.subtex->height * 0.5f,
		  sx * sprite.subtex->width, float(sprite.subtex->height) },
		{}, 0.0f, 0.0f,
	};
	C2D_ImageTint fade;
	if (!tint && alpha < 0.99f)
	{
		C2D_AlphaImageTint(&fade, alpha);
		tint = &fade;
	}
	C2D_DrawImage(sprite, &params, tint);
}

void drawClip(const SpriteAnim& anim, float x, float y, bool flipX, const C2D_ImageTint* tint, float alpha)
{
	const ArtStep& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = image(step.rect);
	const float sx = flipX ? -1.0f : 1.0f;
	const C2D_DrawParams params = {
		{ roundf(x) + (step.centerX2 * sx - sprite.subtex->width) * 0.5f,
		  roundf(y) + (step.centerY2 - sprite.subtex->height) * 0.5f,
		  sx * sprite.subtex->width, float(sprite.subtex->height) },
		{}, 0.0f, 0.0f,
	};
	C2D_ImageTint fade;
	if (!tint && alpha < 0.99f)
	{
		C2D_AlphaImageTint(&fade, alpha);
		tint = &fade;
	}
	C2D_DrawImage(sprite, &params, tint);
}

} // namespace sigma1::enemies
