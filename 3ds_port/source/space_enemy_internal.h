#pragma once

#include <citro2d.h>

#include "enemy_common.h"
#include "enemy_def.h"
#include "space_enemy_art.h"
#include "vfx.h"

namespace space::enemies {

extern const EnemyDef SPIKY_BOUNCE_DEF;
extern const EnemyDef DEJIRA_DEF;
extern const EnemyDef EXPLODING_PLATFORM_DEF;
extern const EnemyDef RIDE_ARMOR_SPACE_DEF;

C2D_Image image(int rect);
bool advance(SpriteAnim& anim);
C2D_Image clipFrame(const SpriteAnim& anim, float x, float y, bool flipX, C2D_DrawParams& params);
void drawClip(const SpriteAnim& anim, float x, float y, bool flipX = false,
              const C2D_ImageTint* tint = nullptr, float alpha = 1.0f);
void drawEnemyClip(const Enemy& e, const EnemyDrawCtx& ctx, const SpriteAnim& anim,
                   float x, float y, bool flipX = false, float alpha = 1.0f, unsigned mask = 0);
void spawnSmoke(float x, float y, bool flip = false);
void spawnSmallSmoke(float x, float y);

void syncPlatformSolids();
void clearPlatformSolids();

void rideReset();
void rideUpdate(Player& player);
bool rideJetSoundActive();
void rideDamage(Player& player);
void rideCaptureInput(PlayerInput& input, const Player& player);
void rideSubmitLights();

void spaceArmorShotsReset();
void spaceArmorShotsUpdate(float dt);
void spaceArmorShotsDraw(float ox, float oy);
void spaceArmorShotSpawn(float x, float y, bool flip, float playerVel, int shotType);

inline EnemyHurtBox hiddenBox(const Enemy&)
{
	return { 0.0f, 0.0f, -1.0f, -1.0f };
}

}
