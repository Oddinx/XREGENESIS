/* Private to the Intro Stage enemy modules (enemies.cpp and intro_enemy_*.cpp).
 * Every enemy type exports one const EnemyDef (enemy_def.h); enemies.cpp indexes them by
 * EnemyType, so the core never switches on the type.
 */
#pragma once

#include <citro2d.h>

#include "enemies.h"
#include "enemy_common.h"
#include "enemy_def.h"
#include "enemy_system.h"
#include "enemy_types.h"
#include "gameplay_anims.h"
#include "intro_enemies.h"
#include "player.h"

namespace introEnemy {

constexpr float SPAWN_MARGIN = ENEMY_SPAWN_MARGIN;
constexpr float DESPAWN_MARGIN = ENEMY_DESPAWN_MARGIN;

// damage.gd applies a minimum of 3 before halving on Intro Stage Normal.
constexpr int introDamage(int damage)
{
	return ((damage < 3 ? 3 : damage) + 1) / 2;
}

extern const EnemyDef PHUNTER_DEF;
extern const EnemyDef SPIKY_DEF;
extern const EnemyDef TELLY_DEF;
extern const EnemyDef BALL_DE_VOUX_DEF;
extern const EnemyDef SMASHER_DEF;
extern const EnemyDef PUSHER_DEF;
extern const EnemyDef CITY_STORMER_DEF;
extern const EnemyDef BIRDY_DEF;

// Shared helpers (enemies.cpp).
const GameplayStep& animationStep(const SpriteAnim& anim);
inline void play(SpriteAnim& anim, GameplayAnimId id)
{
	animPlay(anim, id);
}
inline bool advance(SpriteAnim& anim, int ticks = 1)
{
	return animAdvance(anim, gameplayAnims, gameplaySteps, ticks);
}
inline EnemyHurtBox hurtBox(const Enemy& enemy)
{
	return enemyHurtBox(enemy);
}
inline bool canBeHit(const Enemy& enemy)
{
	return enemyCanBeHit(enemy);
}
inline void hitEnemy(Enemy& enemy, int damage)
{
	enemyHit(enemy, damage);
}
inline void explode(Enemy& enemy)
{
	enemyKill(enemy);
}
inline void retire(Enemy& enemy)
{
	enemyRetire(enemy);
}
bool moveWalker(Enemy& enemy, float speed, float dt, const WalkerBody& body, bool stopAtLedge);
void snapWalkerOnSpawn(Enemy& enemy, const WalkerBody& body);
void fireEnemyShot(float x, float y, float vx, float vy, int life, GameplayAnimId anim);
void drawIntroAnimation(const C2D_Image* images, const SpriteAnim& anim, float x, float y,
                        bool flip, const C2D_ImageTint* tint = nullptr);

} // namespace introEnemy
