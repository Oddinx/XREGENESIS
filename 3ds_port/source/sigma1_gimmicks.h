#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace sigma1 { namespace gimmicks {

bool load();
void exit();
void reset(const Player& player, int checkpoint);
void update(Player& player, bool worldFrozen, int checkpoint);
void damagePlayer(Player* player);

// SignalBus hooks for future boss phases (Desert boss crush, Sigma 1 boss arena).
void startCrushers();
void destroyPlatform();
void explodeSpikes(const Player& player);
void selfDestructPlatforms();
void refreshSolids();

void trace(BusterSweep& sweep);
int hp(int index);
bool hit(int index, int damage, WeaponId weapon);

// Reserved framebuffer depth for opaque texels on Sigma 1's lit lower parallax layers (light_mask 2048).
constexpr float SEARCH_LIGHT_DEPTH = 0.25f;

void submitLights();
bool searchLightsActive();
void drawSearchLightsBack(float centerX, float centerY, float repeatX, bool depthMasked);
void drawSearchLightsFront(float centerX, float centerY, float repeatX);
void drawArenaSand(float ox, float oy);
void drawBack(float ox, float oy);
void draw(float ox, float oy);
void drawOverPlayer(float ox, float oy);
void drawPipeSmoke(float ox, float oy);
void drawWarnings(float ox, float oy);
C2D_Image debrisImage(int rect);

} } // namespace sigma1::gimmicks
