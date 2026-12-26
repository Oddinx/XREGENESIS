#pragma once

#include "enemy_system.h"
#include "sigma2_enemies.h"

namespace sigma2 { namespace enemies {

#include "sigma2_enemy_art.h"

extern const EnemyDef FALLING_SPIKE_DEF;
extern const EnemyDef ICE_SPIKE_PLATFORM_DEF;

C2D_Image image(int rect);
bool advance(SpriteAnim& anim);
void drawRect(int rect, float x, float y, const C2D_ImageTint* tint = nullptr);
void drawClip(const SpriteAnim& anim, float x, float y, const C2D_ImageTint* tint = nullptr);

void resetIceState();
void setIcePlayer(const Player* player);
void clearPlatformSolids();
void syncPlatformSolids(const Enemy* exclude = nullptr);

} } // namespace sigma2::enemies
