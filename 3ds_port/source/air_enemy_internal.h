#pragma once

#include "air_enemies.h"
#include "enemy_def.h"

namespace air::enemies {

#include "air_enemy_art.h"

extern const EnemyDef AIR_CANNON_DEF;
extern const EnemyDef JAMMINGER_DEF;

inline bool advance(SpriteAnim& anim)
{
	return animAdvance(anim, clips, steps);
}

void drawClip(const SpriteAnim& anim, float x, float y, const C2D_ImageTint* tint,
              float angle = 0.0f, float offsetX = 0.0f, float offsetY = 0.0f);
void drawAppearance(LitClip clip, int frame, float x, float y, const C2D_ImageTint* tint,
                    bool mirror, bool lights);
bool drawReusedEnemy(const Enemy& e, const EnemyDrawCtx& ctx);

}
