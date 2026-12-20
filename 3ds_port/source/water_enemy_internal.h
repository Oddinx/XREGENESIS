#pragma once

#include "enemy_def.h"
#include "enemy_shot.h"
#include "water_enemy_art.h"

namespace water::enemies {

extern const EnemyDef CLAM_DEF, PROP_FISH_DEF, VICTOROID_DEF, JELLY_FISH_DEF, UTUBORITA_DEF;
extern const ShotDef CLAM_SHOT_DEF, VICTOROID_SHOT_DEF;

constexpr int SHOT_DAMAGE = 3; // Water's Normal minimum also applies to hostile projectiles.

float playerDistanceSquared(const Enemy& e, const Player& player);
bool advance(SpriteAnim& anim);
C2D_Image clipFrame(const SpriteAnim& anim, float x, float y, bool flip, C2D_DrawParams& params);
void drawClip(const SpriteAnim& anim, float x, float y, bool flip, const C2D_ImageTint* tint);
void drawLitEnemyClip(const Enemy& e, float x, float y, bool flip, const EnemyDrawCtx& ctx);
void drawCentered(C2D_Image image, float x, float y, float angle, const C2D_ImageTint* tint);
void spawnBubble(float x, float y, float speed);
void drawPropFishBubbles(float ox, float oy);
void traceBox(BusterSweep& sweep, int index, const EnemyHurtBox& box);

template <size_t N>
void spawnDebris(const Enemy& e, const int (&parts)[N])
{
	if (!enemyNearView(e.x, e.y, 48.0f))
		return;
	for (size_t i = 0; i < N; ++i)
		vfxSpawnDebris(parts[i], e.x, e.y, i % 2 ? 1 : -1, DEBRIS_WATER_ENEMIES);
}

}
