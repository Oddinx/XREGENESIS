#pragma once

#include "collision_rect.h"
#include "enemy_system.h"
#include "sigma3_enemies.h"

namespace sigma3 { namespace enemies {

#include "sigma3_enemy_art.h"

extern const EnemyDef BREAKING_EARTH_DEF;

C2D_Image image(int rect);
bool advance(SpriteAnim& anim);
void drawClip(const SpriteAnim& anim, float x, float y, const C2D_ImageTint* tint = nullptr);

void resetEarthState();
void clearEarthSolids();
void syncEarthSolids();

} } // namespace sigma3::enemies
