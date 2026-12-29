#pragma once

#include "enemy_system.h"
#include "snow_enemies.h"
#include "snow_enemy_art.h"

namespace snow { namespace enemies {

extern const EnemyDef ICE_JUMPER_DEF;
extern const EnemyDef WOLF_DEF;
extern const EnemyDef WOLF_BLOCK_DEF;
extern const EnemyDef STORK_DEF;
extern const EnemyDef FROST_RAVEN_DEF;
extern const EnemyDef FROST_HOGANMER_DEF;
extern const EnemyDef RIDE_ARMOR_DEF;

void rideReset();
void setShotDefs(ShotDef (&defs)[SHOT_KIND_COUNT]);
void spawnIceShot(float x, float y, int dir);
void spawnRavenShot(float x, float y, int dir);

void frostParticlesReset();
void frostParticlesUpdate(float dt);
void frostParticlesDraw(float ox, float oy);

bool advance(SpriteAnim& anim);
void drawClip(const SpriteAnim& anim, float x, float y, bool flipX = false,
              const C2D_ImageTint* tint = nullptr, C2D_Image litFrame = {}, bool snapToPixel = false);
void smoke(float x, float y, bool flip = false);
void moveFlying(Enemy& e, float dt, float dx, float dy, float halfW, float halfH);
// A box nothing can touch, for enemies that exist but are not in play yet.
EnemyHurtBox hiddenBox(const Enemy& e);

template <size_t N>
void debris(const Enemy& e, const SnowEnemyPart (&parts)[N])
{
	enemySpawnDebrisParts(e.x, e.y, parts, DEBRIS_SNOW_ENEMIES);
}

} }
