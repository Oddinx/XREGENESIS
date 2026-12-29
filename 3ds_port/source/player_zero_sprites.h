#pragma once

#include <3ds/types.h>

struct Player;
struct SpriteAnim;

namespace zeroSprites {

bool load(bool introStage);
void unload();
int teleportInTicks();
int teleportInLastFrame();
int teleportOutLastFrame();
int spriteY();
int selfLightY();
int update(const Player& player, const char* pose, float milliseconds, bool reset);
void startSaber(SpriteAnim& anim, const char* pose);
bool advanceSaber(SpriteAnim& anim);
bool saberLightPosition(const Player& player, float& x, float& y);
void draw(const Player& player, u32 lightTint, bool scaledLight);

} // namespace zeroSprites
