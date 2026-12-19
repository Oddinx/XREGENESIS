#pragma once

#include "enemy_def.h"
#include "enemy_shot.h"
#include "train_enemy_art.h"

namespace train::enemies {

extern const EnemyDef COPTER_DEF;
extern const EnemyDef CARRIER_DEF;
extern const EnemyDef HEAD_BANGER_DEF;
extern const ShotDef COPTER_BOMB_DEF;
extern const ShotDef CARRIER_CARGO_DEF;
extern const ShotDef CARRIER_MISSILE_DEF;
extern const ShotDef CANNON_BALL_DEF;
void punchCarrierCargo(float x, float y, int damage);

inline bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, clips, steps);
}

void drawClip(const SpriteAnim& anim, float x, float y, bool flip, const C2D_ImageTint* tint);
void smallSmoke(float x, float y);

template <size_t N>
void debris(float x, float y, const EnemyPart (&parts)[N])
{
	if (enemyNearView(x, y, 32.0f))
		enemySpawnDebrisParts(x, y, parts, DEBRIS_TRAIN_ENEMIES);
}

}
