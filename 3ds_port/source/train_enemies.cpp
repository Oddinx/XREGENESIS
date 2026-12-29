#include <math.h>

#include "collectibles.h"
#include "enemy_catalog.h"
#include "enemy_system.h"
#include "fire_enemies.h"
#include "fire_entities_data.h"
#include "props.h"
#include "ride_armor.h"
#include "snow_enemies.h"
#include "train_enemies.h"
#include "train_enemy_internal.h"
#include "train_enemy_spawns.h"
#include "train_gimmicks.h"
#include "train_progression.h"
#include "train_stage.h"

namespace train::enemies {
namespace {

constexpr int MARKER_COUNT = sizeof(trainEnemySpawns) / sizeof(trainEnemySpawns[0]);
constexpr int FINAL_CHECKPOINT = 2;
constexpr int BAR_COUNT = 5;
constexpr int FIRST_BAR_SOLID = sizeof(trainDoors) / sizeof(trainDoors[0]) + 1;
static_assert(MARKER_COUNT == 67 && MARKER_COUNT <= MAX_ENEMY_SPAWNS, "Invalid Train spawn count");

C3D_Tex s_texture;
Tex3DS_SubTexture s_subtextures[sizeof(rects) / sizeof(rects[0])];
const EnemyDef* s_defs[ENEMY_TYPE_COUNT];
ShotDef s_shots[SHOT_KIND_COUNT];
int s_checkpoint;
int s_smallSmoke;
int s_barSolids;
unsigned s_tick;
bool s_heartSpawned;

bool spawnsEnabled()
{
	return s_checkpoint != FINAL_CHECKPOINT;
}

void damageStage(Player* player)
{
	gimmicks::damagePlayer(player);
	train::damagePlayer(player);
}

void punchStage(float left, float top, float right, float bottom, uint32_t* hits, int damage)
{
	static_assert(rideArmor::PUNCH_HIT_WORDS >= DESERT_SHOT_HIT_WORDS, "Train punch mask is too small");
	const float x = (left + right) * 0.5f;
	const float y = (top + bottom) * 0.5f;
	punchCarrierCargo(x, y, damage);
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
		gimmicks::trace(sweep);
		if (sweep.target == BUSTER_NO_TARGET)
			return;
		hits[sweep.index / 32] |= 1u << (sweep.index % 32);
		if (!sweep.armored)
			gimmicks::hit(sweep.index, damage, WEAPON_BUSTER);
	}
}

C2D_Image rideLitFrame(int step, bool flip)
{
	constexpr int count = sizeof(rideArmorLitRects) / sizeof(rideArmorLitRects[0]);
	if (step < 0 || step >= count)
		return {};
	return image(rideArmorLitRects[step][flip]);
}

bool rideTouchesLethalTerrain(float x, float feetY, float radius, float height)
{
	// The Ride Armor's Godot collision shape is an upright capsule.
	const float axisTop = feetY - height + radius;
	const float axisBottom = feetY - radius;
	for (const WorldRect& rect : trainKillRects)
	{
		const float dx = fmaxf(0.0f, fmaxf(rect.left - x, x - rect.right));
		const float dy = fmaxf(0.0f, fmaxf(rect.top - axisBottom, axisTop - rect.bottom));
		if (dx * dx + dy * dy <= radius * radius)
			return true;
	}
	return false;
}

const rideArmor::StageHooks RIDE_HOOKS = {
	train::doorActive, damageStage, punchStage, rideLitFrame, rideTouchesLethalTerrain,
};

const EnemyDef BAR_DEF = [] {
	EnemyDef def = fireEnemy::BAR_DEF;
	def.debris = [](const Enemy& e) {
		if (enemyNearView(e.x, e.y, 64.0f))
			enemySpawnDebrisParts(e.x, e.y, feBarDebris, DEBRIS_FIRE_ENTITIES);
	};
	return def;
}();

const StageEnemySet SET = {
	.spawns = trainEnemySpawns,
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
};

void clearBarSolids()
{
	for (int i = 0; i < s_barSolids; ++i)
		propsSetExtraSolid(FIRST_BAR_SOLID + i, false, 0, 0, 0, 0);
	s_barSolids = 0;
}

void syncBarSolids(Player& player)
{
	FeBarSolid bars[BAR_COUNT];
	const int count = feEnemiesBarSolids(bars, BAR_COUNT);
	clearBarSolids();
	const float half = PLAYER_HITBOX_WIDTH * 0.5f;
	for (int i = 0; i < count; ++i)
	{
		const FeBarSolid& bar = bars[i];
		const collision::Rect box = { bar.left, bar.top, bar.right, bar.bottom };
		if (player.hp > 0 && collision::overlap(collision::playerRect(player), box))
		{
			player.x = player.x < bar.x ? box.left - half : box.right + half;
			const collision::Rect p = collision::playerRect(player);
			if (worldBoxSolid(p.left + 0.5f, p.top + 0.5f, p.right - 0.5f, p.bottom - 0.5f))
				playerKill(&player, bar.x);
		}
		propsSetExtraSolid(FIRST_BAR_SOLID + i, true, box.left, box.top, box.right, box.bottom);
	}
	s_barSolids = count;
}

}

bool load()
{
	if (!texLoad("romfs:/train_enemies.t3x", s_texture, TextureMemory::Ram))
		return false;
	for (unsigned i = 0; i < sizeof(rects) / sizeof(rects[0]); ++i)
	{
		const auto& r = rects[i];
		s_subtextures[i] = { (u16)r.w, (u16)r.h, (float)r.x / s_texture.width,
		                     1.0f - (float)r.y / s_texture.height,
		                     (float)(r.x + r.w) / s_texture.width,
		                     1.0f - (float)(r.y + r.h) / s_texture.height };
	}
	s_defs[ENEMY_SPIKY] = &introEnemy::SPIKY_DEF;
	s_defs[ENEMY_SMASHER] = &introEnemy::SMASHER_DEF;
	s_defs[ENEMY_SPINE] = &desert::enemies::SPINE_DEF;
	s_defs[ENEMY_BAR_WAYING] = &BAR_DEF;
	s_defs[ENEMY_RIDE_ARMOR] = &snow::enemies::RIDE_ARMOR_DEF;
	s_defs[ENEMY_COPTER] = &COPTER_DEF;
	s_defs[ENEMY_GANSEKI_CARRIER] = &CARRIER_DEF;
	s_defs[ENEMY_HEAD_BANGER] = &HEAD_BANGER_DEF;
	s_shots[SHOT_TRAIN_COPTER_BOMB] = COPTER_BOMB_DEF;
	s_shots[SHOT_TRAIN_CARRIER_CARGO] = CARRIER_CARGO_DEF;
	s_shots[SHOT_TRAIN_CARRIER_MISSILE] = CARRIER_MISSILE_DEF;
	s_shots[SHOT_TRAIN_CANNON_BALL] = CANNON_BALL_DEF;
	s_smallSmoke = vfxFindAnim("smallSmoke");
	return true;
}

void exit()
{
	if (enemySystemSet() == &SET)
	{
		enemySystemUnbind();
		rideArmor::bindStage(nullptr);
	}
	clearBarSolids();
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
	clearBarSolids();
	s_checkpoint = checkpoint;
	s_tick = 0;
	s_heartSpawned = gameStateHasHeart(MAV_TRAIN);
	// Clear the shared Ride Armor before its marker comes into range.
	snow::enemies::rideReset();
}

void update(const Player* player, float dt, int checkpoint)
{
	s_checkpoint = checkpoint;
	if (player->hp > 0 && spawnsEnabled() && !s_heartSpawned &&
	    enemyNearView(TRAIN_HEART_X, TRAIN_HEART_Y, ENEMY_SPAWN_MARGIN))
	{
		collectiblesSpawn(COLLECTIBLE_HEART, MAV_TRAIN, TRAIN_HEART_X, TRAIN_HEART_Y);
		s_heartSpawned = true;
	}
	++s_tick;
	enemySystemUpdate(*player, dt);
}

void damagePlayer(Player* player)
{
	if (snow::enemies::rideBoarded())
	{
		snow::enemies::rideDamage(*player);
		return;
	}
	damageStage(player);
	enemySystemDamagePlayer(player);
}

void postPlayer(Player& player)
{
	syncBarSolids(player);
	snow::enemies::rideUpdate(player);
}

void overrideInput(PlayerInput& input, const Player& player)
{
	snow::enemies::rideCaptureInput(input, player);
}

bool rideHidesPlayer(const Player& player)
{
	return snow::enemies::rideHidesPlayer(player);
}

void rideDrawHud(float viewX, float viewY)
{
	snow::enemies::rideDrawHud(viewX, viewY);
}

void draw(const C2D_Image* gameplayImages, float ox, float oy)
{
	enemySystemDraw(gameplayImages, ox, oy, s_tick);
}

C2D_Image image(int rect)
{
	return { &s_texture, &s_subtextures[rect] };
}

void drawClip(const SpriteAnim& anim, float x, float y, bool flip, const C2D_ImageTint* tint)
{
	const EnemyStep& step = steps[clips[anim.id].start + anim.frame];
	if (step.rect < 0)
		return;
	const C2D_Image sprite = image(step.rect);
	const float sx = flip ? -1.0f : 1.0f;
	C2D_DrawImageAt(sprite, roundf(x) + (step.centerX2 * sx - sprite.subtex->width) * 0.5f,
	                roundf(y) + (step.centerY2 - sprite.subtex->height) * 0.5f, 0.0f, tint, sx);
}

void smallSmoke(float x, float y)
{
	if (s_smallSmoke >= 0 && enemyNearView(x, y, 24.0f))
		vfxSpawn(s_smallSmoke, x, y, 0.0f, 0.0f, false, vfxAnimLength(s_smallSmoke));
}

}
