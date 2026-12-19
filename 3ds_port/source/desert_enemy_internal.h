#pragma once

#include "desert_enemies.h"
#include "desert_enemies_art.h"
#include "enemy_def.h"
#include "enemy_shot.h"
#include "enemy_system.h"

namespace desert { namespace enemies {

extern const EnemyDef HOPPER_DEF;
extern const EnemyDef BAT_DEF;
extern const EnemyDef TURN_CANNON_DEF;
extern const EnemyDef SPIKE_ROLLER_DEF;
extern const EnemyDef SPINE_DEF;
extern const EnemyDef ASPIS_DEF;
extern const EnemyDef SAND_STORMER_DEF;

bool advance(SpriteAnim& anim);
void drawClip(const SpriteAnim& anim, float x, float y, bool flipX,
              const C2D_ImageTint* tint = nullptr, float angle = 0.0f, u8 brightness = 255);
void drawClipClipped(const DesertEnemyStep& step, float x, float y, bool flipX,
                     float maxBottom, const C2D_ImageTint* tint = nullptr);
void drawRect(int rect, float x, float y, bool flipX = false,
              const C2D_ImageTint* tint = nullptr, float angle = 0.0f);
u8 terrainBrightness();
u8 selfLitBrightness(float reduction);
void smoke(float x, float y, bool flip = false);
void smallSmoke(float x, float y);
void moveFlying(Enemy& e, float dt, float dx, float dy, float halfW, float halfH);
void markStormerSpawned(int spawnIndex);

void setShotDefs(ShotDef* shots);
void spawnHopperBolt(float x, float y, int dir);
void spawnTurnCannonShot(float x, float y, float vx, float vy);
void spawnAspisShot(float x, float y, int dir);

template <size_t N>
inline void debris(const Enemy& e, const DesertEnemyPart (&parts)[N])
{
	enemySpawnDebrisParts(e.x, e.y, parts, DEBRIS_DESERT_ENEMIES);
}

} }
