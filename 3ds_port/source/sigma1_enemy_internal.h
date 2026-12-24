#pragma once

#include <citro2d.h>

#include "enemy_common.h"
#include "enemy_def.h"
#include "enemy_shot.h"
#include "vfx.h"

namespace sigma1::enemies {

#include "sigma1_enemy_art.h"

extern const EnemyDef CATERKILLER_DEF;
extern const ShotDef CATERKILLER_SHOT_DEF;
extern const EnemyDef EXPLODING_PLATFORM_DEF;

bool isBound();
C2D_Image image(int rect);
bool advance(SpriteAnim& anim);
void drawClip(const SpriteAnim& anim, float x, float y, bool flipX = false,
              const C2D_ImageTint* tint = nullptr, float alpha = 1.0f);
void drawRect(int rect, float x, float y, bool flipX = false,
              const C2D_ImageTint* tint = nullptr, float alpha = 1.0f);

inline EnemyHurtBox hiddenBox(const Enemy&)
{
	return { 0.0f, 0.0f, -1.0f, -1.0f };
}

} // namespace sigma1::enemies
