#pragma once

#include <citro2d.h>

#include "player.h"

struct SpriteAnim;
namespace water { struct Contact; }

namespace desert {

enum class DustLayer { Far, Middle, Near };

// Reserved framebuffer depth for opaque texels on the lit back walls.
constexpr float BACK_WALL_LIGHT_DEPTH = 0.25f;

bool load();
void exit();
void start();
void reset(Player& player, int checkpoint);
void resetWaterEffects(const Player& player);
void afterReset(int checkpoint);
void onSandStormerDied();
bool reachedCheckpoint(const Player& player, int checkpoint);
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void updatePrePlayer(Player& player, bool worldFrozen);
void walkThroughDoor(Player& player, int direction, float dt);
void constrainPlayer(Player& player);
void updateWaterEffects(const Player& player, const water::Contact& previous, const water::Contact& current);
void updateAmbient(const Player& player, float dt);

C2D_Image animImage(const SpriteAnim& anim);
C2D_Image artImage(int rect);
void drawParallax(const Player& player, bool foreground);
float dustStrength();
void drawDustParticles(DustLayer layer);
void drawMonitors(float offsetX, float offsetY, u8 brightness);
void drawSpinningLampBeams(float offsetX, float offsetY);
void drawBackWallGlow(float x, float y, float radiusX, float radiusY, u32 color);
void drawSpinningLamps(float offsetX, float offsetY, u8 brightness, bool overMid);
void drawDoors(float offsetX, float offsetY, u8 brightness);
void drawTileLights(int layer);
void drawPlacedPickups(float offsetX, float offsetY);
void drawWaterBubbles(float offsetX, float offsetY);
void drawWaterSurface(float offsetX, float offsetY);
u8 ambientShade();
u8 caveShade(const Player& player);
u8 sunlightBrightness(float x, float y, unsigned mask);
u8 terrainBrightnessAt(int layer, float x, float y);
void drawBackgroundLight();
void drawDustStorm();

} // namespace desert
