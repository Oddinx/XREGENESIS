/* Private to the Fire Stage enemy modules (fire_enemies.cpp and fire_enemy_*.cpp).
 * Every enemy type exports one const EnemyDef (enemy_def.h); fire_enemies.cpp indexes them by
 * EnemyType.
 */
#pragma once

#include <citro2d.h>
#include <stddef.h>

#include "collision_rect.h"
#include "enemy_common.h"
#include "enemy_def.h"
#include "enemy_system.h"
#include "enemy_types.h"
#include "fire_entities.h"
#include "fire_entities_data.h"
#include "player.h"

namespace fireEnemy {

using collision::Rect;
using collision::overlap;
using collision::playerRect;

constexpr int FIRE_CONTACT_DAMAGE = 4;
constexpr float FIRE_DRAW_MARGIN = 64.0f;

inline Rect toRect(const EnemyHurtBox& b)
{
	return { b.x - b.halfW, b.y - b.halfH, b.x + b.halfW, b.y + b.halfH };
}

extern const EnemyDef METALL_DEF;
extern const EnemyDef CANNON_DEF;
extern const EnemyDef BAR_DEF;
extern const EnemyDef BALL_DEF;
extern const EnemyDef SPIKY_DEF;
extern const EnemyDef HOGAN_DEF;

// Shared helpers (fire_enemies.cpp).
bool animDone(const SpriteAnim& anim);
void advanceFe(SpriteAnim& anim);
const FeStep& stepOf(const SpriteAnim& anim);
void drawRect(int rect, float cx, float cy, float ox, float oy, bool flip,
              const C2D_ImageTint* tint = nullptr);
void drawStep(const SpriteAnim& anim, float x, float y, float ox, float oy,
              const C2D_ImageTint* tint = nullptr, bool flip = false);
int feWorldFloor(int x, int y);
bool debrisInRange(float x, float y);
void spawnFeShot(bool cannon, float x, float y, float vx, float vy);

template <typename PartT, size_t N>
inline void spawnNearDebris(float x, float y, const PartT (&parts)[N], DebrisSheet sheet)
{
	if (debrisInRange(x, y))
		enemySpawnDebrisParts(x, y, parts, sheet);
}

// Bar Waying's solid body (fire_enemy_bar.cpp), used to build the stage solids.
Rect barSolidRect(const Enemy& e);

// Flame Hoganmer's particles (fire_enemy_hogan.cpp).
void hoganFlamesReset();
void hoganFlamesUpdate(float dt);
void hoganFlamesDraw(float ox, float oy);

} // namespace fireEnemy
