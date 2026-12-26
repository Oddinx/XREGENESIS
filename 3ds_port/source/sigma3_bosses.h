#pragma once

#include <citro2d.h>

#include "player.h"

namespace sigma3::bosses {

bool load();
void exit();
void start();
void reset(int checkpoint);

void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool warningActive();
bool freezesWorld();

void update(Player& player, int& checkpoint, float dt, bool worldFrozen);
void postPlayer(Player& player, float dt);
void damagePlayer(Player& player);

void drawBeforePlayer(float offsetX, float offsetY);
void draw(float offsetX, float offsetY);
void drawEffects(float offsetX, float offsetY);
void submitLights();
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

} // namespace sigma3::bosses
