#pragma once

#include <citro2d.h>

#include "player.h"

namespace sigma1::bosses {

bool load();
void exit();
void start();
void reset(int checkpoint);

void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool warningActive();
bool freezesWorld();
bool usesDesertArenaHud();

void update(Player& player, int& checkpoint, float dt, bool worldFrozen);
void damagePlayer(Player& player);

void draw(float offsetX, float offsetY);
void drawEffects(float offsetX, float offsetY);
void drawLowHealthPulse(float viewX, float viewY, float viewWidth, float viewHeight);
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

} // namespace sigma1::bosses
