/* Fire Stage enemy glue: its StageEnemySet, the enemy shots (Metall and Cannon), and the Fire
 * specific hooks (bar solids, crushing walls, Hogan flames).  The pool, spawn cycle, hit, death,
 * contact damage and drawing live in enemy_system.cpp.  Each enemy type lives in
 * fire_enemy_<type>.cpp and exports one EnemyDef.
 */
#include <math.h>
#include <string.h>

#include "audio.h"
#include "enemy_catalog.h"
#include "enemy_common.h"
#include "enemy_def.h"
#include "enemy_shot.h"
#include "enemy_system.h"
#include "fire_enemies.h"
#include "fire_enemy_internal.h"
#include "gameplay_anims.h"
#include "stage.h"
#include "vfx.h"

using namespace fireEnemy;

namespace {

constexpr int SPAWN_COUNT = (int)(sizeof(feSpawns) / sizeof(feSpawns[0]));
constexpr int CHECKPOINT_WITHOUT_ENEMIES = 4;
constexpr int FE_SHOT_DAMAGE = 3;

void updateFeShot(Shot& s, float dt)
{
	bool cannon = s.kind == SHOT_WALL_CANNON;
	if (s.hit)
	{
		advanceFe(s.anim);
		if (animDone(s.anim))
			s.active = false;
		return;
	}
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	if (stageSolidPixel((int)floorf(s.x), (int)floorf(s.y)))
	{
		if (cannon)
		{
			s.hit = true;
			animPlay(s.anim, FE_SHOT_CANNON_HIT);
		}
		else
			s.active = false;
		return;
	}
	advanceFe(s.anim);
}

void touchFeShot(Shot& s, Player* player)
{
	if (s.hit)
		return;
	Rect sr = { s.x - 4.0f, s.y - 4.0f, s.x + 4.0f, s.y + 4.0f };
	if (!overlap(playerRect(*player), sr))
		return;
	playerDamage(player, FE_SHOT_DAMAGE, s.x);
	if (s.kind == SHOT_WALL_CANNON)
	{
		s.hit = true;
		animPlay(s.anim, FE_SHOT_CANNON_HIT);
	}
	else
		s.active = false;
}

void drawFeShot(const Shot& s, const C2D_Image*, float ox, float oy)
{
	if (s.kind == SHOT_WALL_CANNON && !s.hit)
	{
		const FeStep& st = stepOf(s.anim);
		if (st.rect >= 0)
		{
			float ang = atan2f(s.vy, s.vx) + 3.14159265f;
			C2D_DrawImageAtRotated(feImage(st.rect), roundf(s.x + ox), roundf(s.y + oy), 0.0f, ang);
		}
	}
	else
		drawStep(s.anim, s.x, s.y, ox, oy);
}

const ShotDef FIRE_SHOTS[SHOT_KIND_COUNT] = {
	/* HUNTER  */ {},
	/* MISSILE */ {},
	/* METALL  */ { ENEMY_SPAWN_MARGIN, updateFeShot, touchFeShot, drawFeShot, nullptr },
	/* CANNON  */ { ENEMY_SPAWN_MARGIN, updateFeShot, touchFeShot, drawFeShot, nullptr },
};

float s_focusX, s_focusY;
int s_checkpoint;
unsigned s_animationTick;

bool spawnsEnabled()
{
	return s_checkpoint != CHECKPOINT_WITHOUT_ENEMIES;
}

// Indexed by EnemyType; null for the types this stage never spawns.
const EnemyDef* const FIRE_DEFS[ENEMY_TYPE_COUNT] = {
	/* PHUNTER      */ nullptr,
	/* SPIKY        */ &SPIKY_DEF,
	/* TELLY        */ nullptr,
	/* BALL_DE_VOUX */ &BALL_DEF,
	/* SMASHER      */ nullptr,
	/* PUSHER       */ nullptr,
	/* CITY_STORMER */ nullptr,
	/* BIRDY        */ nullptr,
	/* METALL       */ &METALL_DEF,
	/* WALL_CANNON  */ &CANNON_DEF,
	/* BAR_WAYING   */ &BAR_DEF,
	/* HOGANMER     */ &HOGAN_DEF,
};

const StageEnemySet FIRE_SET = {
	.spawns = feSpawns,
	.count = SPAWN_COUNT,
	.defs = FIRE_DEFS,
	.damage = nullptr,
	.drawDefault = nullptr,
	.spawnsEnabled = spawnsEnabled,
	.shots = FIRE_SHOTS,
	.dropAsProp = true,
	.armorFirst = true,
	.flashRefresh = true,
	.hitSfxOnKill = false,
	.shotsBeforeEnemies = false,
	.flameLoop = true,
};

static_assert(SPAWN_COUNT <= MAX_ENEMY_SPAWNS, "raise MAX_ENEMY_SPAWNS");

bool fireBound()
{
	return enemySystemSet() == &FIRE_SET;
}

} // namespace

namespace fireEnemy {

const ShotDef& metallShotDef()
{
	return FIRE_SHOTS[SHOT_METALL];
}

bool animDone(const SpriteAnim& anim)
{
	const FeAnim& a = feAnims[anim.id];
	return !a.loop && anim.frame == a.count - 1 && anim.ticks >= feSteps[a.start + anim.frame].ticks;
}

void advanceFe(SpriteAnim& anim)
{
	const FeAnim& a = feAnims[anim.id];
	if (animAdvance(anim, feAnims, feSteps, 1))
		anim.ticks = feSteps[a.start + anim.frame].ticks;
}

const FeStep& stepOf(const SpriteAnim& anim)
{
	return feSteps[feAnims[anim.id].start + anim.frame];
}

void drawRect(int rect, float cx, float cy, float ox, float oy, bool flip,
              const C2D_ImageTint* tint)
{
	if (rect < 0)
		return;
	C2D_Image img = feImage(rect);
	float side = flip ? -1.0f : 1.0f;
	C2D_DrawImageAt(img, roundf(cx + ox) - img.subtex->width * 0.5f,
	                roundf(cy + oy) - img.subtex->height * 0.5f, 0.0f, tint, side);
}

void drawStep(const SpriteAnim& anim, float x, float y, float ox, float oy,
              const C2D_ImageTint* tint, bool flip)
{
	const FeStep& s = stepOf(anim);
	if (s.rect < 0)
		return;
	float side = flip ? -1.0f : 1.0f;
	drawRect(s.rect, x + s.centerX2 * 0.5f * side, y + s.centerY2 * 0.5f, ox, oy, flip, tint);
}

int feWorldFloor(int x, int y)
{
	return feColumnFloor(x, y, stageColumnFloor(x, y));
}

bool debrisInRange(float x, float y)
{
	float dx = x - s_focusX, dy = y - s_focusY;
	return dx * dx + dy * dy <= 300.0f * 300.0f;
}

void spawnFeShot(bool cannon, float x, float y, float vx, float vy)
{
	Shot shot = { true, cannon ? SHOT_WALL_CANNON : SHOT_METALL, false, x, y, vx, vy, 0.0f, 0.0f, 240, {} };
	animPlay(shot.anim, cannon ? FE_SHOT_CANNON : FE_SHOT_METALL);
	enemyShotSpawn(shot);
}

} // namespace fireEnemy

void feEnemiesReset()
{
	enemySystemBind(FIRE_SET, false);
	s_animationTick = 0;
	hoganFlamesReset();
}

void feEnemiesUpdate(const Player& player, float dt, int activeCheckpoint, float focusX, float focusY)
{
	if (!fireBound())
		return;
	s_focusX = focusX;
	s_focusY = focusY;
	s_checkpoint = activeCheckpoint;
	++s_animationTick;
	enemySystemUpdate(player, dt);
	hoganFlamesUpdate(dt);
}

int feEnemiesBarSolids(FeBarSolid* out, int maxOut)
{
	int count = 0;
	for (const Enemy& e : enemyPool)
	{
		if (!e.active || e.type != ENEMY_BAR_WAYING || (e.state != 1 && e.state != 2))
			continue;
		if (count >= maxOut)
			break;
		Rect r = barSolidRect(e);
		out[count++] = { e.x, r.left, r.top, r.right, r.bottom };
	}
	return count;
}

void feEnemiesDamagePlayer(Player* player)
{
	if (fireBound())
		enemySystemDamagePlayer(player);
}

void feEnemiesKillInRect(float left, float top, float right, float bottom)
{
	if (!fireBound())
		return;
	Rect zone = { left, top, right, bottom };
	for (Enemy& e : enemyPool)
	{
		if (!e.active)
			continue;
		if (overlap(zone, { e.x - 12.0f, e.y - 24.0f, e.x + 12.0f, e.y + 16.0f }))
			enemyKill(e);
	}
}

void feEnemiesDraw(const C2D_Image* images, float ox, float oy)
{
	if (fireBound())
		enemySystemDraw(images, ox, oy, s_animationTick);
}

void feEnemiesSubmitLights()
{
	// flame_hoganmer.tscn energy + Fire's stage_select.gd ambient - flame_hoganmer.gd offset.
	constexpr float energy = 0.6f + 0.5f - 0.3f;
	constexpr float rgb[] = { energy, energy, energy };
	constexpr unsigned mask = 150; // fireGlowLight.range_item_cull_mask
	if (fireBound())
		hoganFlamesSubmitLights(rgb, mask);
}

void feEnemiesDrawFlames(float ox, float oy)
{
	hoganFlamesDraw(ox, oy);
}
