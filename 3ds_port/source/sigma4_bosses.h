#pragma once

#include "player.h"

namespace sigma4::bosses {

bool load();
void exit();
void reset(int checkpoint);
void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
void update(Player& player, int& checkpoint, float dt, bool worldFrozen);
void damagePlayer(Player* player);
void draw(float ox, float oy);
void drawEffects(float ox, float oy);
void drawHud(float x, float y, float width, float height);
void submitLights();
int bossCount();
bool finalBossReady();

} // namespace sigma4::bosses
