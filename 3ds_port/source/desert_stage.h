#pragma once

#include <citro2d.h>

#include "player.h"

struct SpriteAnim;

namespace desert {

enum class DustLayer { Far, Middle, Near };

bool load();
void exit();
void start();
void reset(Player& player, int checkpoint);
void resetWater(const Player& player);
void afterReset(int checkpoint);
bool reachedCheckpoint(const Player& player, int checkpoint);
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void updatePrePlayer(Player& player, bool worldFrozen);
void walkThroughDoor(Player& player, int direction, float dt);
void constrainPlayer(Player& player);
void captureWaterVelocity(const Player& player);
void adjustWaterFall(Player& player, float dt, bool wasOnGround);
void updateWater(Player& player);
bool waterSuppressesSmoke();
void updateAmbient(const Player& player, float dt);

C2D_Image animImage(const SpriteAnim& anim);
C2D_Image artImage(int rect);
void drawParallax(const Player& player, bool foreground);
float dustStrength();
void drawDustParticles(DustLayer layer);
void drawMonitors(float offsetX, float offsetY, u8 brightness);
void drawSpinningLampBeams(float offsetX, float offsetY);
void drawSpinningLamps(float offsetX, float offsetY, u8 brightness, bool overMid);
void drawDoors(float offsetX, float offsetY, u8 brightness);
void drawTileLights(int layer);
void drawPlacedPickups(float offsetX, float offsetY);
void drawWaterBubbles(float offsetX, float offsetY);
void drawWaterSurface(float offsetX, float offsetY);
u8 ambientShade();
u8 caveShade(const Player& player);
u8 backgroundShade(u8 caveShade);
void drawDustStorm();

} // namespace desert
