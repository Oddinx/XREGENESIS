#include "boss_train.h"
#include "boss_train_internal.h"

#include <math.h>

#include "audio.h"
#include "boss_death.h"
#include "camera.h"
#include "collision_rect.h"
#include "stage.h"

namespace train::boss {
namespace {

constexpr int LIFE_TICKS = 120;
constexpr int LAUNCH_TICKS = 9;
constexpr float MARGIN = 400.0f;
constexpr int SHOT_DAMAGE = 4;
constexpr float SHOT_RADIUS = 12.0f;
constexpr float SHOT_CENTER_X = -1.0f;
// randomNumber is unset in the source shot, selecting the else branch.
constexpr float SCRAP_SPEEDS[] = { 220, 190, 160, 130, 100, 75, 45, 20 };

constexpr int SCRAP_PARTS[] = { TRB_PART_1_RECT, TRB_PART_2_RECT, TRB_PART_3_RECT, TRB_PART_4_RECT };
constexpr int STRAIGHT_PARTS[] = { TRB_PART_5_RECT, TRB_PART_6_RECT, TRB_PART_7_RECT, TRB_PART_8_RECT };

bool isTrainShot(EnemyShotKind kind)
{
	return kind >= SHOT_TRAIN_SCRAP && kind <= SHOT_TRAIN_HIGH;
}

bool isScrap(const Shot& s)
{
	return s.active && s.kind == SHOT_TRAIN_SCRAP;
}

bool shotCollisionEnabled()
{
	// train_boss_shot.gd disables Damage on boss_started_dying, at body frame 2.
	return boss.phase == Phase::Fight || (boss.phase == Phase::Dying && !bossDeathActive());
}

void explode(Shot& s)
{
	const float y = s.y + 15.0f;
	const auto& parts = s.kind == SHOT_TRAIN_SCRAP ? SCRAP_PARTS : STRAIGHT_PARTS;
	for (int i = 0; i < 4; ++i)
		vfxSpawnDebris(parts[i], s.x, y, i % 2 == 0 ? 1 : -1, DEBRIS_TRAIN_BOSS);
	vfxSpawnExplosion(s.x, y);
	s.active = false;
}

bool scrapTouchesTerrain(float x, float y)
{
	const int first = (int)floorf(x - SHOT_RADIUS);
	const int last = (int)ceilf(x + SHOT_RADIUS);
	for (int column = first; column < last; ++column)
	{
		const float dx = fmaxf(0.0f, fmaxf(column - x, x - (column + 1)));
		const float halfH = sqrtf(fmaxf(0.0f, SHOT_RADIUS * SHOT_RADIUS - dx * dx));
		if (stageColumnSolid(column, (int)floorf(y - halfH), (int)ceilf(y + halfH)))
			return true;
	}
	return false;
}

void moveScrap(Shot& s, float dt)
{
	if (s.motionTicks > 0)
		--s.motionTicks;
	else
		s.vy = fminf(500.0f, s.vy + 1000.0f * dt);
	s.x += s.vx * dt;
	s.y += s.vy * dt;
	// The scrap's Damage area monitors terrain, X and player projectiles.
	if (s.y > s.targetVy + 60.0f ||
	    (shotCollisionEnabled() && scrapTouchesTerrain(s.x + SHOT_CENTER_X, s.y)))
		explode(s);
}

void moveStraight(Shot& s, float dt)
{
	s.x += s.vx * dt;
	advance(s.anim);
	if (fabsf(s.x - s.targetVx) > 270.0f)
		explode(s);
	else if (s.life % 4 == 0 && enemyNearView(s.x, s.y, SHOT_RADIUS))
	{
		const u32 color = s.kind == SHOT_TRAIN_HIGH ? C2D_Color32(179, 56, 171, 150) :
		                                             C2D_Color32(255, 235, 0, 150);
		vfxSpawnParticle(s.x, s.y, -s.vx * 0.1f, 0.0f, 0.0f, 0.1f, color, color & 0xFFFFFFu);
	}
}

void touch(Shot& s, Player* player)
{
	if (!shotCollisionEnabled())
		return;
	const collision::Rect r = collision::playerRect(*player);
	const float x = s.x + SHOT_CENTER_X;
	if (!collision::playerBodyOverlaps(*player, { x - SHOT_RADIUS, s.y - SHOT_RADIUS,
	                                            x + SHOT_RADIUS, s.y + SHOT_RADIUS }))
		return;
	const float dx = fmaxf(0.0f, fmaxf(r.left - x, x - r.right));
	const float dy = fmaxf(0.0f, fmaxf(r.top - s.y, s.y - r.bottom));
	if (dx * dx + dy * dy >= SHOT_RADIUS * SHOT_RADIUS)
		return;
	playerDamage(player, SHOT_DAMAGE, x);
	if (s.kind == SHOT_TRAIN_SCRAP)
		explode(s);
}

float angle(const Shot& s)
{
	return (LIFE_TICKS - s.life) * (10.0f / 60.0f);
}

void drawScrap(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawSprite(image(TRB_SCRAP_RECT), TRB_SCRAP_POSE, s.x + ox, s.y + oy, false, nullptr, angle(s));
}

void drawStraight(const Shot& s, const C2D_Image*, float ox, float oy)
{
	drawFrame(s.anim, TRB_STRAIGHT_POSE, s.x + ox, s.y + oy, false, nullptr, angle(s));
}

constexpr ShotDef SHOTS[] = {
	{ MARGIN, moveScrap, touch, nullptr, explode },
	{ MARGIN, moveStraight, touch, nullptr, explode },
	{ MARGIN, moveStraight, touch, nullptr, explode },
};

} // namespace

void bindShots()
{
	enemyShotsBindExtra(SHOT_TRAIN_SCRAP, SHOTS, sizeof(SHOTS) / sizeof(*SHOTS));
}

void clearShots()
{
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		Shot& s = enemyShotAt(i);
		if (s.active && isTrainShot(s.kind))
			s.active = false;
	}
}

void drawShots(float ox, float oy)
{
	// Godot's projectiles have a higher z_index than Rail Raccoon's body.
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& s = enemyShotAt(i);
		if (s.active && isTrainShot(s.kind))
			(s.kind == SHOT_TRAIN_SCRAP ? drawScrap : drawStraight)(s, nullptr, ox, oy);
	}
}

void fireShot(int type, bool high)
{
	Shot s = {};
	s.x = boss.x;
	s.y = boss.y;
	s.life = LIFE_TICKS;
	if (type == 8)
	{
		s.x += boss.direction * (high ? 38.0f : 8.0f);
		s.y -= high ? 39.0f : 26.0f;
		s.kind = high ? SHOT_TRAIN_HIGH : SHOT_TRAIN_LOW;
		s.anim = { high ? TRB_STRAIGHT_HIGH : TRB_STRAIGHT, 0, 0 };
		s.vx = boss.direction * 300.0f;
	}
	else
	{
		s.y -= 70.0f;
		s.kind = SHOT_TRAIN_SCRAP;
		s.vx = boss.direction * SCRAP_SPEEDS[type];
		s.vy = type % 2 ? -600.0f : -500.0f;
		s.motionTicks = LAUNCH_TICKS;
	}
	// The source projectile measures travel from its spawn point.
	s.targetVx = s.x;
	s.targetVy = s.y;
	if (enemyShotSpawn(s))
	{
		audioPlaySfx(type == 8 ? SFX_ENEMY_SHOT_FIRED3 : SFX_ENEMY_SOUND1);
		cameraShake(1.0f);
		boss.flash = { TRB_FLASH, 0, 0 };
		boss.flashX = s.x;
		boss.flashY = s.y;
		boss.flashOn = true;
	}
}

void traceShots(BusterSweep& sweep)
{
	if (!shotCollisionEnabled())
		return;
	for (int i = 0; i < MAX_ENEMY_SHOTS; ++i)
	{
		const Shot& s = enemyShotAt(i);
		if (!isScrap(s))
			continue;
		const float x = s.x + SHOT_CENTER_X;
		const float dy = fmaxf(0.0f, fabsf(sweep.y - s.y) - sweep.halfH);
		if (dy < SHOT_RADIUS)
		{
			const float halfW = sqrtf(SHOT_RADIUS * SHOT_RADIUS - dy * dy);
			sweep.test(x - halfW, s.y - SHOT_RADIUS, x + halfW, s.y + SHOT_RADIUS,
			           BUSTER_TRAIN_BOSS, SHOT_INDEX_BASE + i, false);
		}
	}
}

int scrapHp(int slot)
{
	return slot >= 0 && slot < MAX_ENEMY_SHOTS && isScrap(enemyShotAt(slot)) ? 1 : 0;
}

void hitScrap(int slot)
{
	if (scrapHp(slot))
		explode(enemyShotAt(slot));
}

} // namespace train::boss
