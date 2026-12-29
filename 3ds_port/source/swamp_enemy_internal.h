#pragma once

#include "enemy_system.h"
#include "swamp_enemies.h"
#include "swamp_enemy_art.h"

namespace swamp { namespace enemies {

extern const EnemyDef HOPPER_DEF;
extern const EnemyDef DRIVER_DEF;
extern const EnemyDef BAT_DEF;
extern const EnemyDef CANNON_DEF;
extern const EnemyDef TOMBORT_DEF;
extern const EnemyDef SPIDER_DEF;

void setShotDefs(ShotDef (&defs)[SHOT_KIND_COUNT]);
void spawnHopperBolt(float x, float y, int dir);
void spawnDriverBall(float x, float y, int dir, bool bottomGun);
void spawnCannonBolt(float x, float y);
void spawnTombortBolts(float x, float y, int dir);

bool advance(SpriteAnim& anim);
void drawClip(const SpriteAnim& anim, float x, float y, bool flipX = false,
              const C2D_ImageTint* tint = nullptr, bool flipY = false, bool snapToPixel = false);
void smoke(float x, float y, bool flip = false);
void moveFlying(Enemy& e, float dt, float dx, float dy, float halfW, float halfH);

template <size_t N>
void debris(const Enemy& e, const SwampEnemyPart (&parts)[N])
{
	enemySpawnDebrisParts(e.x, e.y, parts, DEBRIS_SWAMP_ENEMIES);
}

} }
