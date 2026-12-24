#include <math.h>

#include "collectibles.h"
#include "enemy_catalog.h"
#include "enemy_system.h"
#include "lighting.h"
#include "space_enemies.h"
#include "space_enemy_internal.h"
#include "space_enemy_spawns.h"
#include "space_hogan_flame.h"
#include "space_lights.h"
#include "space_sprite_lighting.h"
#include "water_lit_sprite.h"

namespace space::enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(spaceEnemySpawns) / sizeof(*spaceEnemySpawns);
static_assert(MARKER_COUNT == 102 && MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Invalid Space spawn count");

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(*rects)];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];
ShotDef s_shots[SHOT_KIND_COUNT];
int s_checkpoint;
int s_smoke = -1;
int s_smallSmoke = -1;
unsigned s_tick;
float s_enemyFlameVolume;
bool s_heartSpawned, s_etankSpawned;

bool spawnsEnabled()
{
	return s_checkpoint != SPACE_FINAL_ENEMY_CHECKPOINT;
}

const SpaceEnemyLighting* enemyLighting(EnemyType type)
{
	for (const auto& profile : spaceEnemyLighting)
		if (profile.type == type)
			return &profile;
	return nullptr;
}

lighting::BeamColor enemyLightAt(const Enemy& e, const SpaceEnemyLighting& profile,
                                 float x, float y, unsigned mask)
{
	auto color = lighting::waterBeamColor(x, y, mask);
	// The local lamps on the roller, Dejira and Hoganmer follow their sprite flips.
	const bool mirror = e.dir > 0 && (e.type == ENEMY_SPIKE_ROLLER || e.type == ENEMY_DEJIRA ||
	                                  e.type == ENEMY_HOGANMER);
	for (int i = 0; i < profile.count; ++i)
		addSpriteLight(color, spaceEnemySpriteLights[profile.start + i], x - e.x, y - e.y, mask, mirror);
	return color;
}

void drawDefault(const Enemy& e, const EnemyDrawCtx& ctx, bool flip)
{
	introEnemy::drawIntroAnimation(ctx.images, e.anim, ctx.x, ctx.y, flip, ctx.tint);
}

bool drawWithSpaceLighting(const Enemy& e, const EnemyDrawCtx& ctx)
{
	if (!lighting::waterLightsActive() || ctx.tint)
		return false;
	if (e.type == ENEMY_SPIKE_ROLLER)
	{
		const int clip = e.flag ? SPACE_ROLLER_TURN : (e.flag2 ? SPACE_ROLLER_BOUNCE : SPACE_ROLLER_WALK);
		const SpriteAnim pose = { clip, e.anim.frame, 0 };
		drawEnemyClip(e, ctx, pose, ctx.x, ctx.y - 28.0f, e.dir > 0);
		return true;
	}
	if (e.type == ENEMY_JAMMINGER)
	{
		const SpriteAnim body = { SPACE_JAMMINGER_IDLE, e.anim.frame, 0 };
		const SpriteAnim prop = { SPACE_JAMMINGER_PROP, e.anim2.frame, 0 };
		drawEnemyClip(e, ctx, body, ctx.x, ctx.y - 1.0f);
		drawEnemyClip(e, ctx, prop, ctx.x, ctx.y - 16.0f);
		return true;
	}
	if (e.type == ENEMY_DEJIRA || e.type == ENEMY_SPIKY_BOUNCE || e.type == ENEMY_EXPLODING_PLATFORM)
		return false; // These draw their individual sprites with drawEnemyClip.
	const auto* profile = enemyLighting(e.type);
	if (!profile)
		return false;
	const auto body = enemyHurtBox(e);
	lighting::BeamColor color{};
	for (float dx : { -0.6f, 0.6f })
		for (float dy : { -0.6f, 0.6f })
		{
			const auto sample = enemyLightAt(e, *profile, body.x + body.halfW * dx,
			                                 body.y + body.halfH * dy, profile->mask);
			for (int i = 0; i < 3; ++i)
				color.rgb[i] += sample.rgb[i] * 0.25f;
		}
	C2D_ImageTint tint;
	C2D_PlainImageTint(&tint, spriteLightTint(color, ambientGain()), 1.0f);
	EnemyDrawCtx lit = ctx;
	lit.tint = &tint;
	const auto& def = enemyDef(e);
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	if (def.draw)
		def.draw(e, lit);
	else
		drawDefault(e, lit, !def.fixedFacing && e.dir > 0);
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
	return true;
}

const StageEnemySet SET = {
	.spawns = spaceEnemySpawns,
	.count = MARKER_COUNT,
	.defs = s_defs,
	.damage = [](int damage) { return damage < 3 ? 3 : damage; },
	.drawDefault = drawDefault,
	.spawnsEnabled = spawnsEnabled,
	.shots = s_shots,
	.armorFirst = true,
	.hitFlashBlend = 0.6f,
	.trainWeaponHits = true,
	.drawOverride = drawWithSpaceLighting,
};

void bindDefs()
{
	s_defs[ENEMY_RIDE_ARMOR_SPACE] = &RIDE_ARMOR_SPACE_DEF;
	s_defs[ENEMY_TURN_CANNON] = &desert::enemies::TURN_CANNON_DEF;
	s_defs[ENEMY_HOGANMER] = &fireEnemy::HOGAN_DEF;
	s_defs[ENEMY_WALL_CANNON] = &fireEnemy::CANNON_DEF;
	s_defs[ENEMY_GROUND_CANNON] = &swamp::enemies::CANNON_DEF;
	s_defs[ENEMY_SPIKY_BOUNCE] = &SPIKY_BOUNCE_DEF;
	s_defs[ENEMY_SPIKE_ROLLER] = &desert::enemies::SPIKE_ROLLER_DEF;
	s_defs[ENEMY_JAMMINGER] = &air::enemies::JAMMINGER_DEF;
	s_defs[ENEMY_DEJIRA] = &DEJIRA_DEF;
	s_defs[ENEMY_PUSHER] = &introEnemy::PUSHER_DEF;
	s_defs[ENEMY_EXPLODING_PLATFORM] = &EXPLODING_PLATFORM_DEF;

	desert::enemies::setShotDefs(s_shots);
	swamp::enemies::setShotDefs(s_shots);
	s_shots[SHOT_WALL_CANNON] = fireEnemy::metallShotDef();
}

void spawnTank(CollectibleKind kind, float x, float y, bool& spawned)
{
	if (!spawned && enemyNearView(x, y, ENEMY_SPAWN_MARGIN))
	{
		collectiblesSpawn(kind, MAV_SPACE, x, y);
		spawned = true;
	}
}

} // namespace

bool load()
{
	if (!texLoad("romfs:/space_enemies.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(rects) / sizeof(*rects); ++i)
	{
		const ArtRect& r = rects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
	}
	s_smoke = vfxFindAnim("dashSmoke");
	s_smallSmoke = vfxFindAnim("smallSmoke");
	bindDefs();
	return true;
}

void exit()
{
	if (enemySystemSet() == &SET)
	{
		enemyPlayFlameLoop(0.0f);
		enemySystemUnbind();
	}
	clearPlatformSolids();
	rideReset();
	spaceArmorShotsReset();
	if (s_texture.data)
	{
		C3D_TexDelete(&s_texture);
		s_texture.data = nullptr;
	}
}

void reset(int checkpoint)
{
	enemySystemBind(SET, false);
	clearPlatformSolids();
	rideReset();
	s_enemyFlameVolume = 0.0f;
	enemyPlayFlameLoop(0.0f);
	spaceArmorShotsReset();
	fireEnemy::hoganFlamesReset(SPACE_HOGAN_FLAME);
	s_checkpoint = checkpoint;
	s_tick = 0;
	s_heartSpawned = gameStateHasHeart(MAV_SPACE);
	s_etankSpawned = gameStateHasEtank(MAV_SPACE);
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	if (player->hp <= 0)
	{
		s_enemyFlameVolume = 0.0f;
		return;
	}
	if (spawnsEnabled())
	{
		spawnTank(COLLECTIBLE_HEART, SPACE_HEART_X, SPACE_HEART_Y, s_heartSpawned);
		spawnTank(COLLECTIBLE_ETANK, SPACE_ETANK_X, SPACE_ETANK_Y, s_etankSpawned);
	}
	++s_tick;
	s_enemyFlameVolume = enemySystemUpdate(*player, dt);
	fireEnemy::hoganFlamesUpdate(dt);
	spaceArmorShotsUpdate(dt);
}

void damagePlayer(Player* player)
{
	if (rideBoarded())
	{
		rideDamage(*player);
		return;
	}
	enemySystemDamagePlayer(player);
}

void overrideInput(PlayerInput& input, const Player& player)
{
	rideCaptureInput(input, player);
}

void postPlayer(Player& player)
{
	syncPlatformSolids();
	rideUpdate(player);
	// Both sources use fireLoop.wav, so resolve them before updating the shared voice.
	const float volume = rideJetSoundActive() ? 1.0f : s_enemyFlameVolume;
	enemyPlayFlameLoop(player.hp > 0 ? volume : 0.0f);
}

void submitLights()
{
	if (!lighting::waterLightsActive() || enemySystemSet() != &SET)
		return;
	for (const Enemy& enemy : enemyPool)
	{
		EnemyHurtBox flame;
		if (!enemy.active || enemy.hp <= 0 || enemy.type != ENEMY_HOGANMER ||
		    !fireEnemy::HOGAN_DEF.flameBox(enemy, flame) ||
		    !enemyNearView(flame.x, flame.y, SPACE_HOGAN_FLAME_RADIUS))
			continue;
		// Godot moves fireGlowLight with FireDamage's collision shape.
		lighting::addWaterLight(flame.x, flame.y, SPACE_HOGAN_FLAME_RADIUS, SPACE_HOGAN_FLAME_RADIUS,
		                        0.0f, SPACE_HOGAN_FLAME_RGB, SPACE_HOGAN_FLAME_MASK,
		                        spaceLightSamples[SPACE_HOGAN_FLAME_GRADIENT],
		                        SPACE_LIGHT_GRADIENT_SIZE, SPACE_LIGHT_GRADIENT_SIZE);
	}
	rideSubmitLights();
}

void draw(const C2D_Image* gameplayImages, float ox, float oy)
{
	enemySystemDraw(gameplayImages, ox, oy, s_tick);
	spaceArmorShotsDraw(ox, oy);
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

C2D_Image clipFrame(const SpriteAnim& anim, float x, float y, bool flipX, C2D_DrawParams& params)
{
	const ArtStep& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0)
		return {};
	const C2D_Image sprite = image(step.rect);
	const float sx = flipX ? -1.0f : 1.0f;
	params = { { roundf(x) + (step.centerX2 * sx - sprite.subtex->width) * 0.5f,
	             roundf(y) + (step.centerY2 - sprite.subtex->height) * 0.5f,
	             sx * sprite.subtex->width, float(sprite.subtex->height) }, {}, 0.0f, 0.0f };
	return sprite;
}

void drawClip(const SpriteAnim& anim, float x, float y, bool flipX,
              const C2D_ImageTint* tint, float alpha)
{
	C2D_DrawParams params;
	const C2D_Image sprite = clipFrame(anim, x, y, flipX, params);
	if (!sprite.subtex)
		return;
	C2D_ImageTint fade;
	if (!tint && alpha < 0.99f)
	{
		C2D_AlphaImageTint(&fade, alpha);
		tint = &fade;
	}
	C2D_DrawImage(sprite, &params, tint);
}

void drawEnemyClip(const Enemy& e, const EnemyDrawCtx& ctx, const SpriteAnim& anim,
                   float x, float y, bool flipX, float alpha, unsigned mask)
{
	const auto* profile = enemyLighting(e.type);
	if (!lighting::waterLightsActive() || ctx.tint || !profile)
	{
		drawClip(anim, x, y, flipX, ctx.tint, alpha);
		return;
	}
	C2D_DrawParams params;
	const C2D_Image sprite = clipFrame(anim, x, y, flipX, params);
	if (!sprite.subtex)
		return;
	const float ambient = ambientGain();
	const unsigned receiver = mask ? mask : profile->mask;
	const u8 opacity = static_cast<u8>(alpha * 255.0f + 0.5f);
	lighting::beginWaterScaledTint();
	C2D_SetTintMode(C2D_TintMult);
	waterstage::drawLitSprite<4>(sprite, params, [&](float sx, float sy) {
		return spriteLightTint(enemyLightAt(e, *profile, sx - ctx.ox, sy - ctx.oy, receiver), ambient, opacity);
	});
	lighting::endWaterScaledTint();
	C2D_SetTintMode(C2D_TintSolid);
}

void spawnSmoke(float x, float y, bool flip)
{
	if (s_smoke >= 0 && enemyNearView(x, y, 24.0f))
		vfxSpawn(s_smoke, x, y, 0.0f, -10.0f, flip, vfxAnimLength(s_smoke));
}

void spawnSmallSmoke(float x, float y)
{
	if (s_smallSmoke >= 0 && enemyNearView(x, y, 24.0f))
		vfxSpawn(s_smallSmoke, x, y, 0.0f, 0.0f, false, vfxAnimLength(s_smallSmoke));
}

}
