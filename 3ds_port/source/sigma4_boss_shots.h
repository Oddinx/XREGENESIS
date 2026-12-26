#pragma once

#include "sigma4_boss_sprite.h"

namespace sigma4 {

extern BossAtlas sigmaAtlas;
enum class BossShot { Fire, Ice, Aimed, Swing, DogFlash, SigmaFlash, Cape, MediumSmoke };
void spawnBossShot(BossShot kind, float x, float y, float vx = 0.0f, float vy = 0.0f);
u32 sigmaEffectRamp(const float* stops, const u32* colors, unsigned count, float t);
void resetBossShots();
void updateBossShots(float dt);
void touchBossShots(Player& player);
void drawBossShots(float ox, float oy, bool foreground);
void submitBossShots();

} // namespace sigma4
