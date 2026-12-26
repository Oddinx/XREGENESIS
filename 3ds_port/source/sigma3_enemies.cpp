#include <algorithm>
#include <cmath>
#include <math.h>

#include "camera.h"
#include "enemy_catalog.h"
#include "enemy_system.h"
#include "gameplay_anims.h"
#include "lighting.h"
#include "sigma3_art.h"
#include "sigma3_enemies.h"
#include "sigma3_enemy_internal.h"
#include "sigma3_enemy_spawns.h"
#include "sigma3_internal.h"
#include "sigma3_lights.h"
#include "sigma3_progression.h"
#include "stage.h"
#include "tex_loader.h"
#include "vfx.h"
#include "water_enemies.h"
#include "water_enemy_internal.h"
#include "water_enemy_lights.h"
#include "water_lit_sprite.h"

namespace sigma3 { namespace enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(sigma3EnemySpawns) / sizeof(*sigma3EnemySpawns);
static_assert(MARKER_COUNT == 48 && MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Invalid Sigma 3 spawn count");

constexpr float HUNTER_SHOT_RADIUS = 3.0f;
constexpr int HUNTER_SHOT_DAMAGE = 3;
constexpr int CITY_STORMER_MISSILE_DAMAGE = 3;
constexpr int CITY_STORMER_SHOT_DELAY = 72;
constexpr float CITY_STORMER_SPAWN_HEIGHT = 384.0f;
constexpr float BUBBLE_ALPHA = 166.0f / 255.0f;

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(*rects)];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];
ShotDef s_shots[SHOT_KIND_COUNT];
int s_checkpoint;
unsigned s_tick;

bool spawnsEnabled()
{
	return s_checkpoint != SIGMA3_FINAL_CHECKPOINT;
}

void drawDefault(const Enemy& e, const EnemyDrawCtx& ctx, bool flip)
{
	introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
}

void accelerateShot(Shot& shot, float dt)
{
	shot.vx += (shot.targetVx - shot.vx) * 0.8f;
	shot.vy += (shot.targetVy - shot.vy) * 0.8f;
	shot.x += shot.vx * dt;
	shot.y += shot.vy * dt;
}

void updateHunterShot(Shot& shot, float dt)
{
	if (animAdvance(shot.anim, gameplayAnims, gameplaySteps))
	{
		shot.active = false;
		return;
	}
	if (shot.anim.id == HUNTER_SHOT)
		accelerateShot(shot, dt);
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

void updateMissile(Shot& shot, float dt)
{
	if (animAdvance(shot.anim, gameplayAnims, gameplaySteps))
	{
		expireMissile(shot);
		shot.active = false;
		return;
	}
	accelerateShot(shot, dt);
	const bool vertical = shot.targetVy != 0.0f;
	const float halfW = vertical ? 2.0f : 9.0f;
	const float halfH = vertical ? 9.0f : 2.0f;
	if (stageBoxSolid(shot.x - halfW, shot.y - halfH, shot.x + halfW, shot.y + halfH))
	{
		explodeMissile(shot);
		shot.active = false;
	}
}

void touchMissile(Shot& shot, Player* player)
{
	const bool vertical = shot.targetVy != 0.0f;
	const EnemyHurtBox box = { shot.x, shot.y, vertical ? 2.0f : 9.0f, vertical ? 9.0f : 2.0f };
	if (!enemyOverlapsPlayer(box, *player))
		return;
	playerDamage(player, CITY_STORMER_MISSILE_DAMAGE, shot.x);
	explodeMissile(shot);
	shot.active = false;
}

void drawMissile(const Shot& shot, const C2D_Image* images, float ox, float oy)
{
	if (!enemyNearView(shot.x, shot.y, 16.0f))
		return;
	const GameplayStep& step = gameplaySteps[gameplayAnims[shot.anim.id].start + shot.anim.frame];
	if (step.rect < 0)
		return;
	const float angle = shot.targetVy > 0.0f ? -1.5707963f : shot.targetVy < 0.0f ? 1.5707963f : 0.0f;
	C2D_DrawImageAtRotated(images[step.rect], roundf(shot.x + ox), roundf(shot.y + oy), 0.0f, angle);
}

// Adapter for introEnemy::CITY_STORMER_DEF so run/range checks read sigma3EnemySpawns instead of introEnemySpawns.
void fireCarrierMissile(float x, float y, float targetVx, float targetVy)
{
	enemyShotSpawn({ true, SHOT_CITY_STORMER_MISSILE, false, x, y, 0.0f, 0.0f,
	                 targetVx, targetVy, 90, { CITY_STORMER_MISSILE, 0, 0 } });
}

bool stormerInRange(const Enemy& enemy)
{
	const EnemySpawn& spawn = sigma3EnemySpawns[enemy.spawnIndex];
	return enemyNearView(enemy.x, enemy.y, ENEMY_DESPAWN_MARGIN) ||
	       enemyNearView(spawn.x, enemy.y, ENEMY_DESPAWN_MARGIN) ||
	       (!enemy.grounded && enemy.x >= cameraLeft() - ENEMY_DESPAWN_MARGIN &&
	        enemy.x <= cameraRight() + ENEMY_DESPAWN_MARGIN &&
	        enemy.y >= cameraTop() - CITY_STORMER_SPAWN_HEIGHT && enemy.y <= cameraBottom());
}

void updateStormer(Enemy& enemy, const Player&, float dt)
{
	animAdvance(enemy.anim2, gameplayAnims, gameplaySteps);
	if (!enemy.grounded)
	{
		const int rayY = static_cast<int>(floorf(enemy.y)) + 46;
		if (stageColumnSolid(static_cast<int>(floorf(enemy.x)), rayY, rayY + 27))
		{
			enemy.grounded = true;
			enemy.vy = 0.0f;
			enemy.timer1 = CITY_STORMER_SHOT_DELAY;
			enemy.flag = true;
			enemy.scratch.stormer.hoverY = enemy.y;
		}
		else
			enemy.y += 180.0f * dt;
		animAdvance(enemy.anim, gameplayAnims, gameplaySteps);
		return;
	}
	if (enemy.scratch.stormer.missileTimer > 0 && --enemy.scratch.stormer.missileTimer == 0)
	{
		const float shift = static_cast<float>(enemy.scratch.stormer.missileShift);
		fireCarrierMissile(enemy.x - 110.0f + shift, enemy.y - 200.0f, 0.0f, 180.0f);
		fireCarrierMissile(enemy.x -  50.0f + shift, enemy.y - 225.0f, 0.0f, 180.0f);
		fireCarrierMissile(enemy.x - 180.0f + shift, enemy.y - 175.0f, 0.0f, 180.0f);
		fireCarrierMissile(enemy.x - 240.0f + shift, enemy.y - 150.0f, 0.0f, 180.0f);
		enemy.scratch.stormer.missileShift = 20 - enemy.scratch.stormer.missileShift;
	}
	const EnemySpawn& spawn = sigma3EnemySpawns[enemy.spawnIndex];
	if (enemy.timer2 != 0)
	{
		enemy.vx += (enemy.timer2 * 80.0f - enemy.vx) * 0.1f;
		enemy.x += enemy.vx * dt;
		if (enemy.x <= spawn.x - 240.0f)
			enemy.timer2 = 1;
		else if (enemy.timer2 == 1 && enemy.x >= spawn.x)
		{
			enemy.x = spawn.x;
			enemy.vx = 0.0f;
			enemy.timer2 = 0;
			enemy.timer1 = CITY_STORMER_SHOT_DELAY;
		}
		animAdvance(enemy.anim, gameplayAnims, gameplaySteps);
		return;
	}
	if (enemy.anim.id == CITY_STORMER_IDLE)
	{
		if (enemy.flag && enemy.y <= enemy.scratch.stormer.hoverY - 15.0f)
		{
			enemy.flag = false;
			enemy.vy = 0.0f;
		}
		else if (!enemy.flag && enemy.y >= enemy.scratch.stormer.hoverY)
		{
			enemy.flag = true;
			enemy.vy = 0.0f;
		}
		const float nextSpeed = enemy.flag ? -20.0f : 20.0f;
		enemy.vy += (nextSpeed - enemy.vy) * 0.1f;
		enemy.y += enemy.vy * dt;
		animAdvance(enemy.anim, gameplayAnims, gameplaySteps);
		if (--enemy.timer1 != 0)
			return;
		enemy.vy = 0.0f;
		if (enemy.scratch.stormer.volleyCount == 6)
		{
			enemy.scratch.stormer.volleyCount = 0;
			enemy.timer2 = -1;
		}
		else
		{
			enemy.scratch.stormer.upBursts = 0;
			animPlay(enemy.anim, enemy.scratch.stormer.volleyCount % 2 == 0
			                     ? CITY_STORMER_LOW_SHOT : CITY_STORMER_UP_SHOT);
		}
		return;
	}
	const int attack = enemy.anim.id;
	const int prevFrame = enemy.anim.frame;
	animAdvance(enemy.anim, gameplayAnims, gameplaySteps);
	if (prevFrame == enemy.anim.frame)
		return;
	if (attack == CITY_STORMER_UP_SHOT)
	{
		if (enemy.anim.frame == 3)
		{
			fireCarrierMissile(enemy.x - 20.0f, enemy.y - 29.0f, 0.0f, -180.0f);
			fireCarrierMissile(enemy.x + 32.0f, enemy.y - 29.0f, 0.0f, -180.0f);
			++enemy.scratch.stormer.upBursts;
		}
		else if (enemy.anim.frame == 5)
		{
			if (enemy.scratch.stormer.upBursts == 2)
			{
				enemy.scratch.stormer.missileTimer = 24;
				++enemy.scratch.stormer.volleyCount;
				enemy.timer1 = CITY_STORMER_SHOT_DELAY;
				animPlay(enemy.anim, CITY_STORMER_IDLE);
			}
			else
			{
				enemy.anim.frame = 2;
				enemy.anim.ticks = 0;
			}
		}
	}
	else if (enemy.anim.frame == 2)
	{
		const float y = enemy.y + (attack == CITY_STORMER_LOW_SHOT ? 40.0f : -11.0f);
		fireCarrierMissile(enemy.x - 40.0f, y, -180.0f, 0.0f);
	}
	else if (enemy.anim.frame == 4)
	{
		if (attack == CITY_STORMER_LOW_SHOT)
			animPlay(enemy.anim, CITY_STORMER_HIGH_SHOT);
		else
		{
			++enemy.scratch.stormer.volleyCount;
			enemy.timer1 = CITY_STORMER_SHOT_DELAY;
			animPlay(enemy.anim, CITY_STORMER_IDLE);
		}
	}
}

// Initialized in bindDefs() at stage load time to avoid static initialization order fiasco
// against water::enemies::JELLY_FISH_DEF and introEnemy::CITY_STORMER_DEF.
EnemyDef s_cityStormerDef;
EnemyDef s_jellyFishDef;

void addLocalLight(lighting::BeamColor& tint, const water::enemies::EnemyLight& light, float dx, float dy)
{
	constexpr int size = water::enemies::ENEMY_LIGHT_GRADIENT_SIZE;
	const float scale = size * 0.5f / light.radius;
	const float u = size * 0.5f + dx * scale, v = size * 0.5f + dy * scale;
	if (u < 0.0f || u >= size || v < 0.0f || v >= size)
		return;
	const float strength = light.gradient[static_cast<int>(v) * size + static_cast<int>(u)] / 255.0f;
	for (int c = 0; c < 3; ++c)
		tint.rgb[c] += light.rgb[c] * strength;
}

void drawJellyFish(const Enemy& e, const EnemyDrawCtx& c)
{
	if (!lighting::waterLightsActive() || c.tint)
	{
		water::enemies::drawClip(e.anim, c.x, c.y, false, c.tint);
		return;
	}
	C2D_DrawParams params;
	const C2D_Image sprite = water::enemies::clipFrame(e.anim, c.x, c.y, false, params);
	if (!sprite.subtex)
		return;
	using namespace water::enemies;
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	waterstage::drawLitSprite<4>(sprite, params, [&](float sx, float sy) {
		const float wx = sx - c.ox, wy = sy - c.oy;
		const float dx = wx - e.x, dy = wy - e.y;
		auto tint = lighting::waterBeamColor(wx, wy, jellySpriteMask);
		addLocalLight(tint, jellySelfLight, dx - jellySelfLight.x, dy - jellySelfLight.y);
		addLocalLight(tint, jellyGlowLight, dx - jellyGlowLight.x, dy - jellyGlowLight.y);
		const float ambient = sigma3::ambientGain() - sigma3::darknessAt(wx, wy, jellySpriteMask);
		return sigma3::scaledLightTint(ambient + tint.rgb[0], ambient + tint.rgb[1], ambient + tint.rgb[2]);
	});
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

void drawLitClam(const Enemy& e, const EnemyDrawCtx& c)
{
	C2D_DrawParams params;
	const C2D_Image sprite = water::enemies::clipFrame(e.anim, c.x + 31.0f * e.dir, c.y - 21.0f, e.dir < 0, params);
	if (!sprite.subtex)
		return;
	using namespace water::enemies;
	// clam.tscn + enemy_base.gd: SelfLight (0.10 + 0.40), GlowLight (2.0 + 0.40), GlowLight2 (2.0).
	static constexpr EnemyLight CLAM_SELF = {
		14.0f, -8.0f, 35.2f, { 0.50f, 0.50f, 0.50f }, 2u, enemyLightGradient0
	};
	static constexpr EnemyLight CLAM_GLOW1 = {
		14.0f, -11.0f, 6.4f, { 0.983624f * 2.4f, 0.0f, 0.305629f * 2.4f }, 6u, enemyLightGradient0
	};
	static constexpr EnemyLight CLAM_GLOW2 = {
		14.0f, -3.0f, 6.4f, { 0.983624f * 2.0f, 0.0f, 0.305629f * 2.0f }, 6u, enemyLightGradient0
	};
	const float sx = e.dir < 0 ? -1.0f : 1.0f;
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	waterstage::drawLitSprite<4>(sprite, params, [&](float px, float py) {
		const float wx = px - c.ox, wy = py - c.oy;
		const float dx = wx - e.x, dy = wy - e.y;
		auto tint = lighting::waterBeamColor(wx, wy, 2u);
		addLocalLight(tint, CLAM_SELF, dx - CLAM_SELF.x * sx, dy - CLAM_SELF.y);
		addLocalLight(tint, CLAM_GLOW1, dx - CLAM_GLOW1.x * sx, dy - CLAM_GLOW1.y);
		addLocalLight(tint, CLAM_GLOW2, dx - CLAM_GLOW2.x * sx, dy - CLAM_GLOW2.y);
		const float ambient = sigma3::ambientGain() - sigma3::darknessAt(wx, wy, 2u);
		return sigma3::scaledLightTint(ambient + tint.rgb[0], ambient + tint.rgb[1], ambient + tint.rgb[2]);
	});
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

bool drawDarkLitEnemy(const Enemy& e, const EnemyDrawCtx& ctx)
{
	if (!lighting::waterLightsActive() || ctx.tint)
		return false;
	if (e.type == ENEMY_CLAM)
	{
		drawLitClam(e, ctx);
		return true;
	}
	if (e.type != ENEMY_PROP_FISH)
		return false;

	const float dark = sigma3::darknessAt(e.x, e.y, 2u);
	const auto beam = lighting::waterBeamColor(e.x, e.y, 2u);
	if (dark <= 0.0f && !beam.visible())
		return false;
	const float base = sigma3::ambientGain() - dark + (0.02f + SIGMA3_AMBIENT_ENERGY);
	C2D_ImageTint lit;
	C2D_PlainImageTint(&lit, sigma3::scaledLightTint(base + beam.rgb[0], base + beam.rgb[1],
	                                                 base + beam.rgb[2]), 1.0f);
	EnemyDrawCtx litCtx = ctx;
	litCtx.tint = &lit;
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	s_defs[e.type]->draw(e, litCtx);
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
	return true;
}

const StageEnemySet SET = {
	.spawns = sigma3EnemySpawns,
	.count = MARKER_COUNT,
	.defs = s_defs,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; },
	.drawDefault = drawDefault,
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.armorFirst = true,
	.hitFlashBlend = 0.6f,
	.trainWeaponHits = true,
	.drawOverride = drawDarkLitEnemy,
};

void bindDefs()
{
	s_cityStormerDef = introEnemy::CITY_STORMER_DEF;
	s_cityStormerDef.update = updateStormer;
	s_cityStormerDef.stayInRange = stormerInRange;

	// Avoid Water Stage's dark-cave ambient lookup when drawing Jellyfish in Sigma 3.
	s_jellyFishDef = water::enemies::JELLY_FISH_DEF;
	s_jellyFishDef.draw = drawJellyFish;

	s_defs[ENEMY_HOPPER_SR] = &swamp::enemies::HOPPER_DEF;
	s_defs[ENEMY_SMASHER] = &introEnemy::SMASHER_DEF;
	s_defs[ENEMY_WALL_CANNON] = &fireEnemy::CANNON_DEF;
	s_defs[ENEMY_HEAD_BANGER] = &train::enemies::HEAD_BANGER_DEF;
	s_defs[ENEMY_PROP_FISH] = &water::enemies::PROP_FISH_DEF;
	s_defs[ENEMY_CLAM] = &water::enemies::CLAM_DEF;
	s_defs[ENEMY_JELLY_FISH] = &s_jellyFishDef;
	s_defs[ENEMY_PHUNTER] = &introEnemy::PHUNTER_DEF;
	s_defs[ENEMY_TELLY] = &introEnemy::TELLY_DEF;
	s_defs[ENEMY_BATTON_BONE] = &swamp::enemies::BAT_DEF;
	s_defs[ENEMY_BREAKING_EARTH] = &BREAKING_EARTH_DEF;
	s_defs[ENEMY_CITY_STORMER] = &s_cityStormerDef;

	swamp::enemies::setShotDefs(s_shots);
	s_shots[SHOT_WALL_CANNON] = fireEnemy::metallShotDef();
	s_shots[SHOT_TRAIN_CANNON_BALL] = train::enemies::CANNON_BALL_DEF;
	s_shots[SHOT_WATER_CLAM] = water::enemies::CLAM_SHOT_DEF;
	s_shots[SHOT_HUNTER] = { ENEMY_SPAWN_MARGIN, updateHunterShot, touchHunterShot, drawHunterShot, nullptr };
	s_shots[SHOT_CITY_STORMER_MISSILE] = { 272.0f, updateMissile, touchMissile, drawMissile, expireMissile };
}

void drawPropFishBubbles(float ox, float oy)
{
	const int frameCount = sigma3Anims[SIGMA3_WATER_BUBBLE].count;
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
		const C2D_Image sprite = sigma3::animImage({ SIGMA3_WATER_BUBBLE, frame, 0 });
		if (sprite.subtex)
			C2D_DrawImageAtRotated(sprite, std::round(bubble->x + ox), std::round(bubble->y + oy),
			                       0.0f, 0.0f, &tint, animation.scale, animation.scale);
	}
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/sigma3_enemies.t3x", s_texture, TextureMemory::Ram))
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
	resetEarthState();
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

void reset(int checkpoint)
{
	enemySystemBind(SET, false);
	resetEarthState();
	s_checkpoint = checkpoint;
	s_tick = 0;
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	++s_tick;
	enemySystemUpdate(*player, dt);
	syncEarthSolids();
}

void damagePlayer(Player* player)
{
	enemySystemDamagePlayer(player);
}

void submitLights()
{
	if (!lighting::waterLightsActive() || enemySystemSet() != &SET)
		return;
	// Reuse Water Stage's JellyFish BackLight (mask 4, bright green) and WorldLight (mask 338, green).
	water::enemies::submitLights();

	constexpr float EARTH_BACK_RGB[3] = { 0.30f, 0.30f, 0.30f };
	constexpr float CLAM_WORLD_RGB[3] = { 0.45f, 0.45f, 0.45f };
	constexpr int gradSize = SIGMA3_LIGHT_GRADIENT_SIZE;
	for (const Enemy& e : enemyPool)
	{
		if (!e.active || e.hp <= 0)
			continue;
		if (e.type == ENEMY_BREAKING_EARTH && enemyNearView(e.x, e.y, 48.0f))
			lighting::addWaterLight(e.x, e.y, 48.0f, 48.0f, 0.0f, EARTH_BACK_RGB, 4u,
			                        sigma3LightSamples[0], gradSize, gradSize);
		else if (e.type == ENEMY_CLAM && enemyNearView(e.x, e.y, 40.0f))
			lighting::addWaterLight(e.x + 15.0f * (e.dir < 0 ? -1.0f : 1.0f), e.y - 8.0f,
			                        35.2f, 35.2f, 0.0f, CLAM_WORLD_RGB, 4u,
			                        sigma3LightSamples[0], gradSize, gradSize);
	}
}

void draw(const C2D_Image* gameplayImages, float ox, float oy)
{
	enemySystemDraw(gameplayImages, ox, oy, s_tick);
	drawPropFishBubbles(ox, oy);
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

void drawClip(const SpriteAnim& anim, float x, float y, const C2D_ImageTint* tint)
{
	const ArtStep& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0 || !s_texture.data)
		return;
	const C2D_Image sprite = image(step.rect);
	C2D_DrawImageAt(sprite, roundf(x + (step.centerX2 - sprite.subtex->width) * 0.5f),
	                roundf(y + (step.centerY2 - sprite.subtex->height) * 0.5f), 0.0f, tint);
}

} } // namespace sigma3::enemies
